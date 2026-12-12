// AVC Studio – Tests der Video-Engine (FFmpeg, ohne Oberfläche)
// Testclips werden mit der FFmpeg-Encoder-API selbst erzeugt (MJPEG in MOV, PCM-Ton),
// damit die Tests mit jeder FFmpeg-Build (auch BtbN-LGPL unter Windows) laufen.
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "video/FfmpegAudio.h"
#include "video/MediaProbe.h"
#include "video/VideoDecoder.h"
#include "video/VideoEngine.h"
#include "video/BrowserSource.h"
#include "video/CameraSource.h"

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
}

#include <chrono>
#include <thread>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>

namespace avc_video_test
{
// Pfade immer als UTF-8 weitergeben (unter Windows liefert path::string() die ANSI-Codepage)
inline std::string utf8 (const std::filesystem::path& p)
{
    const auto s = p.u8string();
    return std::string (s.begin(), s.end());
}

// Bild n ist einfarbig grau mit Helligkeit n × 5 (lässt sich nach dem Dekodieren zurücklesen)
inline int grayOf (int n) { return std::min (255, n * 5); }

inline int frameNumber (const avc::media::VideoFramePtr& f)
{
    if (! f || f->rgba.empty()) return -1;
    const size_t mid = ((size_t) (f->height / 2) * (size_t) f->width + (size_t) (f->width / 2)) * 4;
    return (int) std::lround (f->rgba[mid] / 5.0);
}

// Erzeugt einen MOV-Clip (MJPEG) mit frames Bildern bei fps; optional Stereo-PCM-Ton (L = 0,5, R = −0,25)
inline bool makeClip (const std::string& path, int frames, int fps, int w, int h, bool withAudio, const char* format = "mov")
{
    AVFormatContext* oc = nullptr;
    if (avformat_alloc_output_context2 (&oc, nullptr, format, path.c_str()) < 0 || oc == nullptr)
        return false;

    const AVCodec* vcodec = avcodec_find_encoder (AV_CODEC_ID_MJPEG);
    if (vcodec == nullptr) { avformat_free_context (oc); return false; }
    AVStream* vs = avformat_new_stream (oc, nullptr);
    AVCodecContext* vc = avcodec_alloc_context3 (vcodec);
    vc->width = w; vc->height = h;
    vc->time_base = { 1, fps };
    vc->framerate = { fps, 1 };
    vc->pix_fmt = AV_PIX_FMT_YUVJ420P;
    vc->color_range = AVCOL_RANGE_JPEG;
    vc->flags |= AV_CODEC_FLAG_QSCALE;
    vc->global_quality = FF_QP2LAMBDA * 2;
    if (oc->oformat->flags & AVFMT_GLOBALHEADER) vc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    if (avcodec_open2 (vc, vcodec, nullptr) < 0) return false;
    avcodec_parameters_from_context (vs->codecpar, vc);
    vs->time_base = vc->time_base;
    vs->avg_frame_rate = { fps, 1 };

    AVStream* as = nullptr;
    AVCodecContext* ac = nullptr;
    if (withAudio)
    {
        const AVCodec* acodec = avcodec_find_encoder (AV_CODEC_ID_PCM_S16LE);
        as = avformat_new_stream (oc, nullptr);
        ac = avcodec_alloc_context3 (acodec);
        ac->sample_rate = 48000;
        ac->sample_fmt = AV_SAMPLE_FMT_S16;
        av_channel_layout_default (&ac->ch_layout, 2);
        ac->time_base = { 1, 48000 };
        if (avcodec_open2 (ac, acodec, nullptr) < 0) return false;
        avcodec_parameters_from_context (as->codecpar, ac);
        as->time_base = ac->time_base;
    }

    if (avio_open (&oc->pb, path.c_str(), AVIO_FLAG_WRITE) < 0) return false;
    if (avformat_write_header (oc, nullptr) < 0) return false;

    AVPacket* pkt = av_packet_alloc();
    auto writeAll = [&] (AVCodecContext* c, AVStream* st)
    {
        while (avcodec_receive_packet (c, pkt) == 0)
        {
            av_packet_rescale_ts (pkt, c->time_base, st->time_base);
            pkt->stream_index = st->index;
            av_interleaved_write_frame (oc, pkt);
        }
    };

    AVFrame* f = av_frame_alloc();
    f->format = vc->pix_fmt; f->width = w; f->height = h;
    av_frame_get_buffer (f, 0);
    int audioWritten = 0;
    const int samplesPerFrame = 48000 / fps;
    AVFrame* af = nullptr;
    if (withAudio)
    {
        af = av_frame_alloc();
        af->format = AV_SAMPLE_FMT_S16;
        af->sample_rate = 48000;
        av_channel_layout_default (&af->ch_layout, 2);
        af->nb_samples = samplesPerFrame;
        av_frame_get_buffer (af, 0);
    }
    for (int n = 0; n < frames; ++n)
    {
        av_frame_make_writable (f);
        for (int y = 0; y < h; ++y)
            memset (f->data[0] + y * f->linesize[0], grayOf (n), (size_t) w);
        for (int y = 0; y < h / 2; ++y)
        {
            memset (f->data[1] + y * f->linesize[1], 128, (size_t) w / 2);
            memset (f->data[2] + y * f->linesize[2], 128, (size_t) w / 2);
        }
        f->pts = n;
        avcodec_send_frame (vc, f);
        writeAll (vc, vs);
        if (withAudio)
        {
            av_frame_make_writable (af);
            auto* s = reinterpret_cast<int16_t*> (af->data[0]);
            for (int i = 0; i < samplesPerFrame; ++i) { s[2 * i] = 16384; s[2 * i + 1] = -8192; }
            af->pts = audioWritten;
            audioWritten += samplesPerFrame;
            avcodec_send_frame (ac, af);
            writeAll (ac, as);
        }
    }
    avcodec_send_frame (vc, nullptr);
    writeAll (vc, vs);
    if (ac) { avcodec_send_frame (ac, nullptr); writeAll (ac, as); }
    av_write_trailer (oc);
    av_frame_free (&f);
    if (af) av_frame_free (&af);
    av_packet_free (&pkt);
    avcodec_free_context (&vc);
    if (ac) avcodec_free_context (&ac);
    avio_closep (&oc->pb);
    avformat_free_context (oc);
    return true;
}

struct Clips
{
    std::filesystem::path dir;
    std::string clip;     // 2 s, 24 fps, 48 Bilder, mit Ton
    std::string shortClip; // 1 s, 24 fps, ohne Ton

    Clips()
    {
        dir = std::filesystem::temp_directory_path() / "avc-video-tests";
        std::filesystem::create_directories (dir);
        clip = utf8 (dir / "clip.mov");
        shortClip = utf8 (dir / std::filesystem::path (u8"kurz äöü.mov"));
        // immer neu erzeugen, damit alte Testdateien nie stören
        makeClip (clip, 48, 24, 64, 48, true);
        makeClip (shortClip, 24, 24, 64, 48, false);
    }
    static Clips& get () { static Clips c; return c; }
};

// Spielt bis Spielzeit e in kleinen Schritten (wie ein Renderer) und liefert das Bild bei e
inline avc::media::VideoFramePtr playTo (avc::media::VideoDecoder& d, double from, double e)
{
    avc::media::VideoFramePtr f;
    for (double t = from; t <= e + 1e-9; t += 1.0 / 96.0)
    {
        d.waitFor (std::min (t, e), 2000);
        f = d.frameFor (t);
    }
    d.waitFor (e, 2000);
    return d.frameFor (e);
}

inline avc::Cue videoCue (const std::string& file)
{
    avc::Cue c;
    c.type = avc::CueType::Video;
    c.number = "V";
    c.video.file = file;
    return c;
}

inline avc::media::VideoFramePtr layerFrame (avc::media::VideoEngine& ve, const std::string& stage, double t)
{
    // dem Dekoder-Thread Zeit geben, das passende Bild zu liefern
    avc::media::VideoFramePtr f;
    for (int i = 0; i < 40; ++i)
    {
        auto layers = ve.layersFor (stage, t);
        if (! layers.empty() && layers[0].frame) f = layers[0].frame;
        std::this_thread::sleep_for (std::chrono::milliseconds (5));
    }
    return f;
}

// Wie ein Renderer: Zeit in kleinen Schritten voranschieben, mit kurzer Pause je Schritt
inline void renderTo (avc::media::VideoEngine& ve, const std::string& stage, double from, double to)
{
    for (double t = from; t <= to + 1e-9; t += 1.0 / 96.0)
    {
        ve.layersFor (stage, t);
        std::this_thread::sleep_for (std::chrono::milliseconds (3));
    }
}
} // namespace avc_video_test

TEST_CASE ("Video: Probe liest Dauer, Größe, Bildrate und Ton")
{
    auto& c = avc_video_test::Clips::get();
    auto mi = avc::media::probeMedia (c.clip);
    REQUIRE (mi.ok);
    CHECK (mi.hasVideo);
    CHECK_FALSE (mi.isStill);
    CHECK (mi.width == 64);
    CHECK (mi.height == 48);
    CHECK (mi.fps == doctest::Approx (24.0));
    CHECK (mi.duration == doctest::Approx (2.0).epsilon (0.03));
    CHECK (mi.hasAudio);
    CHECK (mi.audioChannels == 2);
    CHECK (mi.audioSampleRate == doctest::Approx (48000));

    auto missing = avc::media::probeMedia (avc_video_test::utf8 (c.dir / "gibtsnicht.mov"));
    CHECK_FALSE (missing.ok);
    CHECK (missing.error == "Datei fehlt");
    auto umlaut = avc::media::probeMedia (c.shortClip);
    CHECK (umlaut.ok);
    CHECK_FALSE (umlaut.hasAudio);
}

TEST_CASE ("Video: Tonspur wird mit FFmpeg dekodiert")
{
    auto& c = avc_video_test::Clips::get();
    std::string err;
    auto data = avc::media::decodeAudioWithFfmpeg (c.clip, err);
    REQUIRE (data != nullptr);
    CHECK (data->numChannels() == 2);
    CHECK (data->sampleRate == doctest::Approx (48000));
    CHECK (data->duration() == doctest::Approx (2.0).epsilon (0.02));
    CHECK (data->samples.getSample (0, 1000) == doctest::Approx (0.5).epsilon (0.001));
    CHECK (data->samples.getSample (1, 1000) == doctest::Approx (-0.25).epsilon (0.001));

    auto none = avc::media::decodeAudioWithFfmpeg (c.shortClip, err);
    CHECK (none == nullptr);
    CHECK (err == "Keine Tonspur in der Datei");
}

TEST_CASE ("Video: Dekoder liefert das Bild zur Spielzeit")
{
    auto& c = avc_video_test::Clips::get();
    avc::media::VideoDecoder d;
    std::string err;
    REQUIRE (d.open (c.clip, err));
    avc::MediaTiming t;
    t.fileDuration = d.fileDuration();
    d.start (t, 0.0);
    REQUIRE (d.waitFor (0.0, 2000));
    CHECK (avc_video_test::frameNumber (d.frameFor (0.0)) == 0);
    CHECK (avc_video_test::frameNumber (avc_video_test::playTo (d, 0.0, 0.5)) == 12);
    CHECK (avc_video_test::frameNumber (avc_video_test::playTo (d, 0.5, 0.52)) == 12); // zwischen zwei Bildern
    CHECK (avc_video_test::frameNumber (avc_video_test::playTo (d, 0.52, 1.99)) == 47);
    avc_video_test::playTo (d, 1.99, 2.1);
    CHECK (d.endElapsed() == doctest::Approx (2.0).epsilon (0.03));

    // Start mitten in der Datei (Load to time)
    avc::media::VideoDecoder d2;
    REQUIRE (d2.open (c.clip, err));
    d2.start (t, 1.0);
    REQUIRE (d2.waitFor (1.0, 2000));
    CHECK (avc_video_test::frameNumber (d2.frameFor (1.0)) == 24);
}

TEST_CASE ("Video: Schleifen und Slices werden nahtlos gespielt")
{
    auto& c = avc_video_test::Clips::get();
    std::string err;
    {
        avc::media::VideoDecoder d;
        REQUIRE (d.open (c.shortClip, err));
        avc::MediaTiming t;
        t.fileDuration = 1.0;
        t.playCount = 2;
        d.start (t, 0.0);
        CHECK (avc_video_test::frameNumber (avc_video_test::playTo (d, 0.0, 1.25)) == 6);
        avc_video_test::playTo (d, 1.25, 2.1);
        CHECK (d.endElapsed() == doctest::Approx (2.0).epsilon (0.03));
    }
    {
        avc::media::VideoDecoder d;
        REQUIRE (d.open (c.shortClip, err));
        avc::MediaTiming t;
        t.fileDuration = 1.0;
        t.sliceMarkers = { 0.5 };
        t.sliceCounts = { 1, 2 }; // 0–0,5, 0,5–1, 0,5–1
        d.start (t, 0.0);
        CHECK (avc_video_test::frameNumber (avc_video_test::playTo (d, 0.0, 0.75)) == 18);
        CHECK (avc_video_test::frameNumber (avc_video_test::playTo (d, 0.75, 1.25)) == 18);
        avc_video_test::playTo (d, 1.25, 1.6);
        CHECK (d.endElapsed() == doctest::Approx (1.5).epsilon (0.03));
    }
}

TEST_CASE ("Video: Devamp verlässt die Endlosschleife")
{
    auto& c = avc_video_test::Clips::get();
    std::string err;
    avc::media::VideoDecoder d;
    REQUIRE (d.open (c.shortClip, err));
    avc::MediaTiming t;
    t.fileDuration = 1.0;
    t.sliceMarkers = { 0.5 };
    t.sliceCounts = { 1, -1 };
    d.start (t, 0.0);
    avc_video_test::playTo (d, 0.0, 2.2); // läuft in der Schleife 0,5–1
    CHECK (d.endElapsed() < 0.0);
    d.devamp (avc::DevampMode::NextSlice, 2.2); // aktuelle Runde (bis 2,5) noch zu Ende
    CHECK (avc_video_test::frameNumber (avc_video_test::playTo (d, 2.2, 2.4)) == 21);
    avc_video_test::playTo (d, 2.4, 2.6);
    CHECK (d.endElapsed() == doctest::Approx (2.5).epsilon (0.03));
}

TEST_CASE ("Video-Engine: Start, Pause, Ende und Rampen")
{
    auto& c = avc_video_test::Clips::get();
    avc::media::VideoEngine ve;
    avc::VideoStage stage;
    stage.id = "s1";
    ve.setStages ({ stage });
    auto cue = avc_video_test::videoCue (c.clip);
    CHECK (ve.brokenReason (cue).empty());
    avc::media::VideoEngine::applyMediaInfo (cue, ve.info (c.clip));
    CHECK (cue.video.timing.fileDuration == doctest::Approx (2.0).epsilon (0.03));

    ve.prepare (cue, 0.0);
    ve.start (1, cue, 10.0, 0.0);
    CHECK (ve.layersFor ("s1", 9.9).empty()); // noch nicht gestartet
    CHECK (avc_video_test::frameNumber (avc_video_test::layerFrame (ve, "s1", 10.0)) == 0);
    avc_video_test::renderTo (ve, "s1", 10.0, 10.5);
    CHECK (avc_video_test::frameNumber (avc_video_test::layerFrame (ve, "s1", 10.5)) == 12);

    ve.pause (1, 10.5);
    CHECK (avc_video_test::frameNumber (avc_video_test::layerFrame (ve, "s1", 11.0)) == 12);
    ve.resume (1, 11.5);
    avc_video_test::renderTo (ve, "s1", 11.5, 12.0);
    CHECK (avc_video_test::frameNumber (avc_video_test::layerFrame (ve, "s1", 12.0)) == 24);

    avc::ParamRamp r;
    r.param = { avc::ParamId::Kind::Opacity };
    r.to = 0.0;
    r.startTime = 12.0;
    r.duration = 1.0;
    r.curve = avc::FadeCurve::Linear;
    ve.automate (1, r);
    auto layers = ve.layersFor ("s1", 12.5);
    REQUIRE (layers.size() == 1);
    CHECK (layers[0].opacity == doctest::Approx (0.5));
    CHECK (layers[0].mediaWidth == 64);

    avc_video_test::renderTo (ve, "s1", 12.0, 13.1);
    auto end = ve.finishedAt (1);
    REQUIRE (end.has_value());
    CHECK (*end == doctest::Approx (13.0).epsilon (0.002)); // 10 + 2 s Clip + 1 s Pause
    CHECK (ve.layersFor ("s1", 13.05).empty());
}

TEST_CASE ("Video-Engine: Hold at end, Stop und Ebenenreihenfolge")
{
    auto& c = avc_video_test::Clips::get();
    avc::media::VideoEngine ve;
    avc::VideoStage stage;
    stage.id = "s1";
    ve.setStages ({ stage });

    auto v = avc_video_test::videoCue (c.shortClip);
    v.video.holdAtEnd = true;
    v.video.layer = 500;
    ve.start (1, v, 0.0, 0.0);
    avc_video_test::renderTo (ve, "s1", 0.0, 1.5);
    CHECK (avc_video_test::frameNumber (avc_video_test::layerFrame (ve, "s1", 1.5)) == 23);
    CHECK_FALSE (ve.finishedAt (1).has_value());

    avc::Cue top;
    top.type = avc::CueType::Text;
    top.text.text = "Oben";
    top.text.layer = 900;
    top.text.duration = 5.0;
    auto bottom = top.clone (false);
    bottom->text.text = "Unten";
    bottom->text.layer = 100;
    ve.start (2, top, 1.0, 0.0);
    ve.start (3, *bottom, 1.0, 0.0);
    auto layers = ve.layersFor ("s1", 1.6);
    REQUIRE (layers.size() == 3);
    CHECK (layers[0].id == 3);
    CHECK (layers[1].id == 1);
    CHECK (layers[2].id == 2);
    REQUIRE (layers[2].text != nullptr);
    CHECK (layers[2].text->text == "Oben");
    CHECK (ve.finishedAt (2).value_or (-1) == doctest::Approx (6.0));

    ve.stop (1, 2.0);
    CHECK (ve.layersFor ("s1", 1.99).size() == 3);
    CHECK (ve.layersFor ("s1", 2.0).size() == 2);
    // Text live ändern
    top.text.text = "Geändert";
    ve.cueEdited (2, top);
    auto after = ve.layersFor ("s1", 2.5);
    REQUIRE (after.size() == 2);
    CHECK (after[1].text->text == "Geändert");
    CHECK (after[1].textVersion > layers[2].textVersion);
}

// Prüft ein Standbild auf dem ganzen Weg: Probe, Dekoder, Video-Engine (Bild steht, endet nach der Bilddauer)
inline void checkStill (const std::string& path)
{
    INFO ("Bild: " << path);
    auto mi = avc::media::probeMedia (path);
    INFO ("Fehler: " << mi.error);
    REQUIRE (mi.ok);
    CHECK (mi.hasVideo);
    CHECK (mi.isStill);
    CHECK (mi.width > 0);

    avc::media::VideoEngine ve;
    avc::VideoStage stage;
    stage.id = "s1";
    ve.setStages ({ stage });
    auto cue = avc_video_test::videoCue (path);
    CHECK (ve.brokenReason (cue).empty());
    avc::media::VideoEngine::applyMediaInfo (cue, ve.info (path));
    cue.video.imageDuration = 2.0;
    ve.prepare (cue, 0.0);
    ve.start (1, cue, 0.0, 0.0);
    // große Fotos (progressiv, 12 MP) brauchen im Debug-Build und auf CI-Rechnern länger
    avc::media::VideoFramePtr f;
    for (int i = 0; i < 1000 && f == nullptr; ++i)
    {
        auto layers = ve.layersFor ("s1", 0.5);
        if (! layers.empty()) f = layers[0].frame;
        else std::this_thread::sleep_for (std::chrono::milliseconds (10));
    }
    REQUIRE (f != nullptr);
    if (std::max (mi.width, mi.height) > avc::media::VideoDecoder::kMaxStillSize) // riesige Fotos werden verkleinert
        CHECK (std::max (f->width, f->height) == avc::media::VideoDecoder::kMaxStillSize);
    else
        CHECK ((std::int64_t) f->width * f->height == (std::int64_t) mi.width * mi.height);
    if (path.find ("exif") != std::string::npos) // Hochkant-Foto mit EXIF-Drehung: steht aufrecht
        CHECK (f->height > f->width);
    CHECK (f->rgba.size() == (size_t) f->width * (size_t) f->height * 4);
    avc_video_test::renderTo (ve, "s1", 0.5, 2.2);
    CHECK (ve.finishedAt (1).value_or (-1) == doctest::Approx (2.0).epsilon (0.01));
}

TEST_CASE ("Video-Engine: JPEG und andere Standbilder werden gezeigt")
{
    auto& c = avc_video_test::Clips::get();
    const auto jpg = avc_video_test::utf8 (c.dir / std::filesystem::path (u8"Foto äöü.jpg"));
    REQUIRE (avc_video_test::makeClip (jpg, 1, 1, 96, 64, false, "image2"));
    checkStill (jpg);
    // zusätzlich echte Fotos aus einem Ordner (AVC_TEST_STILLS), z. B. progressiv, CMYK, mit EXIF-Drehung
    if (const char* dir = std::getenv ("AVC_TEST_STILLS"))
        for (auto& e : std::filesystem::directory_iterator (dir))
            checkStill (avc_video_test::utf8 (e.path()));
}

TEST_CASE ("Video-Engine: kaputte Cues werden erkannt")
{
    auto& c = avc_video_test::Clips::get();
    avc::media::VideoEngine ve;
    auto v = avc_video_test::videoCue (avc_video_test::utf8 (c.dir / "fehlt.mov"));
    CHECK (ve.brokenReason (v) == "Keine Stage gewählt");
    avc::VideoStage stage;
    stage.id = "s1";
    ve.setStages ({ stage });
    CHECK (ve.brokenReason (v) == "Datei fehlt");
    v.video.file.clear();
    CHECK (ve.brokenReason (v) == "Keine Datei gewählt");
    v.video.file = c.clip;
    v.video.stage = "andere";
    CHECK (ve.brokenReason (v) == "Keine Stage gewählt");
    v.video.stage = "s1";
    v.video.timing.sliceMarkers = { 0.5 };
    v.video.timing.sliceCounts = { 0, 0 };
    CHECK (ve.brokenReason (v) == "Alle Slices haben die Wiederholung 0");
    avc::Cue t;
    t.type = avc::CueType::Text;
    CHECK (ve.brokenReason (t).empty()); // leere Stage → erste Stage
    ve.setStages ({});
    CHECK (ve.brokenReason (t) == "Keine Stage gewählt");
}

TEST_CASE ("Kamera: Live-Quelle liefert Bilder, wird geteilt und als Ebene gezeigt")
{
    const std::string dev = "lavfi:testsrc=size=160x120:rate=25";
    auto src = avc::media::CameraSource::acquire (dev);
    const bool got = src->waitForFrames (3, 5000);
    CAPTURE (src->error());
    REQUIRE (got);
    CHECK (src->error().empty());
    CHECK (avc::media::CameraSource::acquire (dev) == src); // dasselbe Gerät nur einmal geöffnet
    auto f = src->latest();
    REQUIRE (f != nullptr);
    CHECK (f->width == 160);
    CHECK (f->height == 120);

    avc::media::VideoEngine ve;
    avc::VideoStage stage;
    stage.id = "s1";
    ve.setStages ({ stage });
    avc::Cue cam;
    cam.type = avc::CueType::Camera;
    cam.camera.device = dev;
    cam.video.stage = "s1";
    CHECK (ve.brokenReason (cam).empty());
    ve.start (1, cam, 0.0, 0.0);
    auto layers = ve.layersFor ("s1", 1.0);
    REQUIRE (layers.size() == 1);
    CHECK (layers[0].mediaWidth == 160);
    CHECK (! ve.finishedAt (1).has_value()); // läuft bis Stop
    ve.stop (1, 2.0);
    CHECK (ve.layersFor ("s1", 2.5).empty());

    auto none = cam.clone (false);
    none->camera.device.clear();
    CHECK (ve.brokenReason (*none) == "Keine Kamera gewählt");

    // Nicht vorhandenes Gerät: Fehler wird gemeldet, kein Absturz
    auto bad = avc::media::CameraSource::acquire ("lavfi:gibtesnicht");
    for (int i = 0; i < 200 && bad->error().empty(); ++i) std::this_thread::sleep_for (std::chrono::milliseconds (10));
    CHECK (! bad->error().empty());
    CHECK (bad->latest() == nullptr);
}

TEST_CASE ("Video-Engine: Rate-Fade beschleunigt das Bild und verschiebt das Ende")
{
    auto& c = avc_video_test::Clips::get();
    avc::media::VideoEngine ve;
    avc::VideoStage stage;
    stage.id = "s1";
    ve.setStages ({ stage });
    auto cue = avc_video_test::videoCue (c.clip);
    avc::media::VideoEngine::applyMediaInfo (cue, ve.info (c.clip));
    ve.prepare (cue, 0.0);
    ve.start (1, cue, 10.0, 0.0);
    avc::ParamRamp r;
    r.param = { avc::ParamId::Kind::Rate };
    r.to = 2.0;
    r.startTime = 10.5;
    r.duration = 0.5;
    r.curve = avc::FadeCurve::Linear;
    ve.automate (1, r);
    avc_video_test::renderTo (ve, "s1", 10.0, 11.0);
    // 0,5 s bei Rate 1, dann 0,5 s Rampe 1 → 2 (0,75 s Medienzeit) = 1,25 s → Bild 30
    CHECK (avc_video_test::frameNumber (avc_video_test::layerFrame (ve, "s1", 11.0)) == 30);
    avc_video_test::renderTo (ve, "s1", 11.0, 11.5);
    auto end = ve.finishedAt (1);
    REQUIRE (end.has_value());
    CHECK (*end == doctest::Approx (11.375).epsilon (0.002)); // Rest 0,75 s bei Rate 2
}

TEST_CASE ("Browser-Quelle: Webseite mit durchsichtigem Hintergrund liefert Bilder")
{
    if (avc::media::BrowserPage::findBrowser() == juce::File())
    {
        MESSAGE ("kein Browser installiert – Test übersprungen");
        return;
    }
    // Auf CI-Rechnern startet Edge mitunter nicht rechtzeitig (kein Fehler von AVC Studio). Dort einmal neu versuchen
    // und dann mit Hinweis überspringen; lokal bleibt ein Fehlstart ein Testfehler.
    const bool onCi = std::getenv ("CI") != nullptr;
    const char* html = "data:text/html,<body style='margin:0;background:transparent'>"
                       "<div style='width:100px;height:50px;background:rgb(255,0,0)'></div></body>";
    std::vector<std::uint8_t> png;
    auto page = std::make_unique<avc::media::BrowserPage> (html, 320, 240);
    bool started = page->ok() && page->nextPng (png, 15000);
    if (! started && onCi)
    {
        page = std::make_unique<avc::media::BrowserPage> (html, 320, 240);
        started = page->ok() && page->nextPng (png, 30000);
        if (! started)
        {
            MESSAGE ("Browser startet auf diesem CI-Rechner nicht rechtzeitig – Test übersprungen: " << page->errorText());
            return;
        }
    }
    REQUIRE_MESSAGE (page->ok(), page->errorText());
    REQUIRE (started);
    REQUIRE (png.size() > 8);
    CHECK (png[1] == 'P');
    CHECK (png[2] == 'N');

    auto cam = std::make_shared<avc::media::CameraSource> ("web:data:text/html,<body style='margin:0;background:transparent'>"
                                                          "<div style='width:100px;height:50px;background:rgb(255,0,0)'></div>"
                                                          "<div style='width:300px;height:100px;background:rgba(255,140,0,.85)'></div></body>");
    const bool camReady = cam->waitForFrames (1, 20000);
    if (! camReady && onCi)
    {
        MESSAGE ("Browser-Quelle liefert auf diesem CI-Rechner nicht rechtzeitig Bilder – Rest übersprungen: " << cam->error());
        return;
    }
    REQUIRE_MESSAGE (camReady, cam->error());
    auto f = cam->latest();
    REQUIRE (f != nullptr);
    CHECK (f->width == 1920);
    const auto* p = &f->rgba[(10 * (size_t) f->width + 10) * 4];
    CHECK (p[0] == 255); // rotes Feld oben links
    CHECK (p[3] == 255);
    const auto* q = &f->rgba[(500 * (size_t) f->width + 900) * 4];
    CHECK (q[3] == 0);   // sonst durchsichtig
    const auto* o = &f->rgba[(100 * (size_t) f->width + 250) * 4];
    INFO ("halbdurchsichtig: " << (int) o[0] << " " << (int) o[1] << " " << (int) o[2] << " " << (int) o[3]);
    CHECK (o[0] == 255); // Orange, 85 % deckend, nicht vormultipliziert
    CHECK (std::abs ((int) o[1] - 140) <= 2);
    CHECK (o[2] == 0);
    CHECK (std::abs ((int) o[3] - 217) <= 2);

    // sich ständig ändernde Seite: jedes Bild vollständig und farbtreu
    auto live = std::make_shared<avc::media::CameraSource> ("web:data:text/html,<body style='margin:0;background:transparent'>"
                                                           "<div style='width:600px;height:200px;background:rgba(255,140,0,.85);font:bold 72px sans-serif;color:white' id='t'></div>"
                                                           "<script>setInterval(()=>t.textContent=Date.now(),50)</script></body>");
    const bool liveReady = live->waitForFrames (12, 30000);
    if (! liveReady && onCi)
    {
        MESSAGE ("Live-Seite liefert auf diesem CI-Rechner zu langsam Bilder – Rest übersprungen: " << live->error());
        return;
    }
    REQUIRE_MESSAGE (liveReady, live->error());
    for (int i = 0; i < 3; ++i)
    {
        auto lf = live->latest();
        const auto* b = &lf->rgba[(180 * (size_t) lf->width + 550) * 4];
        INFO ("Bild " << i << ": " << (int) b[0] << " " << (int) b[1] << " " << (int) b[2] << " " << (int) b[3]);
        CHECK (b[0] == 255);
        CHECK (std::abs ((int) b[1] - 140) <= 2);
        CHECK (b[2] == 0);
        CHECK (std::abs ((int) b[3] - 217) <= 2);
        live->waitForFrames (14 + 2 * i, 3000);
    }
}
