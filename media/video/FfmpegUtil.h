// AVC Studio – kleine Hilfen für FFmpeg (nur in .cpp-Dateien einbinden)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>
}

#include <cstdint>
#include <filesystem>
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
    ~FormatCtx() { if (ctx) avformat_close_input (&ctx); }
    // FFmpeg erwartet UTF-8-Pfade (unter Windows wandelt das file-Protokoll selbst in UTF-16 um)
    int open (const std::string& utf8)
    {
        int r = avformat_open_input (&ctx, utf8.c_str(), nullptr, nullptr);
        if (r < 0) return r;
        return avformat_find_stream_info (ctx, nullptr);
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

// Bild nach RGBA8 wandeln (Farbraum und Wertebereich beachten); false bei Fehler
inline bool toRgba (const AVFrame* f, SwsContext*& sws, std::vector<std::uint8_t>& rgba)
{
    rgba.resize ((size_t) f->width * (size_t) f->height * 4);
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
    sws = sws_getCachedContext (sws, f->width, f->height, src, f->width, f->height, AV_PIX_FMT_RGBA, SWS_POINT, nullptr, nullptr, nullptr);
    if (sws == nullptr)
        return false;
    const int cs = f->colorspace == AVCOL_SPC_BT709 ? SWS_CS_ITU709 : SWS_CS_DEFAULT;
    sws_setColorspaceDetails (sws, sws_getCoefficients (cs), fullRange ? 1 : 0, sws_getCoefficients (SWS_CS_DEFAULT), 1, 0, 1 << 16, 1 << 16);
    uint8_t* dst[4] = { rgba.data(), nullptr, nullptr, nullptr };
    int dstStride[4] = { f->width * 4, 0, 0, 0 };
    sws_scale (sws, f->data, f->linesize, 0, f->height, dst, dstStride);
    return true;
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
