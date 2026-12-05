// SPDX-License-Identifier: AGPL-3.0-or-later
#include "FfmpegAudio.h"

#include "FfmpegUtil.h"

#include <vector>

namespace avc::media
{
AudioDataPtr decodeAudioWithFfmpeg (const std::string& path, std::string& error, int audioStreamIndex)
{
    ff::quietLogs();
    if (! ff::fileExists (path))
    {
        error = "Datei fehlt";
        return nullptr;
    }
    ff::FormatCtx fmt;
    if (int r = fmt.open (path); r < 0)
    {
        error = "Datei kann nicht gelesen werden: " + ff::errorText (r);
        return nullptr;
    }

    int streamIdx = -1;
    if (audioStreamIndex < 0)
        streamIdx = av_find_best_stream (fmt.ctx, AVMEDIA_TYPE_AUDIO, -1, -1, nullptr, 0);
    else
    {
        int n = 0;
        for (unsigned i = 0; i < fmt.ctx->nb_streams; ++i)
            if (fmt.ctx->streams[i]->codecpar->codec_type == AVMEDIA_TYPE_AUDIO && n++ == audioStreamIndex)
                streamIdx = (int) i;
    }
    if (streamIdx < 0)
    {
        error = "Keine Tonspur in der Datei";
        return nullptr;
    }

    AVStream* st = fmt.ctx->streams[streamIdx];
    const AVCodec* codec = avcodec_find_decoder (st->codecpar->codec_id);
    if (codec == nullptr)
    {
        const AVCodecDescriptor* d = avcodec_descriptor_get (st->codecpar->codec_id);
        error = std::string ("Codec wird nicht unterstützt: ") + (d ? d->name : "unbekannt");
        return nullptr;
    }
    ff::CodecCtx cc;
    cc.ctx = avcodec_alloc_context3 (codec);
    avcodec_parameters_to_context (cc.ctx, st->codecpar);
    if (int r = avcodec_open2 (cc.ctx, codec, nullptr); r < 0)
    {
        error = "Dekoder kann nicht geöffnet werden: " + ff::errorText (r);
        return nullptr;
    }

    const int channels = cc.ctx->ch_layout.nb_channels;
    const int rate = cc.ctx->sample_rate;
    if (channels <= 0 || rate <= 0)
    {
        error = "Tonspur hat kein gültiges Format";
        return nullptr;
    }

    SwrContext* swr = nullptr;
    AVChannelLayout layout = cc.ctx->ch_layout;
    if (swr_alloc_set_opts2 (&swr, &layout, AV_SAMPLE_FMT_FLTP, rate, &layout, cc.ctx->sample_fmt, rate, 0, nullptr) < 0
        || swr_init (swr) < 0)
    {
        swr_free (&swr);
        error = "Audio-Umwandlung fehlgeschlagen";
        return nullptr;
    }

    // Abschnitte sammeln, am Ende in einen Puffer kopieren
    std::vector<std::vector<float>> chans ((size_t) channels);
    ff::Packet pkt;
    ff::Frame frm;
    std::vector<float*> outPtr ((size_t) channels);
    std::vector<std::vector<float>> tmp ((size_t) channels);

    auto drain = [&]() -> bool
    {
        while (true)
        {
            int r = avcodec_receive_frame (cc.ctx, frm.f);
            if (r == AVERROR (EAGAIN) || r == AVERROR_EOF) return true;
            if (r < 0) return false;
            const int maxOut = swr_get_out_samples (swr, frm.f->nb_samples);
            for (int c = 0; c < channels; ++c)
            {
                tmp[(size_t) c].resize ((size_t) std::max (maxOut, 1));
                outPtr[(size_t) c] = tmp[(size_t) c].data();
            }
            const int got = swr_convert (swr, reinterpret_cast<uint8_t**> (outPtr.data()), maxOut,
                                         (const uint8_t**) frm.f->extended_data, frm.f->nb_samples);
            if (got < 0) return false;
            for (int c = 0; c < channels; ++c)
                chans[(size_t) c].insert (chans[(size_t) c].end(), tmp[(size_t) c].begin(), tmp[(size_t) c].begin() + got);
            av_frame_unref (frm.f);
        }
    };

    bool ok = true;
    while (ok && av_read_frame (fmt.ctx, pkt.p) >= 0)
    {
        if (pkt.p->stream_index == streamIdx)
        {
            if (avcodec_send_packet (cc.ctx, pkt.p) >= 0)
                ok = drain();
        }
        av_packet_unref (pkt.p);
    }
    avcodec_send_packet (cc.ctx, nullptr);
    if (ok) ok = drain();
    // Rest aus dem Resampler
    {
        const int maxOut = swr_get_out_samples (swr, 0);
        if (maxOut > 0)
        {
            for (int c = 0; c < channels; ++c)
            {
                tmp[(size_t) c].resize ((size_t) maxOut);
                outPtr[(size_t) c] = tmp[(size_t) c].data();
            }
            const int got = swr_convert (swr, reinterpret_cast<uint8_t**> (outPtr.data()), maxOut, nullptr, 0);
            for (int c = 0; got > 0 && c < channels; ++c)
                chans[(size_t) c].insert (chans[(size_t) c].end(), tmp[(size_t) c].begin(), tmp[(size_t) c].begin() + got);
        }
    }
    swr_free (&swr);

    if (! ok)
    {
        error = "Fehler beim Dekodieren der Tonspur";
        return nullptr;
    }

    auto data = std::make_shared<AudioData>();
    const int frames = (int) chans[0].size();
    data->samples.setSize (channels, frames);
    for (int c = 0; c < channels; ++c)
        if (frames > 0)
            data->samples.copyFrom (c, 0, chans[(size_t) c].data(), frames);
    data->sampleRate = rate;
    data->path = path;
    return data;
}
} // namespace avc::media
