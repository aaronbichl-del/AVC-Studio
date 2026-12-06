// SPDX-License-Identifier: AGPL-3.0-or-later
#include "CameraSource.h"

#include "FfmpegUtil.h"
#include "Ndi.h"
#include "Spout.h"
#include "BrowserSource.h"

extern "C"
{
#include <libavdevice/avdevice.h>
}

#include <chrono>
#include <cstring>
#include <map>

namespace avc::media
{
namespace
{
    constexpr const char* kLavfi = "lavfi:";
    constexpr const char* kTestPattern = "lavfi:testsrc2=size=1280x720:rate=30";

    void registerDevices ()
    {
        static std::once_flag once;
        std::call_once (once, [] { avdevice_register_all(); });
    }

    const char* platformFormat ()
    {
#if defined(_WIN32)
        return "dshow";
#elif defined(__APPLE__)
        return "avfoundation";
#else
        return "v4l2";
#endif
    }

    std::mutex registryLock;
    std::map<std::string, std::weak_ptr<CameraSource>> registry;
}

std::shared_ptr<CameraSource> CameraSource::acquire (const std::string& device)
{
    std::lock_guard<std::mutex> g (registryLock);
    auto& w = registry[device];
    if (auto s = w.lock()) return s;
    auto s = std::make_shared<CameraSource> (device);
    w = s;
    return s;
}

std::vector<CameraSource::Device> CameraSource::listDevices ()
{
    registerDevices();
    ff::quietLogs();
    std::vector<Device> out;
    if (const AVInputFormat* fmt = av_find_input_format (platformFormat()))
    {
        AVDeviceInfoList* list = nullptr;
        if (avdevice_list_input_sources (fmt, nullptr, nullptr, &list) >= 0 && list != nullptr)
        {
            for (int i = 0; i < list->nb_devices; ++i)
            {
                const AVDeviceInfo* d = list->devices[i];
                bool video = d->nb_media_types == 0;
                for (int k = 0; k < d->nb_media_types; ++k) video = video || d->media_types[k] == AVMEDIA_TYPE_VIDEO;
                if (! video) continue;
                const std::string name = d->device_name ? d->device_name : "";
                const std::string desc = d->device_description ? d->device_description : name;
#if defined(_WIN32)
                out.push_back ({ desc, desc }); // DirectShow öffnet über den Anzeigenamen
#else
                out.push_back ({ desc.empty() ? name : desc + " (" + name + ")", name });
#endif
            }
        }
        avdevice_free_list_devices (&list);
    }
    if (av_find_input_format ("lavfi") != nullptr)
        out.push_back ({ "Testbild", kTestPattern });
    // NDI-Quellen im Netz (nur mit installierter NDI-Laufzeit)
    for (auto& s : ndi::knownSources())
        out.push_back ({ "NDI: " + s, "ndi:" + s });
    // Spout-Sender auf diesem Rechner (nur Windows)
    for (auto& s : spout::senders())
        out.push_back ({ "Spout: " + s, "spout:" + s });
    return out;
}

CameraSource::CameraSource (std::string d) : device (std::move (d))
{
    worker = std::thread ([this] { run(); });
}

CameraSource::~CameraSource()
{
    quit.store (true);
    if (worker.joinable()) worker.join();
}

VideoFramePtr CameraSource::latest () const
{
    std::lock_guard<std::mutex> g (lock);
    return frame;
}

std::string CameraSource::error () const
{
    std::lock_guard<std::mutex> g (lock);
    return err;
}

bool CameraSource::waitForFrames (int n, int timeoutMs) const
{
    const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds (timeoutMs);
    while (frames.load() < n)
    {
        if (std::chrono::steady_clock::now() > until) return false;
        std::this_thread::sleep_for (std::chrono::milliseconds (5));
    }
    return true;
}

void CameraSource::runNdi ()
{
    // NDI-Eingang: Bilder der Quelle übernehmen; ohne Laufzeit oder Signal regelmäßig neu versuchen
    std::uint64_t serial = 1;
    const std::string source = device.substr (4);
    while (! quit.load())
    {
        if (! ndi::available())
        {
            { std::lock_guard<std::mutex> g (lock); err = ndi::unavailableReason(); }
            for (int i = 0; i < 40 && ! quit.load(); ++i) std::this_thread::sleep_for (std::chrono::milliseconds (50));
            continue;
        }
        ndi::Receiver rx (source);
        int idle = 0;
        while (! quit.load() && rx.ok())
        {
            auto out = std::make_shared<VideoFrame>();
            if (rx.capture (out->rgba, out->width, out->height, 100))
            {
                idle = 0;
                out->serial = (std::uint64_t) 1 << 62 | serial++;
                std::lock_guard<std::mutex> g (lock);
                err.clear();
                frame = std::move (out);
                frames.fetch_add (1);
            }
            else if (++idle == 30) // 3 s ohne Bild
            {
                std::lock_guard<std::mutex> g (lock);
                err = "NDI-Quelle sendet nicht: " + source;
            }
        }
    }
}

void CameraSource::runSpout ()
{
    // Spout-Eingang: Bilder eines anderen Programms auf diesem Rechner; ohne Sender regelmäßig neu versuchen
    std::uint64_t serial = 1;
    const std::string sender = device.substr (6);
    if (! spout::available())
    {
        std::lock_guard<std::mutex> g (lock);
        err = spout::unavailableReason();
        return;
    }
    spout::Receiver rx (sender);
    int idle = 0;
    while (! quit.load())
    {
        auto out = std::make_shared<VideoFrame>();
        bool connected = false;
        if (rx.capture (out->rgba, out->width, out->height, connected))
        {
            idle = 0;
            out->serial = (std::uint64_t) 1 << 62 | serial++;
            std::lock_guard<std::mutex> g (lock);
            err.clear();
            frame = std::move (out);
            frames.fetch_add (1);
            continue;
        }
        if (! connected && ++idle == 300) // 3 s ohne Sender
        {
            std::lock_guard<std::mutex> g (lock);
            err = "Spout-Sender nicht gefunden: " + sender;
        }
        std::this_thread::sleep_for (std::chrono::milliseconds (connected ? 2 : 10));
    }
}

void CameraSource::runBrowser ()
{
    // Webseite: Bilder (PNG mit Alpha) vom Browser holen und mit FFmpeg entpacken
    std::uint64_t serial = 1;
    const std::string url = device.substr (4);
    ff::quietLogs();
    const AVCodec* png = avcodec_find_decoder (AV_CODEC_ID_PNG);
    while (! quit.load())
    {
        auto fail = [this] (const std::string& e)
        {
            { std::lock_guard<std::mutex> g (lock); err = e; }
            for (int i = 0; i < 60 && ! quit.load(); ++i) std::this_thread::sleep_for (std::chrono::milliseconds (50));
        };
        if (png == nullptr) return fail ("PNG-Decoder fehlt in FFmpeg");
        BrowserPage page (url, 1920, 1080);
        if (! page.ok()) { fail (page.errorText()); continue; }
        { std::lock_guard<std::mutex> g (lock); err.clear(); }
        ff::Packet pkt;
        ff::Frame frm;
        SwsContext* sws = nullptr;
        std::vector<std::uint8_t> data;
        while (! quit.load() && page.ok())
        {
            if (! page.nextPng (data, 200)) continue;
            // je Bild ein frischer Decoder: mit wiederverwendetem Kontext verfälscht FFmpeg
            // aufeinanderfolgende PNG-Bilder (Farbwerte driften von Bild zu Bild)
            ff::CodecCtx cc;
            cc.ctx = avcodec_alloc_context3 (png);
            if (cc.ctx == nullptr || avcodec_open2 (cc.ctx, png, nullptr) < 0) return fail ("PNG-Decoder ließ sich nicht öffnen");
            if (av_new_packet (pkt.p, (int) data.size()) < 0) continue;
            std::memcpy (pkt.p->data, data.data(), data.size());
            if (avcodec_send_packet (cc.ctx, pkt.p) >= 0)
                while (avcodec_receive_frame (cc.ctx, frm.f) >= 0)
                {
                    auto out = std::make_shared<VideoFrame>();
                    out->width = frm.f->width;
                    out->height = frm.f->height;
                    if (ff::toRgba (frm.f, sws, out->rgba))
                    {
                        // Chrome liefert vormultipliziertes Alpha, die Bühne erwartet gerades
                        for (size_t i = 0; i < out->rgba.size(); i += 4)
                            if (const unsigned a = out->rgba[i + 3]; a != 0 && a != 255)
                                for (size_t k = 0; k < 3; ++k)
                                    out->rgba[i + k] = (std::uint8_t) std::min (255u, (out->rgba[i + k] * 255u + a / 2) / a);
                        out->serial = (std::uint64_t) 1 << 62 | serial++;
                        std::lock_guard<std::mutex> g (lock);
                        frame = std::move (out);
                        frames.fetch_add (1);
                    }
                    av_frame_unref (frm.f);
                }
            av_packet_unref (pkt.p);
        }
        if (sws) sws_freeContext (sws);
        if (! quit.load()) fail (page.errorText().empty() ? std::string ("Browser beendet – neuer Versuch") : page.errorText());
    }
}

void CameraSource::run ()
{
    if (device.rfind ("ndi:", 0) == 0) { runNdi(); return; }
    if (device.rfind ("spout:", 0) == 0) { runSpout(); return; }
    if (device.rfind ("web:", 0) == 0) { runBrowser(); return; }
    registerDevices();
    ff::quietLogs();
    std::uint64_t serial = 1;
    // Bei Fehlern (Gerät belegt, abgezogen) alle 2 s neu versuchen, bis die Quelle freigegeben wird
    while (! quit.load())
    {
        auto fail = [this] (const std::string& e)
        {
            { std::lock_guard<std::mutex> g (lock); err = e; }
            for (int i = 0; i < 40 && ! quit.load(); ++i) std::this_thread::sleep_for (std::chrono::milliseconds (50));
        };
        std::string url = device;
        const AVInputFormat* fmt = nullptr;
        AVDictionary* opts = nullptr;
        if (device.rfind (kLavfi, 0) == 0)
        {
            fmt = av_find_input_format ("lavfi");
            url = device.substr (std::char_traits<char>::length (kLavfi));
        }
        else
        {
            fmt = av_find_input_format (platformFormat());
#if defined(_WIN32)
            url = "video=" + device;
            av_dict_set (&opts, "rtbufsize", "128M", 0);
#endif
        }
        if (fmt == nullptr) { fail ("Kamera-Eingabe wird nicht unterstützt"); continue; }

        ff::FormatCtx fc;
        fc.ctx = avformat_alloc_context();
        fc.ctx->interrupt_callback.callback = [] (void* q) { return static_cast<std::atomic<bool>*> (q)->load() ? 1 : 0; };
        fc.ctx->interrupt_callback.opaque = &quit;
        fc.ctx->flags |= AVFMT_FLAG_NOBUFFER;
        int r = avformat_open_input (&fc.ctx, url.c_str(), fmt, &opts);
        av_dict_free (&opts);
        if (r < 0) { fc.ctx = nullptr; fail ("Kamera nicht verfügbar: " + ff::errorText (r)); continue; }
        if ((r = avformat_find_stream_info (fc.ctx, nullptr)) < 0) { fail ("Kamera liefert kein Bild: " + ff::errorText (r)); continue; }
        const int stream = av_find_best_stream (fc.ctx, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
        if (stream < 0) { fail ("Kamera liefert kein Bild"); continue; }
        const AVCodecParameters* par = fc.ctx->streams[stream]->codecpar;
        const AVCodec* codec = avcodec_find_decoder (par->codec_id);
        ff::CodecCtx cc;
        cc.ctx = codec != nullptr ? avcodec_alloc_context3 (codec) : nullptr;
        if (cc.ctx == nullptr || avcodec_parameters_to_context (cc.ctx, par) < 0 || avcodec_open2 (cc.ctx, codec, nullptr) < 0)
        {
            fail ("Kamera-Format wird nicht unterstützt");
            continue;
        }
        { std::lock_guard<std::mutex> g (lock); err.clear(); }

        ff::Packet pkt;
        ff::Frame frm;
        SwsContext* sws = nullptr;
        bool lost = false;
        // Testbild (lavfi) liefert so schnell wie gefragt: auf Echtzeit bremsen
        const bool paced = device.rfind (kLavfi, 0) == 0;
        const AVRational tb = fc.ctx->streams[stream]->time_base;
        const auto t0 = std::chrono::steady_clock::now();
        while (! quit.load() && ! lost)
        {
            if (av_read_frame (fc.ctx, pkt.p) < 0) { lost = true; break; }
            if (pkt.p->stream_index == stream && avcodec_send_packet (cc.ctx, pkt.p) >= 0)
                while (avcodec_receive_frame (cc.ctx, frm.f) >= 0)
                {
                    auto out = std::make_shared<VideoFrame>();
                    out->width = frm.f->width;
                    out->height = frm.f->height;
                    if (paced && frm.f->pts != AV_NOPTS_VALUE)
                        std::this_thread::sleep_until (t0 + std::chrono::duration<double> (frm.f->pts * av_q2d (tb)));
                    if (ff::toRgba (frm.f, sws, out->rgba))
                    {
                        out->serial = (std::uint64_t) 1 << 62 | serial++; // eigener Bereich, getrennt von Dateien
                        std::lock_guard<std::mutex> g (lock);
                        frame = std::move (out);
                        frames.fetch_add (1);
                    }
                    av_frame_unref (frm.f);
                }
            av_packet_unref (pkt.p);
        }
        if (sws) sws_freeContext (sws);
        if (lost && ! quit.load()) fail ("Kamera-Signal verloren – neuer Versuch");
    }
}
} // namespace avc::media
