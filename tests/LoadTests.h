// AVC Studio – Lasttests: viele Audio-Cues gleichzeitig, mehrere 1080p-Videos in Echtzeit
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <chrono>

// Die Schwellen sind bewusst großzügig (CI-Rechner sind langsam und geteilt); die gemessenen Werte
// stehen in der Ausgabe und gehören in tasks/todo.md.

TEST_CASE ("Last: 50 Stereo-Audio-Cues mit Rate, Fades und 16 Ausgängen in Echtzeit")
{
    using namespace audiotest;
    auto r = std::make_unique<Renderer> (16, 256);
    std::vector<AudioDataPtr> tones;
    for (int i = 0; i < 5; ++i) tones.push_back (makeTone (12.0, 2, i % 2 == 0 ? kSr : 44100.0, 0.02f, 200.0 + 50.0 * i));
    for (int i = 0; i < 50; ++i)
    {
        auto s = setupFor (tones[(size_t) i % tones.size()]);
        s.timing.rate = i % 3 == 0 ? 1.0 : 0.9 + 0.01 * i; // Samplerate-Wandlung und Rate gemischt
        s.crosspoints = { { 0, i % 16, 0.0 }, { 1, (i + 1) % 16, -3.0 } };
        REQUIRE (r->engine.start ((avc::InstanceId) (i + 1), s, 0.0, 0.0));
    }
    const double seconds = 4.0;
    const auto t0 = std::chrono::steady_clock::now();
    r->renderUntil (seconds);
    const double took = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
    const double load = took / seconds;
    MESSAGE ("50 Audio-Cues: " << took * 1000.0 << " ms für " << seconds << " s Audio = " << load * 100.0 << " % Echtzeit");
    CHECK (r->engine.droppedStarts() == 0);
    CHECK (load < 0.5);
    // alle Stimmen sind zu hören (jeder Ausgang bekommt Signal)
    for (int ch = 0; ch < 16; ++ch) CHECK (r->firstNonZero (ch) >= 0);
}

TEST_CASE ("Last: vier 1080p-Videos gleichzeitig mit 30 Bildern je Sekunde")
{
    const auto dir = std::filesystem::temp_directory_path() / "avc-video-tests";
    std::filesystem::create_directories (dir);
    const auto clip = avc_video_test::utf8 (dir / "last-1080p.mov");
    REQUIRE (avc_video_test::makeClip (clip, 30, 30, 1920, 1080, false));

    std::vector<std::unique_ptr<avc::media::VideoDecoder>> decoders;
    avc::MediaTiming t;
    t.playCount = -1; // Endlosschleife
    for (int i = 0; i < 4; ++i)
    {
        auto d = std::make_unique<avc::media::VideoDecoder>();
        std::string err;
        REQUIRE_MESSAGE (d->open (clip, err), err);
        t.fileDuration = d->fileDuration();
        d->start (t, 0.0);
        REQUIRE (d->waitFor (0.0, 5000));
        decoders.push_back (std::move (d));
    }
    // Wie die Bühne: 60 Abfragen je Sekunde in Echtzeit, 4 s lang
    const double seconds = 4.0, frameDur = 1.0 / 30.0;
    int late = 0, checks = 0;
    const auto t0 = std::chrono::steady_clock::now();
    for (;;)
    {
        const double e = std::chrono::duration<double> (std::chrono::steady_clock::now() - t0).count();
        if (e > seconds) break;
        for (auto& d : decoders)
        {
            auto f = d->frameFor (e);
            ++checks;
            // mehr als zwei Bilder hinter der Spielzeit = sichtbares Ruckeln
            if (f == nullptr || f->stamp < e - 2.0 * frameDur) ++late;
        }
        std::this_thread::sleep_for (std::chrono::milliseconds (16));
    }
    const double share = (double) late / std::max (1, checks);
    MESSAGE ("4 × 1080p30: " << late << " von " << checks << " Abfragen zu spät (" << share * 100.0 << " %)");
    CHECK (share < 0.05);
}
