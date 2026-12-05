// SPDX-License-Identifier: AGPL-3.0-or-later
#include "VideoDecoder.h"

#include "FfmpegUtil.h"
#include "MediaProbe.h"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace avc::media
{
struct VideoDecoder::Impl
{
    ff::FormatCtx fmt;
    ff::CodecCtx cc;
    int stream = -1;
    double timeBase = 0.0;
    std::int64_t startTs = 0;   // Startzeit des Streams (Zeitbasis-Einheiten)
    SwsContext* sws = nullptr;
    AVFrame* pending = nullptr; // bereits dekodiertes Bild hinter dem Abschnittsende (für nahtlose Slices)
    double pendingPts = 0.0;
    double contPos = -1.0;      // Dateiposition, an der der Dekoder ohne Seek weitermachen kann
    bool eof = false;

    ~Impl()
    {
        if (sws) sws_freeContext (sws);
        if (pending) av_frame_free (&pending);
    }

    double ptsOf (const AVFrame* f) const
    {
        std::int64_t ts = f->best_effort_timestamp;
        if (ts == AV_NOPTS_VALUE) ts = f->pts;
        if (ts == AV_NOPTS_VALUE) return 0.0;
        return (double) (ts - startTs) * timeBase;
    }
};

VideoDecoder::VideoDecoder() : impl (std::make_unique<Impl>())
{
    ff::quietLogs();
}

VideoDecoder::~VideoDecoder()
{
    quit.store (true);
    {
        std::lock_guard<std::mutex> g (lock);
        generation.fetch_add (1);
    }
    cv.notify_all();
    if (worker.joinable())
        worker.join();
}

bool VideoDecoder::open (const std::string& p, std::string& error)
{
    path = p;
    if (! ff::fileExists (p))
    {
        error = "Datei fehlt";
        return false;
    }
    if (int r = impl->fmt.open (p); r < 0)
    {
        error = "Datei kann nicht gelesen werden: " + ff::errorText (r);
        return false;
    }
    impl->stream = av_find_best_stream (impl->fmt.ctx, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (impl->stream < 0)
    {
        error = "Keine Bildspur in der Datei";
        return false;
    }
    AVStream* st = impl->fmt.ctx->streams[impl->stream];
    const AVCodec* codec = avcodec_find_decoder (st->codecpar->codec_id);
    if (codec == nullptr)
    {
        const AVCodecDescriptor* d = avcodec_descriptor_get (st->codecpar->codec_id);
        error = std::string ("Codec wird nicht unterstützt: ") + (d ? d->name : "unbekannt");
        return false;
    }
    impl->cc.ctx = avcodec_alloc_context3 (codec);
    avcodec_parameters_to_context (impl->cc.ctx, st->codecpar);
    impl->cc.ctx->thread_count = 0; // automatisch
    impl->cc.ctx->thread_type = FF_THREAD_FRAME | FF_THREAD_SLICE;
    if (int r = avcodec_open2 (impl->cc.ctx, codec, nullptr); r < 0)
    {
        error = "Dekoder kann nicht geöffnet werden: " + ff::errorText (r);
        return false;
    }
    w = st->codecpar->width;
    h = st->codecpar->height;
    if (w <= 0 || h <= 0 || w > kMaxVideoDimension || h > kMaxVideoDimension)
    {
        error = w > kMaxVideoDimension || h > kMaxVideoDimension ? "Bild größer als 16000 px" : "Bildgröße unbekannt";
        return false;
    }
    impl->timeBase = av_q2d (st->time_base);
    impl->startTs = st->start_time == AV_NOPTS_VALUE ? 0 : st->start_time;
    const AVRational fr = st->avg_frame_rate.num > 0 ? st->avg_frame_rate : st->r_frame_rate;
    if (fr.num > 0 && fr.den > 0)
        frameDur = 1.0 / av_q2d (fr);
    still = ff::isStillCodec (st->codecpar->codec_id, impl->fmt.ctx);
    if (impl->fmt.ctx->duration != AV_NOPTS_VALUE && impl->fmt.ctx->duration > 0)
        duration = (double) impl->fmt.ctx->duration / AV_TIME_BASE;
    else if (st->duration != AV_NOPTS_VALUE)
        duration = st->duration * impl->timeBase;
    capacity = (std::int64_t) w * h > 2200000 ? 4 : 8;
    return true;
}

void VideoDecoder::start (const MediaTiming& t, double elapsed)
{
    {
        std::lock_guard<std::mutex> g (lock);
        timing = t;
        if (timing.fileDuration <= 0.0)
            timing.fileDuration = duration;
        restartAt = std::max (0.0, elapsed);
        consumerAt = restartAt;
        ring.clear();
        generation.fetch_add (1);
    }
    if (! worker.joinable())
        worker = std::thread ([this] { threadLoop(); });
    cv.notify_all();
}

void VideoDecoder::devamp (DevampMode mode, double elapsed)
{
    {
        std::lock_guard<std::mutex> g (lock);
        devamps.push_back ({ elapsed, mode });
        restartAt = elapsed;
        // Bilder nach dem Devamp-Zeitpunkt verwerfen, das aktuelle bleibt stehen
        while (! ring.empty() && ring.back()->stamp > elapsed && ring.size() > 1)
            ring.pop_back();
        if (! ring.empty() && ring.back()->stamp > elapsed)
            ring.pop_back();
        endStamp.store (-1.0);
        generation.fetch_add (1);
    }
    cv.notify_all();
}

VideoFramePtr VideoDecoder::frameFor (double elapsed)
{
    VideoFramePtr result;
    {
        std::lock_guard<std::mutex> g (lock);
        consumerAt = elapsed;
        int best = -1;
        for (int i = 0; i < (int) ring.size(); ++i)
            if (ring[(size_t) i]->stamp <= elapsed + 1e-9) best = i;
            else break;
        if (best >= 0)
        {
            for (int i = 0; i < best; ++i)
                ring.pop_front();
            last = ring.front();
            result = last;
        }
        else
            result = last; // Dekoder hängt hinterher oder Ende erreicht: letztes Bild stehen lassen
    }
    cv.notify_all();
    return result;
}

VideoFramePtr VideoDecoder::lastFrame ()
{
    std::lock_guard<std::mutex> g (lock);
    if (last) return last;
    return ring.empty() ? nullptr : ring.front();
}

bool VideoDecoder::waitFor (double elapsed, int timeoutMs)
{
    std::unique_lock<std::mutex> g (lock);
    return fresh.wait_for (g, std::chrono::milliseconds (timeoutMs), [&]
    {
        if (! ring.empty() && ring.back()->stamp >= elapsed - 1e-9) return true;
        const double e = endStamp.load();
        return e >= 0.0 && (ring.empty() || ring.back()->stamp <= e);
    });
}

void VideoDecoder::push (VideoFramePtr f, std::uint64_t gen)
{
    std::unique_lock<std::mutex> g (lock);
    cv.wait (g, [&] { return shouldRestart (gen) || (int) ring.size() < capacity; });
    if (shouldRestart (gen))
        return;
    ring.push_back (std::move (f));
    fresh.notify_all();
}

void VideoDecoder::threadLoop ()
{
    while (! quit.load())
    {
        std::uint64_t gen;
        double startElapsed;
        MediaTiming t;
        std::vector<std::pair<double, DevampMode>> hist;
        {
            std::lock_guard<std::mutex> g (lock);
            gen = generation.load();
            startElapsed = restartAt;
            t = timing;
            hist = devamps;
        }

        if (still)
        {
            // Standbild: einmal dekodieren
            double base = 0.0;
            PlaybackProgram prog;
            MediaTiming st;
            st.fileDuration = 1.0;
            prog.setup (st);
            bool needFrame;
            {
                std::lock_guard<std::mutex> g (lock);
                needFrame = last == nullptr && ring.empty();
            }
            if (needFrame)
                decodeSegment (prog, base, gen);
            endStamp.store (0.0);
        }
        else
        {
            PlaybackProgram prog;
            prog.setup (t);
            // Devamp-Verlauf nachspielen, dann an die Startposition
            double replayed = 0.0;
            std::sort (hist.begin(), hist.end(), [] (auto& a, auto& b) { return a.first < b.first; });
            for (auto& [e, m] : hist)
            {
                if (e > startElapsed + 1e-9) break;
                prog.advance (e - replayed, [] (double, double) {});
                prog.devamp (m);
                replayed = e;
            }
            prog.advance (std::max (0.0, startElapsed - replayed), [] (double, double) {});
            double cur = startElapsed;
            impl->contPos = -1.0; // nach Neustart immer seeken
            while (! prog.finished() && ! shouldRestart (gen))
            {
                if (! decodeSegment (prog, cur, gen))
                    break;
            }
            if (! shouldRestart (gen) && prog.finished())
            {
                endStamp.store (cur);
                std::lock_guard<std::mutex> g (lock);
                fresh.notify_all();
            }
        }

        // warten auf Neustart oder Ende
        std::unique_lock<std::mutex> g (lock);
        cv.wait (g, [&] { return quit.load() || generation.load() != gen; });
    }
}

// Dekodiert den aktuellen Durchgang des Abschnitts ab prog.position() und rückt das Programm weiter.
// cur = Spielzeit an der aktuellen Position (wird erhöht). Liefert false bei Neustart/Abbruch.
bool VideoDecoder::decodeSegment (PlaybackProgram& prog, double& cur, std::uint64_t gen)
{
    const double from = prog.position();
    const double to = still ? 1e9 : prog.segmentEnd();
    AVCodecContext* cc = impl->cc.ctx;
    AVFormatContext* fc = impl->fmt.ctx;
    const double half = frameDur * 0.5;

    const bool continuing = impl->contPos >= 0.0 && std::abs (from - impl->contPos) < 1e-6;
    if (! continuing)
    {
        if (impl->pending) av_frame_free (&impl->pending);
        const std::int64_t ts = impl->startTs + (std::int64_t) std::floor (from / impl->timeBase);
        av_seek_frame (fc, impl->stream, ts, AVSEEK_FLAG_BACKWARD);
        avcodec_flush_buffers (cc);
        impl->eof = false;
    }

    auto emit = [&] (AVFrame* f, double pts) -> bool
    {
        auto out = std::make_shared<VideoFrame>();
        out->width = f->width;
        out->height = f->height;
        out->rgba.resize ((size_t) f->width * (size_t) f->height * 4);
        // veraltete „J“-Formate (Vollbereich) auf die normalen Formate mit Bereichsangabe abbilden
        AVPixelFormat src = (AVPixelFormat) f->format;
        bool fullRange = f->color_range == AVCOL_RANGE_JPEG;
        switch (src)
        {
            case AV_PIX_FMT_YUVJ420P: src = AV_PIX_FMT_YUV420P; fullRange = true; break;
            case AV_PIX_FMT_YUVJ422P: src = AV_PIX_FMT_YUV422P; fullRange = true; break;
            case AV_PIX_FMT_YUVJ444P: src = AV_PIX_FMT_YUV444P; fullRange = true; break;
            case AV_PIX_FMT_YUVJ440P: src = AV_PIX_FMT_YUV440P; fullRange = true; break;
            default: break;
        }
        impl->sws = sws_getCachedContext (impl->sws, f->width, f->height, src,
                                          f->width, f->height, AV_PIX_FMT_RGBA, SWS_POINT, nullptr, nullptr, nullptr);
        if (impl->sws == nullptr)
            return false;
        {
            const int cs = f->colorspace == AVCOL_SPC_BT709 ? SWS_CS_ITU709 : SWS_CS_DEFAULT;
            sws_setColorspaceDetails (impl->sws, sws_getCoefficients (cs), fullRange ? 1 : 0,
                                      sws_getCoefficients (SWS_CS_DEFAULT), 1, 0, 1 << 16, 1 << 16);
        }
        uint8_t* dst[4] = { out->rgba.data(), nullptr, nullptr, nullptr };
        int dstStride[4] = { f->width * 4, 0, 0, 0 };
        sws_scale (impl->sws, f->data, f->linesize, 0, f->height, dst, dstStride);
        out->pts = pts;
        out->stamp = still ? 0.0 : cur + std::max (0.0, pts - from);
        out->serial = serials.fetch_add (1);
        push (std::move (out), gen);
        return ! shouldRestart (gen);
    };

    bool passDone = false;
    // ein beim letzten Abschnitt übrig gebliebenes Bild zuerst
    if (continuing && impl->pending)
    {
        const double pts = impl->pendingPts;
        AVFrame* f = impl->pending;
        impl->pending = nullptr;
        if (pts >= to - 1e-6 && ! still)
        {
            impl->pending = f; // gehört noch weiter nach hinten
            impl->pendingPts = pts;
            passDone = true;
        }
        else
        {
            const bool ok = emit (f, pts);
            av_frame_free (&f);
            if (! ok) return false;
        }
    }

    ff::Packet pkt;
    ff::Frame frm;
    bool gotAny = false;
    while (! passDone)
    {
        if (shouldRestart (gen)) return false;
        int r = avcodec_receive_frame (cc, frm.f);
        if (r == 0)
        {
            const double pts = impl->ptsOf (frm.f);
            if (! still && pts < from - half - 1e-9)
            {
                av_frame_unref (frm.f);
                continue; // vor dem Abschnitt (nach Seek)
            }
            if (! still && pts >= to - 1e-6)
            {
                if (impl->pending) av_frame_free (&impl->pending);
                impl->pending = av_frame_clone (frm.f);
                impl->pendingPts = pts;
                av_frame_unref (frm.f);
                passDone = true;
                break;
            }
            const bool ok = emit (frm.f, pts);
            av_frame_unref (frm.f);
            gotAny = true;
            if (! ok) return false;
            if (still) { passDone = true; break; }
            continue;
        }
        if (r == AVERROR_EOF)
        {
            passDone = true;
            impl->eof = true;
            break;
        }
        if (r != AVERROR (EAGAIN))
        {
            passDone = true; // Dekodierfehler: Abschnitt beenden statt hängen
            break;
        }
        // Pakete nachschieben
        if (impl->eof)
        {
            passDone = true;
            break;
        }
        const int rr = av_read_frame (fc, pkt.p);
        if (rr < 0)
        {
            avcodec_send_packet (cc, nullptr); // Dekoder leeren
            impl->eof = true;
            // restliche Bilder holen
            while (avcodec_receive_frame (cc, frm.f) == 0)
            {
                const double pts = impl->ptsOf (frm.f);
                if ((still || pts >= from - half - 1e-9) && (still || pts < to - 1e-6))
                {
                    const bool ok = emit (frm.f, pts);
                    gotAny = true;
                    if (! ok) { av_frame_unref (frm.f); return false; }
                }
                av_frame_unref (frm.f);
            }
            passDone = true;
            break;
        }
        if (pkt.p->stream_index == impl->stream)
            avcodec_send_packet (cc, pkt.p);
        av_packet_unref (pkt.p);
    }
    (void) gotAny;

    if (still)
        return true;

    // Durchgang beendet: Programm weiterrücken
    const double segLen = std::max (0.0, to - from);
    cur += segLen;
    prog.advance (segLen, [] (double, double) {});
    // nahtlos weiter, wenn der nächste Abschnitt direkt anschließt
    impl->contPos = (! prog.finished() && ! impl->eof && std::abs (prog.position() - to) < 1e-6) ? to : -1.0;
    return true;
}
} // namespace avc::media
