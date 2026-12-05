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

#include <filesystem>
#include <string>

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
