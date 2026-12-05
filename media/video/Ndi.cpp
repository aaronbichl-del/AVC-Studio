// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Ndi.h"

#include <juce_core/juce_core.h>

#include <atomic>
#include <cstring>
#include <thread>

namespace avc::media::ndi
{
namespace
{
    // ---- C-Schnittstelle der NDI-Laufzeit (nur die genutzten Teile, Aufbau wie in der veröffentlichten ABI)
    constexpr std::uint32_t fourcc (char a, char b, char c, char d)
    {
        return (std::uint32_t) (std::uint8_t) a | ((std::uint32_t) (std::uint8_t) b << 8) | ((std::uint32_t) (std::uint8_t) c << 16)
             | ((std::uint32_t) (std::uint8_t) d << 24);
    }
    constexpr std::uint32_t kFourCC_RGBA = fourcc ('R', 'G', 'B', 'A');
    constexpr std::uint32_t kFourCC_RGBX = fourcc ('R', 'G', 'B', 'X');
    constexpr int kFrameProgressive = 1;
    constexpr int kFrameTypeVideo = 1;
    constexpr int kRecvColorRgbxRgba = 2;
    constexpr int kRecvBandwidthHighest = 100;

    struct Source
    {
        const char* name;
        const char* url;
    };
    struct SendCreate
    {
        const char* name;
        const char* groups;
        bool clockVideo, clockAudio;
    };
    struct FindCreate
    {
        bool showLocal;
        const char* groups;
        const char* extraIps;
    };
    struct RecvCreate
    {
        Source source;
        int colorFormat;
        int bandwidth;
        bool allowFields;
        const char* recvName;
    };
    struct VideoFrame
    {
        int xres, yres;
        std::uint32_t fourCC;
        int rateN, rateD;
        float aspect;
        int formatType;
        std::int64_t timecode;
        std::uint8_t* data;
        int stride;
        const char* metadata;
        std::int64_t timestamp;
    };

    struct Api
    {
        juce::DynamicLibrary lib;
        bool (*initialize) () = nullptr;
        void* (*sendCreate) (const SendCreate*) = nullptr;
        void (*sendDestroy) (void*) = nullptr;
        void (*sendVideo) (void*, const VideoFrame*) = nullptr;
        void* (*findCreate) (const FindCreate*) = nullptr;
        void (*findDestroy) (void*) = nullptr;
        bool (*findWait) (void*, std::uint32_t) = nullptr;
        const Source* (*findSources) (void*, std::uint32_t*) = nullptr;
        void* (*recvCreate) (const RecvCreate*) = nullptr;
        void (*recvDestroy) (void*) = nullptr;
        int (*recvCapture) (void*, VideoFrame*, void*, void*, std::uint32_t) = nullptr;
        void (*recvFreeVideo) (void*, const VideoFrame*) = nullptr;
        bool ready = false;
        std::string reason;
    };

    Api& api ()
    {
        static Api a;
        static std::once_flag once;
        std::call_once (once, []
        {
            juce::StringArray candidates;
#if JUCE_WINDOWS
            for (auto var : { "NDI_RUNTIME_DIR_V6", "NDI_RUNTIME_DIR_V5" })
                if (auto dir = juce::SystemStats::getEnvironmentVariable (var, {}); dir.isNotEmpty())
                    candidates.add (juce::File (dir).getChildFile ("Processing.NDI.Lib.x64.dll").getFullPathName());
            candidates.add ("Processing.NDI.Lib.x64.dll");
#elif JUCE_MAC
            candidates.add ("/usr/local/lib/libndi.dylib");
            candidates.add ("libndi.dylib");
#else
            candidates.addArray ({ "libndi.so.6", "libndi.so.5", "libndi.so" });
#endif
            for (auto& c : candidates)
                if (a.lib.open (c)) break;
            if (a.lib.getNativeHandle() == nullptr)
            {
                a.reason = "NDI-Laufzeit nicht gefunden (kostenlos unter ndi.video, „NDI Tools“ bzw. „NDI Runtime“)";
                return;
            }
            auto sym = [] (auto& fn, const char* name) { fn = reinterpret_cast<std::remove_reference_t<decltype (fn)>> (a.lib.getFunction (name)); return fn != nullptr; };
            bool all = sym (a.initialize, "NDIlib_initialize") && sym (a.sendCreate, "NDIlib_send_create") && sym (a.sendDestroy, "NDIlib_send_destroy")
                    && sym (a.sendVideo, "NDIlib_send_send_video_v2") && sym (a.findCreate, "NDIlib_find_create_v2")
                    && sym (a.findDestroy, "NDIlib_find_destroy") && sym (a.findWait, "NDIlib_find_wait_for_sources")
                    && sym (a.findSources, "NDIlib_find_get_current_sources") && sym (a.recvCreate, "NDIlib_recv_create_v3")
                    && sym (a.recvDestroy, "NDIlib_recv_destroy") && sym (a.recvCapture, "NDIlib_recv_capture_v2")
                    && sym (a.recvFreeVideo, "NDIlib_recv_free_video_v2");
            if (! all) { a.reason = "NDI-Laufzeit zu alt (Version 5 oder neuer nötig)"; return; }
            if (! a.initialize()) { a.reason = "NDI lässt sich auf diesem Rechner nicht starten (CPU nicht unterstützt?)"; return; }
            a.ready = true;
        });
        return a;
    }
}

bool available () { return api().ready; }
std::string unavailableReason () { return api().ready ? std::string() : api().reason; }

std::vector<std::string> findSources (int timeoutMs)
{
    std::vector<std::string> out;
    auto& a = api();
    if (! a.ready) return out;
    FindCreate fc { true, nullptr, nullptr };
    void* f = a.findCreate (&fc);
    if (f == nullptr) return out;
    a.findWait (f, (std::uint32_t) std::max (0, timeoutMs));
    std::uint32_t n = 0;
    const Source* s = a.findSources (f, &n);
    for (std::uint32_t i = 0; s != nullptr && i < n; ++i)
        if (s[i].name != nullptr) out.emplace_back (s[i].name);
    a.findDestroy (f);
    return out;
}

std::vector<std::string> knownSources ()
{
    struct Finder
    {
        std::mutex lock;
        std::vector<std::string> list;
        std::thread worker;
        std::atomic<bool> quit { false };
        Finder()
        {
            worker = std::thread ([this]
            {
                if (! available()) return;
                auto& a = api();
                FindCreate fc { true, nullptr, nullptr };
                void* f = a.findCreate (&fc);
                if (f == nullptr) return;
                while (! quit.load())
                {
                    a.findWait (f, 1000);
                    std::uint32_t n = 0;
                    const Source* s = a.findSources (f, &n);
                    std::vector<std::string> now;
                    for (std::uint32_t i = 0; s != nullptr && i < n; ++i)
                        if (s[i].name != nullptr) now.emplace_back (s[i].name);
                    std::lock_guard<std::mutex> g (lock);
                    list = std::move (now);
                }
                a.findDestroy (f);
            });
        }
        ~Finder()
        {
            quit.store (true);
            if (worker.joinable()) worker.join();
        }
    };
    api(); // zuerst anlegen: wird dadurch erst nach dem Finder abgebaut (Bibliothek bleibt bis zum Ende geladen)
    static Finder finder;
    std::lock_guard<std::mutex> g (finder.lock);
    return finder.list;
}

Sender::Sender (const std::string& name)
{
    auto& a = api();
    if (! a.ready) return;
    SendCreate sc { name.c_str(), nullptr, false, false }; // Takt kommt von der Darstellung
    handle = a.sendCreate (&sc);
}

Sender::~Sender()
{
    if (handle != nullptr) api().sendDestroy (handle);
}

void Sender::sendRgba (const std::uint8_t* data, int w, int h, int rateN, int rateD)
{
    if (handle == nullptr || data == nullptr || w <= 0 || h <= 0) return;
    VideoFrame f {};
    f.xres = w;
    f.yres = h;
    f.fourCC = kFourCC_RGBA;
    f.rateN = rateN;
    f.rateD = rateD;
    f.aspect = (float) w / (float) h;
    f.formatType = kFrameProgressive;
    f.timecode = INT64_MAX; // „von NDI erzeugen“
    f.data = const_cast<std::uint8_t*> (data);
    f.stride = w * 4;
    api().sendVideo (handle, &f);
}

Receiver::Receiver (const std::string& sourceName)
{
    auto& a = api();
    if (! a.ready) return;
    RecvCreate rc {};
    rc.source = { sourceName.c_str(), nullptr };
    rc.colorFormat = kRecvColorRgbxRgba;
    rc.bandwidth = kRecvBandwidthHighest;
    rc.allowFields = false;
    rc.recvName = "AVC Studio";
    handle = a.recvCreate (&rc);
}

Receiver::~Receiver()
{
    if (handle != nullptr) api().recvDestroy (handle);
}

bool Receiver::capture (std::vector<std::uint8_t>& rgba, int& width, int& height, int timeoutMs)
{
    if (handle == nullptr) return false;
    auto& a = api();
    VideoFrame f {};
    if (a.recvCapture (handle, &f, nullptr, nullptr, (std::uint32_t) std::max (0, timeoutMs)) != kFrameTypeVideo) return false;
    bool ok = false;
    if ((f.fourCC == kFourCC_RGBA || f.fourCC == kFourCC_RGBX) && f.data != nullptr && f.xres > 0 && f.yres > 0)
    {
        width = f.xres;
        height = f.yres;
        rgba.resize ((size_t) width * (size_t) height * 4);
        for (int y = 0; y < height; ++y)
            std::memcpy (rgba.data() + (size_t) y * (size_t) width * 4, f.data + (size_t) y * (size_t) f.stride, (size_t) width * 4);
        if (f.fourCC == kFourCC_RGBX)
            for (size_t i = 3; i < rgba.size(); i += 4) rgba[i] = 255;
        ok = true;
    }
    a.recvFreeVideo (handle, &f);
    return ok;
}
} // namespace avc::media::ndi
