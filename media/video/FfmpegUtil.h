// AVC Studio – kleine Hilfen für FFmpeg (nur in .cpp-Dateien einbinden)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/display.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libavutil/time.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <atomic>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace avc::media::ff
{
// FFmpeg-Konsolenmeldungen auf Fehler beschränken
inline void quietLogs () { av_log_set_level (AV_LOG_ERROR); }

inline std::filesystem::path toPath (const std::string& s)
{
    return std::filesystem::path (std::u8string (reinterpret_cast<const char8_t*> (s.data()), s.size()));
}

inline bool fileExists (const std::string& utf8)
{
    std::error_code ec;
    return ! utf8.empty() && std::filesystem::is_regular_file (toPath (utf8), ec);
}

inline std::string errorText (int err)
{
    char buf[AV_ERROR_MAX_STRING_SIZE] = {};
    av_strerror (err, buf, sizeof buf);
    return buf;
}

struct FormatCtx
{
    AVFormatContext* ctx = nullptr;
    // Frist (Mikrosekunden, 0 = keine) – Heap, damit der Zeiger in ctx beim Verschieben gültig bleibt
    std::unique_ptr<std::atomic<std::int64_t>> deadline { new std::atomic<std::int64_t> (0) };
    ~FormatCtx() { if (ctx) avformat_close_input (&ctx); }
    // FFmpeg erwartet UTF-8-Pfade (unter Windows wandelt das file-Protokoll selbst in UTF-16 um).
    // Das Öffnen bricht nach timeoutSeconds ab: eine hängende Netzfreigabe darf keinen Thread für immer blockieren.
    int open (const std::string& utf8, double timeoutSeconds = 15.0)
    {
        ctx = avformat_alloc_context();
        if (ctx == nullptr) return AVERROR (ENOMEM);
        ctx->interrupt_callback.opaque = deadline.get();
        ctx->interrupt_callback.callback = [] (void* q)
        {
            const auto d = static_cast<std::atomic<std::int64_t>*> (q)->load();
            return d != 0 && av_gettime_relative() > d ? 1 : 0;
        };
        deadline->store (av_gettime_relative() + (std::int64_t) (timeoutSeconds * 1.0e6));
        int r = avformat_open_input (&ctx, utf8.c_str(), nullptr, nullptr); // setzt ctx bei Fehler auf nullptr
        if (r >= 0) r = avformat_find_stream_info (ctx, nullptr);
        deadline->store (0); // Lesen im laufenden Betrieb ohne Frist
        return r;
    }
};

struct CodecCtx
{
    AVCodecContext* ctx = nullptr;
    ~CodecCtx() { if (ctx) avcodec_free_context (&ctx); }
};

struct Packet
{
    AVPacket* p = av_packet_alloc();
    ~Packet() { av_packet_free (&p); }
};

struct Frame
{
    AVFrame* f = av_frame_alloc();
    ~Frame() { av_frame_free (&f); }
};

// Bild nach RGBA8 wandeln (Farbraum und Wertebereich beachten), optional auf outW × outH skalieren; false bei Fehler
inline bool toRgba (const AVFrame* f, SwsContext*& sws, std::vector<std::uint8_t>& rgba, int outW = 0, int outH = 0)
{
    if (outW <= 0 || outH <= 0) { outW = f->width; outH = f->height; }
    rgba.resize ((size_t) outW * (size_t) outH * 4);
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
    const bool scaled = outW != f->width || outH != f->height;
    sws = sws_getCachedContext (sws, f->width, f->height, src, outW, outH, AV_PIX_FMT_RGBA, scaled ? SWS_AREA : SWS_POINT, nullptr, nullptr, nullptr);
    if (sws == nullptr)
        return false;
    const int cs = f->colorspace == AVCOL_SPC_BT709 ? SWS_CS_ITU709 : SWS_CS_DEFAULT;
    sws_setColorspaceDetails (sws, sws_getCoefficients (cs), fullRange ? 1 : 0, sws_getCoefficients (SWS_CS_DEFAULT), 1, 0, 1 << 16, 1 << 16);
    uint8_t* dst[4] = { rgba.data(), nullptr, nullptr, nullptr };
    int dstStride[4] = { outW * 4, 0, 0, 0 };
    sws_scale (sws, f->data, f->linesize, 0, f->height, dst, dstStride);
    return true;
}

// Drehung aus der Darstellungsmatrix (z. B. EXIF-Ausrichtung von Handyfotos) auf ein RGBA-Bild anwenden.
// Nur volle Vierteldrehungen; w/h werden bei 90°/270° vertauscht.
inline void applyOrientation (const AVFrame* f, int& w, int& h, std::vector<std::uint8_t>& rgba)
{
    const AVFrameSideData* sd = av_frame_get_side_data (f, AV_FRAME_DATA_DISPLAYMATRIX);
    if (sd == nullptr || sd->size < 9 * sizeof (int32_t)) return;
    double cw = -av_display_rotation_get (reinterpret_cast<const int32_t*> (sd->data)); // im Uhrzeigersinn
    if (cw != cw) return; // NaN
    cw = std::fmod (std::fmod (cw, 360.0) + 360.0, 360.0);
    const int quarter = (int) std::lround (cw / 90.0) % 4;
    if (quarter == 0 || w <= 0 || h <= 0 || rgba.size() != (size_t) w * (size_t) h * 4) return;
    std::vector<std::uint8_t> out (rgba.size());
    const auto* src = reinterpret_cast<const std::uint32_t*> (rgba.data());
    auto* dst = reinterpret_cast<std::uint32_t*> (out.data());
    const int nw = quarter == 2 ? w : h, nh = quarter == 2 ? h : w;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            int dx, dy;
            if (quarter == 1)      { dx = h - 1 - y; dy = x; }         // 90° im Uhrzeigersinn
            else if (quarter == 2) { dx = w - 1 - x; dy = h - 1 - y; } // 180°
            else                   { dx = y; dy = w - 1 - x; }         // 270°
            dst[(size_t) dy * (size_t) nw + (size_t) dx] = src[(size_t) y * (size_t) w + (size_t) x];
        }
    rgba.swap (out);
    w = nw;
    h = nh;
}

// Container/Codecs, die als Standbild gelten
inline bool isStillCodec (AVCodecID id, const AVFormatContext* fmt)
{
    const std::string name = fmt && fmt->iformat ? fmt->iformat->name : "";
    if (name.find ("image2") != std::string::npos || name.find ("_pipe") != std::string::npos)
        return true;
    switch (id)
    {
        case AV_CODEC_ID_PNG: case AV_CODEC_ID_BMP: case AV_CODEC_ID_TIFF: case AV_CODEC_ID_WEBP:
        case AV_CODEC_ID_TARGA:
            return true;
        default:
            return false;
    }
}
} // namespace avc::media::ff
