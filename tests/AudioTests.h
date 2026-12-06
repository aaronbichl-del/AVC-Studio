// AVC Studio – Tests der Audio-Engine (offline, ohne Audiogerät)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "audio/AudioEngine.h"
#include "audio/ExternalOutput.h"

#include <avc/Engine.h>
#include <avc/Timecode.h>

#include <cmath>

namespace audiotest
{
using namespace avc;
using namespace avc::media;

constexpr double kSr = 48000.0;

inline AudioDataPtr makeTone (double seconds, int channels, double fileRate = kSr, float amp = 0.5f, double freq = 440.0)
{
    auto d = std::make_shared<AudioData>();
    d->sampleRate = fileRate;
    const int n = (int) std::lround (seconds * fileRate);
    d->samples.setSize (channels, n);
    for (int c = 0; c < channels; ++c)
        for (int i = 0; i < n; ++i)
            d->samples.setSample (c, i, amp * (float) std::sin (2.0 * juce::MathConstants<double>::pi * freq * i / fileRate) * (c == 0 ? 1.0f : 0.5f));
    return d;
}

inline AudioDataPtr makeDc (double seconds, int channels, float value = 1.0f, double fileRate = kSr)
{
    auto d = std::make_shared<AudioData>();
    d->sampleRate = fileRate;
    const int n = (int) std::lround (seconds * fileRate);
    d->samples.setSize (channels, n);
    for (int c = 0; c < channels; ++c)
        juce::FloatVectorOperations::fill (d->samples.getWritePointer (c), value, n);
    return d;
}

// Rendert die Engine offline in einen Puffer (numOut Kanäle), Blockgröße block
struct Renderer
{
    AudioEngine engine;
    int numOut;
    int block;
    double time = 0.0;
    juce::AudioBuffer<float> out;

    Renderer (int outputs = 8, int blockSize = 256) : numOut (outputs), block (blockSize)
    {
        engine.prepare (kSr, 1024);
        AudioPatch p;
        p.id = "p1";
        p.cueOutputs = outputs;
        engine.setPatches ({ p });
    }

    // rendert bis Sekunde t; hängt an out an
    void renderUntil (double t)
    {
        const int total = (int) std::lround (t * kSr);
        int have = out.getNumSamples();
        if (total <= have) return;
        out.setSize (numOut, total, true, true, false);
        std::vector<float*> ptrs ((size_t) numOut);
        while (have < total)
        {
            const int n = std::min (block, total - have);
            for (int c = 0; c < numOut; ++c) ptrs[(size_t) c] = out.getWritePointer (c, have);
            engine.process (ptrs.data(), numOut, n, have / kSr);
            have += n;
        }
        time = have / kSr;
    }

    int firstNonZero (int ch, int from = 0) const
    {
        for (int i = from; i < out.getNumSamples(); ++i)
            if (out.getSample (ch, i) != 0.0f) return i;
        return -1;
    }
    int lastNonZero (int ch) const
    {
        for (int i = out.getNumSamples() - 1; i >= 0; --i)
            if (out.getSample (ch, i) != 0.0f) return i;
        return -1;
    }
    float maxJump (int ch, int from, int to) const
    {
        float m = 0.0f;
        for (int i = std::max (1, from); i < std::min (to, out.getNumSamples()); ++i)
            m = std::max (m, std::abs (out.getSample (ch, i) - out.getSample (ch, i - 1)));
        return m;
    }
};

inline VoiceSetup setupFor (AudioDataPtr d)
{
    VoiceSetup s;
    s.data = d;
    s.patch = "p1";
    s.timing.fileDuration = d->duration();
    return s;
}
} // namespace audiotest

TEST_CASE ("Audio: sampelgenauer Start mitten im Block")
{
    using namespace audiotest;
    Renderer r;
    REQUIRE (r.engine.start (1, setupFor (makeDc (0.1, 1)), 0.0123, 0.0));
    r.renderUntil (0.2);
    CHECK (r.firstNonZero (0) == (int) std::ceil (0.0123 * kSr - 1e-6));
    CHECK (r.out.getSample (0, r.firstNonZero (0)) == doctest::Approx (1.0f));
    CHECK (r.out.getSample (1, r.firstNonZero (0)) == doctest::Approx (1.0f)); // Mono → Ausgänge 1+2
    CHECK (r.firstNonZero (2) == -1);
    auto end = r.engine.finishedAt (1);
    REQUIRE (end.has_value());
    CHECK (*end == doctest::Approx (0.1123).epsilon (1e-4));
    CHECK (r.lastNonZero (0) - r.firstNonZero (0) + 1 == 4800);
}

TEST_CASE ("Audio: Pegel, Ausgangspegel, Matrix und Patch-Routing")
{
    using namespace audiotest;
    Renderer r (8);
    AudioPatch p;
    p.id = "p1";
    p.cueOutputs = 4;
    p.routes = { { 0, 5, 0.0 }, { 1, 6, -6.0 } };
    r.engine.setPatches ({ p });
    auto s = setupFor (makeDc (0.05, 2));
    s.mainDb = -6.0;
    s.crosspoints = { { 0, 0, 0.0 }, { 1, 1, kSilentDb }, { 1, 0, -12.0 } };
    s.outputDb = { -3.0 };
    REQUIRE (r.engine.start (1, s, 0.0, 0.0));
    r.renderUntil (0.02);
    const float expect = (float) (dbToGain (-6.0) * dbToGain (-3.0) * (1.0 + dbToGain (-12.0)));
    CHECK (r.out.getSample (5, 100) == doctest::Approx (expect).epsilon (1e-4));
    CHECK (r.out.getSample (6, 100) == 0.0f);
    CHECK (r.out.getSample (0, 100) == 0.0f);
}

TEST_CASE ("Audio: Samplerate-Wandlung, Rate und Wiederholungen ergeben die richtige Länge")
{
    using namespace audiotest;
    {
        Renderer r;
        r.engine.start (1, setupFor (makeTone (0.5, 1, 44100.0)), 0.0, 0.0);
        r.renderUntil (1.0);
        CHECK (std::abs (*r.engine.finishedAt (1) - 0.5) < 0.0005);
    }
    {
        Renderer r;
        auto s = setupFor (makeDc (0.5, 1));
        s.timing.rate = 2.0;
        r.engine.start (1, s, 0.0, 0.0);
        r.renderUntil (1.0);
        CHECK (std::abs (*r.engine.finishedAt (1) - 0.25) < 0.0005);
    }
    {
        Renderer r;
        auto s = setupFor (makeDc (0.1, 1));
        s.timing.playCount = 3;
        s.timing.startTime = 0.02;
        r.engine.start (1, s, 0.0, 0.0);
        r.renderUntil (0.5);
        CHECK (*r.engine.finishedAt (1) == doctest::Approx (0.24).epsilon (1e-3));
        CHECK (r.firstNonZero (0) == 0);
        CHECK (r.lastNonZero (0) == (int) std::lround (0.24 * kSr) - 1);
    }
}

TEST_CASE ("Audio: Stopp und Pause ohne Knacken, Pause verschiebt das Ende")
{
    using namespace audiotest;
    Renderer r;
    r.engine.start (1, setupFor (makeTone (2.0, 1, kSr, 0.8f, 1000.0)), 0.0, 0.0);
    r.engine.pause (1, 0.3);
    r.renderUntil (0.6);
    r.engine.resume (1, 0.6);
    r.engine.stop (1, 1.0001);
    r.renderUntil (1.5);
    const int pauseAt = (int) (0.3 * kSr);
    const float toneStep = (float) (0.8 * 2.0 * juce::MathConstants<double>::pi * 1000.0 / kSr);
    CHECK (r.maxJump (0, pauseAt - 10, pauseAt + 200) <= toneStep * 1.05f);
    CHECK (r.out.getSample (0, (int) (0.45 * kSr)) == 0.0f);   // in der Pause still
    CHECK (r.out.getSample (0, (int) (0.7 * kSr)) != 0.0f);    // läuft wieder
    CHECK (r.maxJump (0, (int) (0.99 * kSr), (int) (1.02 * kSr)) <= toneStep * 1.05f);
    CHECK (r.firstNonZero (0, (int) (1.01 * kSr)) == -1);
    CHECK (*r.engine.finishedAt (1) == doctest::Approx (1.0001));
}

TEST_CASE ("Audio: Fade auf −∞ endet still, Crosspoint-Fade wirkt nur auf seinen Punkt")
{
    using namespace audiotest;
    Renderer r;
    auto s = setupFor (makeDc (3.0, 2));
    r.engine.start (1, s, 0.0, 0.0);
    ParamRamp f;
    f.param = { ParamId::Kind::MainLevel };
    f.to = kSilentDb;
    f.startTime = 0.5;
    f.duration = 1.0;
    f.curve = FadeCurve::Linear;
    r.engine.automate (1, f);
    ParamRamp x;
    x.param = { ParamId::Kind::Crosspoint, 1, 1 };
    x.to = -20.0;
    x.startTime = 0.0;
    x.duration = 0.0;
    r.engine.automate (1, x);
    r.renderUntil (2.0);
    CHECK (r.out.getSample (0, (int) (0.4 * kSr)) == doctest::Approx (1.0f));
    CHECK (r.out.getSample (1, (int) (0.4 * kSr)) == doctest::Approx (0.1f).epsilon (1e-3));
    CHECK (r.out.getSample (0, (int) (1.0 * kSr)) == doctest::Approx (dbToGain (kMinFadeDb / 2)).epsilon (0.05));
    CHECK (r.out.getSample (0, (int) (1.6 * kSr)) == 0.0f);
    // monoton fallend während des Fades
    float prev = 2.0f;
    bool mono = true;
    for (int i = (int) (0.5 * kSr); i < (int) (1.5 * kSr); i += 64)
    {
        const float v = r.out.getSample (0, i);
        mono &= v <= prev + 1e-6f;
        prev = v;
    }
    CHECK (mono);
}

TEST_CASE ("Audio: Devamp verlässt die Endlosschleife sauber")
{
    using namespace audiotest;
    Renderer r;
    auto s = setupFor (makeDc (1.0, 1));
    s.timing.sliceMarkers = { 0.2, 0.4 };
    s.timing.sliceCounts = { 1, -1, 1 };
    r.engine.start (1, s, 0.0, 0.0);
    r.renderUntil (1.0);
    CHECK_FALSE (r.engine.finishedAt (1).has_value());
    r.engine.devamp (1, DevampMode::NextSlice, 1.0);
    r.renderUntil (2.0);
    auto end = r.engine.finishedAt (1);
    REQUIRE (end.has_value());
    // bei 1,0 s beginnt gerade eine neue Runde 0,2–0,4 (endet 1,2 s), danach 0,6 s Rest
    CHECK (*end == doctest::Approx (1.8).epsilon (1e-3));
}

TEST_CASE ("Audio: Start mit Offset (Load to time) und viele gleichzeitige Stimmen")
{
    using namespace audiotest;
    Renderer r;
    auto s = setupFor (makeDc (1.0, 1));
    r.engine.start (1, s, 0.0, 0.75);
    r.renderUntil (0.5);
    CHECK (*r.engine.finishedAt (1) == doctest::Approx (0.25).epsilon (1e-3));

    Renderer many (2, 512);
    auto tone = makeTone (2.0, 2);
    for (int i = 0; i < kMaxVoices; ++i)
        CHECK (many.engine.start ((InstanceId) (100 + i), setupFor (tone), 0.0, 0.0));
    CHECK_FALSE (many.engine.start (999, setupFor (tone), 0.0, 0.0));
    CHECK (many.engine.droppedStarts() == 1);
    const auto t0 = juce::Time::getMillisecondCounterHiRes();
    many.renderUntil (1.0);
    const auto ms = juce::Time::getMillisecondCounterHiRes() - t0;
    MESSAGE ("128 Stimmen, 1 s Audio: " << ms << " ms");
    CHECK (ms < 1000.0); // muss schneller als Echtzeit sein (großzügige Grenze für CI)
    many.engine.stopAllNow();
    many.renderUntil (1.1);
    CHECK (many.engine.activeVoiceCount() == 0);
}

namespace audiotest
{
// Verbindet Cue-Engine und Audio-Engine wie im Programm
struct AudioOnlyHost : MediaHost
{
    AudioEngine& audio;
    std::map<std::string, AudioDataPtr> files;
    explicit AudioOnlyHost (AudioEngine& a) : audio (a) {}
    void start (InstanceId id, const Cue& c, double at, double offset) override
    {
        VoiceSetup s;
        s.data = files[c.audio.file];
        s.patch = "p1";
        s.timing = c.audio.timing;
        s.mainDb = c.audio.mainDb;
        audio.start (id, s, at, offset);
    }
    void stop (InstanceId id, double at) override { audio.stop (id, at); }
    void pause (InstanceId id, double at) override { audio.pause (id, at); }
    void resume (InstanceId id, double at) override { audio.resume (id, at); }
    void automate (InstanceId id, const ParamRamp& r) override { audio.automate (id, r); }
    void devamp (InstanceId id, DevampMode m, double at) override { audio.devamp (id, m, at); }
    std::optional<double> finishedAt (InstanceId id) override { return audio.finishedAt (id); }
};
} // namespace audiotest

TEST_CASE ("Audio + Cue-Engine: Auto-Follow schließt lückenlos an (Vorlauf)")
{
    using namespace audiotest;
    Renderer r (2, 512);
    AudioOnlyHost host (r.engine);
    host.files["a"] = makeDc (0.3, 1, 0.5f);
    host.files["b"] = makeDc (0.3, 1, 0.25f);
    Workspace ws;
    auto& list = *ws.lists.front();
    auto a = makeCue (CueType::Audio);
    a->number = "1";
    a->audio.file = "a";
    a->audio.timing.fileDuration = 0.3;
    a->continueMode = ContinueMode::AutoFollow;
    list.addChild (std::move (a));
    auto b = makeCue (CueType::Audio);
    b->number = "2";
    b->audio.file = "b";
    b->audio.timing.fileDuration = 0.3;
    list.addChild (std::move (b));
    Engine engine (ws, host);
    engine.setLookahead (0.05);
    engine.go (list.id, 0.0);
    // Engine-Takt 5 ms, Audioblöcke 512 Samples
    for (double t = 0.0; t < 1.0; t += 0.005)
    {
        engine.tick (t);
        r.renderUntil (t + 0.005);
    }
    const int join = (int) std::lround (0.3 * kSr);
    CHECK (r.out.getSample (0, join - 1) == doctest::Approx (0.5f));
    CHECK (r.out.getSample (0, join) == doctest::Approx (0.25f));
    CHECK (r.out.getSample (0, join + (int) std::lround (0.3 * kSr)) == 0.0f);
    CHECK (r.out.getSample (0, join + (int) std::lround (0.3 * kSr) - 1) == doctest::Approx (0.25f));
}

TEST_CASE ("Audio: Dateicache liest WAV, meldet fehlende Dateien")
{
    using namespace audiotest;
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("avc-audio-test");
    dir.createDirectory();
    auto f = dir.getChildFile (juce::String::fromUTF8 ("Glocke ä.wav"));
    {
        auto tone = makeTone (0.25, 2, 44100.0);
        juce::WavAudioFormat wav;
        auto os = f.createOutputStream();
        REQUIRE (os != nullptr);
        std::unique_ptr<juce::OutputStream> stream (os.release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (44100.0).withNumChannels (2).withBitsPerSample (24));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (tone->samples, 0, tone->samples.getNumSamples());
    }
    AudioFileCache cache;
    const std::string path = f.getFullPathName().toStdString();
    auto info = cache.probe (path);
    CHECK (info.ok);
    CHECK (info.channels == 2);
    CHECK (info.duration == doctest::Approx (0.25).epsilon (1e-3));
    CHECK (cache.get (path) == nullptr); // lädt im Hintergrund
    CHECK (cache.waitIdle (5000));
    auto data = cache.get (path);
    REQUIRE (data != nullptr);
    CHECK (data->sampleRate == 44100.0);
    CHECK (data->samples.getSample (0, 100) == doctest::Approx (0.5 * std::sin (2.0 * juce::MathConstants<double>::pi * 440.0 * 100 / 44100.0)).epsilon (1e-4));
    std::string err;
    CHECK (cache.loadNow (path + "x", err) == nullptr);
    CHECK (err == "Datei fehlt");
    dir.deleteRecursively();
}

TEST_CASE ("Audio: Rate mit Tonhöhenerhalt halbiert die Dauer, die Frequenz bleibt")
{
    using namespace audiotest;
    Renderer r (2, 512);
    auto s = setupFor (makeTone (2.0, 1, kSr, 0.5f, 440.0));
    s.timing.rate = 2.0;
    s.preservePitch = true;
    r.engine.start (1, s, 0.0, 0.0);
    r.renderUntil (1.5);
    auto end = r.engine.finishedAt (1);
    REQUIRE (end.has_value());
    CHECK (*end == doctest::Approx (1.0).epsilon (0.03));
    // Nulldurchgänge zwischen 0,3 s und 0,7 s zählen → Frequenz
    int crossings = 0;
    for (int i = (int) (0.3 * kSr); i < (int) (0.7 * kSr); ++i)
        if ((r.out.getSample (0, i - 1) < 0.0f) != (r.out.getSample (0, i) < 0.0f)) ++crossings;
    const double freq = crossings / 2.0 / 0.4;
    MESSAGE ("Frequenz nach Time-Stretch: " << freq << " Hz");
    CHECK (freq == doctest::Approx (440.0).epsilon (0.03));
}

TEST_CASE ("Audio: lange WAV-Dateien werden gestreamt und klingen gleich")
{
    using namespace audiotest;
    auto dir = juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("avc-stream-test");
    dir.createDirectory();
    auto f = dir.getChildFile ("lang.wav");
    auto tone = makeTone (3.0, 2, kSr, 0.5f, 220.0);
    {
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::OutputStream> stream (f.createOutputStream().release());
        auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions {}.withSampleRate (kSr).withNumChannels (2).withBitsPerSample (32)
                                                       .withSampleFormat (juce::AudioFormatWriterOptions::SampleFormat::floatingPoint));
        REQUIRE (writer != nullptr);
        writer->writeFromAudioSampleBuffer (tone->samples, 0, tone->samples.getNumSamples());
    }
    AudioFileCache cache;
    cache.setStreamingThreshold (1.0);
    std::string err;
    auto data = cache.loadNow (f.getFullPathName().toStdString(), err);
    REQUIRE (data != nullptr);
    CHECK (data->isStreamed());
    CHECK (data->numFrames() == tone->numFrames());
    CHECK (cache.memoryBytes() == 0);

    Renderer r (2, 256);
    auto s = setupFor (data);
    s.timing.sliceMarkers = { 1.0, 2.0 };
    s.timing.sliceCounts = { 1, 2, 1 }; // Sprung zurück aus der Datei
    r.engine.start (1, s, 0.0, 0.0);
    r.renderUntil (4.5);
    CHECK (*r.engine.finishedAt (1) == doctest::Approx (4.0).epsilon (1e-3));
    // Vergleich mit dem Original: 0,5 s und 2,5 s (zweiter Durchlauf von Slice 2 = Dateizeit 1,5 s)
    for (auto [outT, fileT] : { std::pair<double, double> { 0.5, 0.5 }, { 2.5, 1.5 }, { 3.5, 2.5 } })
        CHECK (r.out.getSample (0, (int) (outT * kSr)) == doctest::Approx (tone->samples.getSample (0, (int) (fileT * kSr))).epsilon (1e-4));
    dir.deleteRecursively();
}

TEST_CASE ("Audio: Timecode-Cue mit LTC erzeugt lesbaren Timecode auf dem gewählten Ausgang")
{
    using namespace audiotest;
    Renderer r (4, 256);
    LtcSetup l;
    l.patch = "p1";
    l.channel = 2;
    l.levelDb = -6.0;
    l.format = TimecodeFormat::Fps25;
    l.startSeconds = 3600.0;
    l.duration = 1.0;
    REQUIRE (r.engine.startLtc (7, l, 0.5));
    r.renderUntil (2.0);
    CHECK (*r.engine.finishedAt (7) == doctest::Approx (1.5).epsilon (1e-3));
    CHECK (r.out.getMagnitude (0, 0, r.out.getNumSamples()) == 0.0f);
    CHECK (r.out.getMagnitude (2, 0, r.out.getNumSamples()) == doctest::Approx (0.5).epsilon (0.02)); // −6 dB
    LtcDecoder dec (kSr);
    std::vector<std::int64_t> frames;
    for (int i = 0; i < r.out.getNumSamples(); ++i)
    {
        TimecodeLabel tl;
        bool drop = false;
        if (dec.push (r.out.getSample (2, i), tl, drop))
            frames.push_back (timecodeFrameFromLabel (tl, TimecodeFormat::Fps25));
    }
    REQUIRE (frames.size() >= 23);
    CHECK (frames.front() == 3600 * 25);
    for (size_t k = 1; k < frames.size(); ++k) CHECK (frames[k] == frames[k - 1] + 1);
}

TEST_CASE ("Audio: Objekt-Audio verteilt nach Position und folgt Fades")
{
    using namespace audiotest;
    Renderer r (2, 256);
    auto s = setupFor (makeDc (3.0, 1));
    s.objects = { { "Mono", -1.0, 1.0, { 0 } } };
    REQUIRE (r.engine.start (1, s, 0.0, 0.0));
    ParamRamp ramp;
    ramp.param = { ParamId::Kind::ObjectX, 0 };
    ramp.to = 1.0;
    ramp.startTime = 1.0;
    ramp.duration = 1.0;
    ramp.curve = FadeCurve::Linear;
    r.engine.automate (1, ramp);
    r.renderUntil (2.9);
    auto at = [&] (int ch, double t) { return r.out.getSample (ch, (int) (t * kSr)); };
    CHECK (at (0, 0.5) > 0.98f);  // links
    CHECK (at (1, 0.5) < 0.16f);
    CHECK (at (0, 1.5) == doctest::Approx (at (1, 1.5)).epsilon (0.02)); // Mitte
    CHECK (at (0, 1.5) * at (0, 1.5) + at (1, 1.5) * at (1, 1.5) == doctest::Approx (1.0f).epsilon (0.01));
    CHECK (at (1, 2.5) > 0.98f);  // rechts
    CHECK (at (0, 2.5) < 0.16f);
}

TEST_CASE ("Audio: Rate-Fade beschleunigt die Wiedergabe, mit und ohne Tonhöhenerhalt")
{
    using namespace audiotest;
    for (bool keepPitch : { false, true })
    {
        CAPTURE (keepPitch);
        Renderer r (2, 256);
        auto s = setupFor (makeDc (4.0, 1));
        s.preservePitch = keepPitch;
        REQUIRE (r.engine.start (1, s, 0.0, 0.0));
        ParamRamp ramp;
        ramp.param = { ParamId::Kind::Rate };
        ramp.to = 2.0;
        ramp.startTime = 1.0;
        ramp.duration = 0.0; // ab 1 s doppelt so schnell
        r.engine.automate (1, ramp);
        r.renderUntil (4.0);
        // 1 s normal + 3 s Datei bei Rate 2 = 2,5 s
        REQUIRE (r.engine.finishedAt (1).has_value());
        CHECK (*r.engine.finishedAt (1) == doctest::Approx (2.5).epsilon (0.03));
    }
}

namespace audiotest
{
    // Test-Effekt: Pegel ändern und Aufrufe zählen
    struct GainFx : EffectProcessor
    {
        float gain = 0.5f;
        int prepared = 0, channels = 0;
        void prepare (double, int, int ch) override { ++prepared; channels = ch; }
        void process (float* const* ch, int n, int samples) override
        {
            for (int c = 0; c < n; ++c) juce::FloatVectorOperations::multiply (ch[c], gain, samples);
        }
    };
}

TEST_CASE ("Audio: Cue-Effekte und Effekte auf allen Ausgängen")
{
    using namespace audiotest;
    Renderer r (2, 256);
    auto fx = std::make_shared<GainFx>();
    auto s = setupFor (makeDc (1.0, 1));
    s.effects = fx;
    REQUIRE (r.engine.start (1, s, 0.0, 0.0));
    s.effects.reset(); // nur noch Test und Stimme halten die Kette
    r.renderUntil (0.5);
    CHECK (fx->prepared == 1);
    CHECK (fx->channels == 2); // Cue-Ausgänge des Patches
    CHECK (r.out.getSample (0, (int) (0.3 * kSr)) == doctest::Approx (0.5f).epsilon (1e-4));
    CHECK (r.out.getSample (1, (int) (0.3 * kSr)) == doctest::Approx (0.5f).epsilon (1e-4));

    auto master = std::make_shared<GainFx>();
    master->gain = 0.5f;
    r.engine.setMasterEffects (master, 2);
    r.renderUntil (0.8);
    CHECK (r.out.getSample (0, (int) (0.7 * kSr)) == doctest::Approx (0.25f).epsilon (1e-4));
    r.engine.setMasterEffects (nullptr, 2);
    r.renderUntil (1.5);
    CHECK (r.engine.finishedAt (1).has_value());
    r.engine.isPlaying (1);      // räumt Rückmeldungen ab
    CHECK (fx.use_count() == 1); // Kette wieder frei (auf dem Engine-Thread freigegeben)
}

namespace audiotest
{
    // Test-Effekt mit einem Parameter (0 … 1) = Verstärkung
    struct ParamFx : EffectProcessor
    {
        float gain = 1.0f;
        void prepare (double, int, int) override {}
        void process (float* const* ch, int n, int samples) override
        {
            for (int c = 0; c < n; ++c) juce::FloatVectorOperations::multiply (ch[c], gain, samples);
        }
        void setParameter (int slot, int index, float v) override { if (slot == 0 && index == 3) gain = v; }
        float getParameter (int slot, int index) const override { return slot == 0 && index == 3 ? gain : 0.0f; }
    };
}

TEST_CASE ("Audio: Fade eines Plugin-Parameters folgt der Rampe")
{
    using namespace audiotest;
    Renderer r (2, 256);
    auto fx = std::make_shared<ParamFx>();
    auto s = setupFor (makeDc (3.0, 1));
    s.effects = fx;
    REQUIRE (r.engine.start (1, s, 0.0, 0.0));
    s.effects.reset();
    r.renderUntil (0.2);
    CHECK (r.out.getSample (0, (int) (0.1 * kSr)) == doctest::Approx (1.0f).epsilon (1e-4));
    ParamRamp p;
    p.param = { ParamId::Kind::EffectParam, 0, 3 };
    p.to = 0.0;
    p.startTime = 0.5;
    p.duration = 1.0;
    p.curve = FadeCurve::Linear;
    r.engine.automate (1, p);
    r.renderUntil (2.0);
    CHECK (r.out.getSample (0, (int) (0.4 * kSr)) == doctest::Approx (1.0f).epsilon (1e-3));
    CHECK (r.out.getSample (0, (int) (1.0 * kSr)) == doctest::Approx (0.5f).epsilon (0.02));
    CHECK (r.out.getSample (0, (int) (1.8 * kSr)) == doctest::Approx (0.0f).epsilon (1e-3));
}

TEST_CASE ("Audio: Patch-Effekte bearbeiten die Summe aller Cues des Patches")
{
    using namespace audiotest;
    Renderer r (2, 256);
    auto fx = std::make_shared<GainFx>();
    fx->gain = 0.25f;
    r.engine.setPatchEffects ("p1", fx);
    CHECK (fx->channels == 2);
    auto s = setupFor (makeDc (1.0, 1));
    REQUIRE (r.engine.start (1, s, 0.0, 0.0));
    REQUIRE (r.engine.start (2, s, 0.0, 0.0));
    r.renderUntil (0.5);
    // zwei Cues à 1,0 → Summe 2,0 → Patch-Effekt × 0,25
    CHECK (r.out.getSample (0, (int) (0.3 * kSr)) == doctest::Approx (0.5f).epsilon (1e-4));
    r.engine.setPatchEffects ("p1", nullptr);
    r.renderUntil (0.8);
    CHECK (r.out.getSample (0, (int) (0.7 * kSr)) == doctest::Approx (2.0f).epsilon (1e-4));
}

TEST_CASE ("Audio: Zusatzgerät mit eigenem Takt – Ring, Drift-Ausgleich, Routing")
{
    using namespace avc::media;
    using namespace audiotest;
    // Leser 0,1 % schneller als Schreiber: Füllstand bleibt durch die Regelung stabil, keine Aussetzer
    ExternalOutput ext (2, 48000.0, 48000.0 * 1.001, 1024, 256);
    std::vector<float> l (256), r (256);
    float* outs[2] = { l.data(), r.data() };
    double phase = 0.0;
    int written = 0, readTotal = 0;
    double ratioSum = 0.0;
    int ratioCount = 0;
    for (int block = 0; block < 12000; ++block)
    {
        ext.clearScratch (256);
        for (int i = 0; i < 256; ++i, phase += 2.0 * 3.14159265358979 * 440.0 / 48000.0)
            ext.channel (0)[i] = ext.channel (1)[i] = (float) std::sin (phase);
        ext.commit (256);
        written += 256;
        // Leser holt so viel, wie seiner (schnelleren) Uhr entspricht
        while (readTotal < (int) (written * 1.001) - 256)
        {
            ext.read (outs, 2, 256);
            readTotal += 256;
            if (block > 6000) { ratioSum += ext.currentRatio(); ++ratioCount; }
        }
    }
    CHECK (ext.underruns() <= 1); // höchstens das erste Einschwingen
    CHECK (ext.fillFrames() == doctest::Approx (1024.0).epsilon (0.3));
    CHECK (ratioSum / ratioCount == doctest::Approx (1.0 / 1.001).epsilon (0.0001)); // eingeschwungen
    CHECK (ext.currentRatio() == doctest::Approx (1.0 / 1.001).epsilon (0.0005));    // Restwelligkeit klein
    float pk = 0.0f;
    for (float v : l) pk = std::max (pk, std::abs (v));
    CHECK (pk == doctest::Approx (1.0f).epsilon (0.02)); // Sinus kommt unverzerrt an

    // Engine: Patch auf das Zusatzgerät → Hauptausgänge still, Zusatzgerät bekommt den Ton
    Renderer rd (2, 256);
    auto dev = std::make_shared<ExternalOutput> (2, kSr, kSr, 512, 256);
    rd.engine.setPatchDevice ("p1", dev);
    auto s = setupFor (makeDc (1.0, 1));
    REQUIRE (rd.engine.start (1, s, 0.0, 0.0));
    rd.renderUntil (0.5);
    CHECK (rd.out.getSample (0, (int) (0.3 * kSr)) == doctest::Approx (0.0f));
    CHECK (dev->fillFrames() > 0.4 * kSr); // alles im Ring, niemand liest
    std::vector<float> a (64), b (64);
    float* o2[2] = { a.data(), b.data() };
    dev->read (o2, 2, 64);
    CHECK (a[10] == doctest::Approx (1.0f).epsilon (1e-3));
}

TEST_CASE ("Audio: Loop-Crossfade überblendet am Loop-Punkt und kürzt jeden Durchgang")
{
    using namespace audiotest;
    Renderer r (2, 256);
    auto s = setupFor (makeDc (1.0, 1));
    s.timing.playCount = 2;
    s.timing.loopCrossfade = 0.2;
    REQUIRE (r.engine.start (1, s, 0.0, 0.0));
    r.renderUntil (2.5);
    CHECK (r.out.getSample (0, (int) (0.5 * kSr)) == doctest::Approx (1.0f).epsilon (1e-3));
    // Mitte der Überblendzone (0,8–1,0 s): zwei gleiche Signale gleichleistungs-überblendet = √2
    CHECK (r.out.getSample (0, (int) (0.9 * kSr)) == doctest::Approx (1.4142f).epsilon (0.01));
    CHECK (r.out.getSample (0, (int) (1.5 * kSr)) == doctest::Approx (1.0f).epsilon (1e-3));
    auto end = r.engine.finishedAt (1);
    REQUIRE (end.has_value());
    CHECK (*end == doctest::Approx (1.8).epsilon (0.002)); // 2 × 1 s − 0,2 s
}

TEST_CASE ("Audio: Sprung zum nächsten Slice verlässt eine Endlosschleife sofort")
{
    using namespace audiotest;
    Renderer r (2, 256);
    auto s = setupFor (makeDc (3.0, 1));
    s.timing.sliceMarkers = { 1.0, 2.0 };
    s.timing.sliceCounts = { 1, -1, 1 };
    REQUIRE (r.engine.start (1, s, 0.0, 0.0));
    r.renderUntil (1.5);
    r.engine.jumpToSlice (1, 1, true, 1.5);
    r.renderUntil (4.0);
    auto end = r.engine.finishedAt (1);
    REQUIRE (end.has_value());
    CHECK (*end == doctest::Approx (2.5).epsilon (0.01)); // letzter Abschnitt 2–3 s ab 1,5 s
}

TEST_CASE ("Audio: Stummschalten (Backup in Bereitschaft) blendet weich, Cues laufen weiter")
{
    using namespace audiotest;
    Renderer r (2, 256);
    REQUIRE (r.engine.start (1, setupFor (makeDc (2.0, 2, 0.5f)), 0.0, 0.0));
    r.renderUntil (0.1);
    CHECK (r.out.getSample (0, 4000) == doctest::Approx (0.5f));
    r.engine.outputMuted.store (true);
    r.renderUntil (0.2);
    const int muteStart = (int) std::lround (0.1 * kSr);
    CHECK (r.out.getSample (0, muteStart + 512) == 0.0f);                      // nach einem Block still
    CHECK (r.maxJump (0, muteStart, muteStart + 256) < 0.01f);                  // ohne Knacken
    CHECK (r.engine.activeVoiceCount() == 1);
    r.engine.outputMuted.store (false);
    r.renderUntil (0.3);
    CHECK (r.out.getSample (0, (int) std::lround (0.29 * kSr)) == doctest::Approx (0.5f));
}
