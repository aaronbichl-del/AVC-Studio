// AVC Studio – Tests für HAP (eigener Rahmenleser, Snappy, DXT) gegen FFmpegs HAP-Decoder
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "video/FfmpegUtil.h"
#include "video/Hap.h"

namespace haptest
{
// Alle Pakete der Datei durch den eigenen Leser und FFmpeg schicken; mittlere Abweichung je Kanal
inline double compare (const std::string& path, avc::media::hap::Texture& seen, int& frames)
{
    using namespace avc::media;
    ff::FormatCtx fmt;
    REQUIRE (avformat_open_input (&fmt.ctx, path.c_str(), nullptr, nullptr) == 0);
    avformat_find_stream_info (fmt.ctx, nullptr);
    const int si = av_find_best_stream (fmt.ctx, AVMEDIA_TYPE_VIDEO, -1, -1, nullptr, 0);
    REQUIRE (si >= 0);
    auto* par = fmt.ctx->streams[si]->codecpar;
    REQUIRE (par->codec_id == AV_CODEC_ID_HAP);
    const AVCodec* dec = avcodec_find_decoder (AV_CODEC_ID_HAP);
    REQUIRE (dec != nullptr);
    ff::CodecCtx cc;
    cc.ctx = avcodec_alloc_context3 (dec);
    avcodec_parameters_to_context (cc.ctx, par);
    REQUIRE (avcodec_open2 (cc.ctx, dec, nullptr) == 0);
    ff::Packet pkt;
    ff::Frame frm;
    SwsContext* sws = nullptr;
    double diff = 0.0;
    size_t count = 0;
    frames = 0;
    while (av_read_frame (fmt.ctx, pkt.p) >= 0)
    {
        if (pkt.p->stream_index != si) { av_packet_unref (pkt.p); continue; }
        std::vector<std::uint8_t> blocks, ours, theirs;
        std::string err;
        hap::Texture t;
        REQUIRE_MESSAGE (hap::decodeFrame (pkt.p->data, (size_t) pkt.p->size, t, blocks, err), err);
        REQUIRE (blocks.size() == hap::textureBytes (t, par->width, par->height));
        seen = t;
        ours.resize ((size_t) par->width * (size_t) par->height * 4);
        hap::toRgba (t, blocks.data(), par->width, par->height, ours.data());
        REQUIRE (avcodec_send_packet (cc.ctx, pkt.p) == 0);
        REQUIRE (avcodec_receive_frame (cc.ctx, frm.f) == 0);
        REQUIRE (ff::toRgba (frm.f, sws, theirs));
        for (size_t i = 0; i < ours.size(); ++i)
        {
            if (i % 4 == 3 && t != hap::Texture::Dxt5) continue; // Alpha nur bei HAP Alpha vergleichen
            diff += std::abs ((int) ours[i] - (int) theirs[i]);
            ++count;
        }
        av_frame_unref (frm.f);
        av_packet_unref (pkt.p);
        ++frames;
    }
    sws_freeContext (sws);
    return diff / (double) std::max<size_t> (1, count);
}
} // namespace haptest

TEST_CASE ("HAP: eigener Leser liefert dieselben Bilder wie FFmpeg (HAP, Alpha, Q, Stücke, unkomprimiert)")
{
    using avc::media::hap::Texture;
    const std::string dir = AVC_TEST_DATA "/hap/";
    const std::pair<const char*, Texture> files[] = {
        { "hap.mov", Texture::Dxt1 }, { "hap_alpha.mov", Texture::Dxt5 }, { "hap_q.mov", Texture::YCoCgDxt5 },
        { "hap_chunks.mov", Texture::Dxt1 }, { "hap_raw.mov", Texture::Dxt1 } };
    for (auto& [name, expect] : files)
    {
        Texture seen = Texture::None;
        int frames = 0;
        const double d = haptest::compare (dir + name, seen, frames);
        INFO (name << ": mittlere Abweichung " << d);
        CHECK (frames == 3);
        CHECK (seen == expect);
        CHECK (d < 1.5);
    }
}

TEST_CASE ("HAP: Snappy entpackt Literale und überlappende Kopien")
{
    // „abcabcabcabcX“: Länge 13, Literal „abc“, Kopie (Abstand 3, Länge 9), Literal „X“
    const std::uint8_t data[] = { 13, (2 << 2) | 0, 'a', 'b', 'c', (std::uint8_t) (((9 - 4) << 2) | 1), 3, (0 << 2) | 0, 'X' };
    std::vector<std::uint8_t> out;
    REQUIRE (avc::media::hap::snappyDecompress (data, sizeof data, out));
    CHECK (std::string (out.begin(), out.end()) == "abcabcabcabcX");
    const std::uint8_t bad[] = { 5, (std::uint8_t) ((0 << 2) | 1), 9 }; // Kopie vor dem Anfang
    CHECK_FALSE (avc::media::hap::snappyDecompress (bad, sizeof bad, out));
}

TEST_CASE ("HAP: Video-Decoder reicht DXT-Blöcke an die Bühne durch (AVC_HAP_CPU als Rückfall)")
{
    using avc::media::hap::Texture;
    for (auto [name, expect] : { std::pair<const char*, Texture> { "hap.mov", Texture::Dxt1 }, { "hap_q.mov", Texture::YCoCgDxt5 }, { "hap_alpha.mov", Texture::Dxt5 } })
    {
        auto d = std::make_unique<avc::media::VideoDecoder>();
        std::string err;
        REQUIRE_MESSAGE (d->open (std::string (AVC_TEST_DATA "/hap/") + name, err), err);
        avc::MediaTiming t;
        t.fileDuration = d->fileDuration();
        d->start (t, 0.0);
        REQUIRE (d->waitFor (0.0, 5000));
        auto f = d->frameFor (0.15);
        REQUIRE (f != nullptr);
        INFO (name);
        CHECK (f->compressed == (int) expect);
        CHECK (f->rgba.size() == avc::media::hap::textureBytes (expect, 320, 240));
    }
}
