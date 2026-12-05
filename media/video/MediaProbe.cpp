// SPDX-License-Identifier: AGPL-3.0-or-later
#include "MediaProbe.h"

#include "FfmpegUtil.h"

namespace avc::media
{
MediaInfo probeMedia (const std::string& path)
{
    MediaInfo info;
    ff::quietLogs();
    if (path.empty())
    {
        info.error = "Keine Datei gewählt";
        return info;
    }
    if (! ff::fileExists (path))
    {
        info.error = "Datei fehlt";
        return info;
    }

    ff::FormatCtx fmt;
    if (int r = fmt.open (path); r < 0)
    {
        info.error = "Datei kann nicht gelesen werden: " + ff::errorText (r);
        return info;
    }

    const int v = av_find_best_stream (fmt.ctx, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    if (v >= 0)
    {
        AVStream* st = fmt.ctx->streams[v];
        const AVCodecParameters* par = st->codecpar;
        // eingebettete Cover-Bilder in Audiodateien zählen nicht als Video
        if ((st->disposition & AV_DISPOSITION_ATTACHED_PIC) == 0)
        {
            info.hasVideo = true;
            info.width = par->width;
            info.height = par->height;
            const AVCodecDescriptor* d = avcodec_descriptor_get (par->codec_id);
            info.videoCodec = d ? d->name : "unbekannt";
            const AVRational fr = st->avg_frame_rate.num > 0 ? st->avg_frame_rate : st->r_frame_rate;
            info.fps = fr.den > 0 ? av_q2d (fr) : 0.0;
            info.isStill = ff::isStillCodec (par->codec_id, fmt.ctx);
            if (avcodec_find_decoder (par->codec_id) == nullptr)
            {
                info.error = "Codec wird nicht unterstützt: " + info.videoCodec;
                return info;
            }
            if (info.width > kMaxVideoDimension || info.height > kMaxVideoDimension)
            {
                info.error = "Bild größer als 16000 px";
                return info;
            }
            if (info.width <= 0 || info.height <= 0)
            {
                info.error = "Bildgröße unbekannt";
                return info;
            }
        }
    }

    for (unsigned i = 0; i < fmt.ctx->nb_streams; ++i)
        if (fmt.ctx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO)
            ++info.audioStreams;
    const int a = av_find_best_stream (fmt.ctx, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    if (a >= 0)
    {
        const AVCodecParameters* par = fmt.ctx->streams[a]->codecpar;
        if (avcodec_find_decoder (par->codec_id) != nullptr)
        {
            info.hasAudio = true;
            info.audioChannels = par->ch_layout.nb_channels;
            info.audioSampleRate = par->sample_rate;
        }
    }

    if (! info.hasVideo && ! info.hasAudio)
    {
        info.error = "Keine abspielbare Bild- oder Tonspur";
        return info;
    }

    if (! info.isStill)
    {
        if (fmt.ctx->duration != AV_NOPTS_VALUE && fmt.ctx->duration > 0)
            info.duration = (double) fmt.ctx->duration / AV_TIME_BASE;
        else if (v >= 0 && fmt.ctx->streams[v]->duration != AV_NOPTS_VALUE)
            info.duration = fmt.ctx->streams[v]->duration * av_q2d (fmt.ctx->streams[v]->time_base);
    }
    info.ok = true;
    return info;
}
} // namespace avc::media
