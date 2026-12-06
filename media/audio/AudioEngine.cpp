// SPDX-License-Identifier: AGPL-3.0-or-later
#include "AudioEngine.h"
#include "ExternalOutput.h"

#include <avc/ObjectAudio.h>
#include <avc/Timecode.h>

#include <algorithm>
#include <cmath>

#if defined(_MSC_VER)
 #pragma warning (push)
 #pragma warning (disable: 4244 4267 4100 4456 4458 4127 4305)
#elif defined(__GNUC__)
 #pragma GCC diagnostic push
 #pragma GCC diagnostic ignored "-Wshadow"
 #pragma GCC diagnostic ignored "-Wunused-parameter"
 #pragma GCC diagnostic ignored "-Wconversion"
#endif
#include <signalsmith/signalsmith-stretch.h>
#if defined(_MSC_VER)
 #pragma warning (pop)
#elif defined(__GNUC__)
 #pragma GCC diagnostic pop
#endif

namespace avc::media
{
namespace
{
    constexpr int kDeclickSamples = 96; // ~2 ms bei 48 kHz: weiches Stoppen/Pausieren ohne Knacken
    constexpr int kCacheFrames = 8192;  // Lesefenster je gestreamter Stimme

    inline float hermite (float y0, float y1, float y2, float y3, float t)
    {
        const float c0 = y1;
        const float c1 = 0.5f * (y2 - y0);
        const float c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
        const float c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
        return ((c3 * t + c2) * t + c1) * t + c0;
    }

    inline float gainOfDb (double db) { return (float) dbToGain (db); }
} // namespace

struct AudioEngine::RtPatches
{
    struct Route
    {
        std::int16_t cueOutput = 0;
        std::int16_t device = 0;
        float gain = 1.0f;
    };
    struct Patch
    {
        int cueOutputs = 2;
        int numRoutes = 0;
        float master = 1.0f;
        std::array<Route, kMaxRoutes> routes {};
        std::array<double, kMaxCueOutputs> spkX {}, spkY {}; // Lautsprecher für Objekt-Audio
    };
    int count = 0;
    std::array<Patch, kMaxPatches> patches {};
};

struct AudioEngine::Command
{
    enum class Type : std::uint8_t { Start, Stop, Pause, Resume, Ramp, Devamp, SetCrosspoint, SetPatches, StopAll, Jump };
    Type type = Type::Start;
    int voice = -1;
    InstanceId id = 0;
    double time = 0.0;
    ParamRamp ramp;
    DevampMode mode = DevampMode::NextSlice;
    int a = 0, b = 0;
    double value = 0.0;
    RtPatches* patches = nullptr;
};

struct AudioEngine::Voice
{
    enum class State : std::uint8_t { Idle, Waiting, Playing, Paused, Done };

    // vom Engine-Thread vor dem Start-Befehl gesetzt
    InstanceId id = 0;
    const AudioData* data = nullptr;
    int inChannels = 0;
    double fileRate = 48000.0;
    double rate = 1.0;
    PlaybackProgram program;
    int patch = 0;
    int cueOutputs = 2;
    std::array<std::array<float, kMaxCueOutputs>, kMaxFileChannels> matrix {};
    AutomatedValue main;
    std::array<AutomatedValue, kMaxCueOutputs> outs;
    struct XRamp
    {
        int in = -1, out = -1;
        AutomatedValue value;
    };
    std::array<XRamp, kMaxCrosspointRamps> xramps;
    // Objekt-Audio
    struct Object
    {
        AutomatedValue x, y;
        std::uint32_t channels = 0; // Bitmaske der Dateikanäle
    };
    int numObjects = 0;
    std::array<Object, kMaxAudioObjects> objects;
    double objectSpread = 0.0;
    float trim = 1.0f;
    std::array<std::array<float, kMaxCueOutputs>, kMaxFileChannels> objGain0 {}, objGain1 {};

    // Pegel Dateikanal → Cue-Ausgang aus den Objektpositionen zur Zeit t (Audio-Thread, ohne Allokation)
    void objectMatrix (double t, const double* spkX, const double* spkY, std::array<std::array<float, kMaxCueOutputs>, kMaxFileChannels>& m) const
    {
        for (int c = 0; c < inChannels; ++c) std::fill_n (m[(size_t) c].begin(), cueOutputs, 0.0f);
        std::array<float, kMaxCueOutputs> g {};
        for (int k = 0; k < numObjects; ++k)
        {
            const auto& o = objects[(size_t) k];
            objectPanGains (std::clamp (o.x.valueAt (t), -1.0, 1.0), std::clamp (o.y.valueAt (t), -1.0, 1.0), objectSpread, spkX, spkY, cueOutputs, g.data());
            for (int c = 0; c < inChannels; ++c)
                if ((o.channels >> c) & 1u)
                    for (int out = 0; out < cueOutputs; ++out) m[(size_t) c][(size_t) out] += g[(size_t) out] * trim;
        }
    }
    double startTime = 0.0;
    bool fadeInAtStart = false;
    bool isMic = false;
    bool isLtc = false;
    AutomatedValue rateAuto; // Rate-Fades
    EffectProcessor* fx = nullptr; // Cue-Effekte (gehalten von Slot::fx)
    struct FxParam { int slot = -1, index = -1; AutomatedValue value; };
    std::array<FxParam, 16> fxParams {}; // Fades von Plugin-Parametern
    LtcEncoder ltc;
    std::int64_t ltcRemaining = -1; // Samples bis zum Ende (-1 = endlos)
    std::array<int, kMaxFileChannels> micInputs {};
    // Streaming
    int index = 0;
    bool streamed = false;
    juce::MemoryMappedAudioFormatReader* reader = nullptr;
    std::vector<float> cache;
    std::int64_t cacheStart = 0;
    int cacheLen = 0;

    // Stellt sicher, dass die Bilder lo … hi im Lesefenster liegen (Audio-Thread, ohne Allokation)
    void ensureCache (std::int64_t lo, std::int64_t hi, std::int64_t frames)
    {
        if (lo >= cacheStart && hi < cacheStart + cacheLen) return;
        const std::int64_t start = std::max<std::int64_t> (0, lo - 4);
        const int n = (int) std::min<std::int64_t> (kCacheFrames, frames - start);
        std::array<float*, kMaxFileChannels> ptrs {};
        for (int c = 0; c < inChannels; ++c) ptrs[(size_t) c] = cache.data() + (size_t) c * kCacheFrames;
        if (n > 0) reader->read (ptrs.data(), inChannels, start, n);
        cacheStart = start;
        cacheLen = std::max (0, n);
    }
    float cached (int c, std::int64_t idx) const
    {
        const std::int64_t k = idx - cacheStart;
        return k >= 0 && k < cacheLen ? cache[(size_t) c * kCacheFrames + (size_t) k] : 0.0f;
    }
    // zweites Lesefenster für die Gegenposition beim Loop-Crossfade (sonst würde das erste ständig springen)
    std::vector<float> cache2;
    std::int64_t cache2Start = 0;
    int cache2Len = 0;
    void ensureCache2 (std::int64_t lo, std::int64_t hi, std::int64_t frames)
    {
        if (lo >= cache2Start && hi < cache2Start + cache2Len) return;
        const std::int64_t start = std::max<std::int64_t> (0, lo - 4);
        const int n = (int) std::min<std::int64_t> (kCacheFrames, frames - start);
        std::array<float*, kMaxFileChannels> ptrs {};
        for (int c = 0; c < inChannels; ++c) ptrs[(size_t) c] = cache2.data() + (size_t) c * kCacheFrames;
        if (n > 0) reader->read (ptrs.data(), inChannels, start, n);
        cache2Start = start;
        cache2Len = std::max (0, n);
    }
    float cached2 (int c, std::int64_t idx) const
    {
        const std::int64_t k = idx - cache2Start;
        return k >= 0 && k < cache2Len ? cache2[(size_t) c * kCacheFrames + (size_t) k] : 0.0f;
    }

    // Time-Stretch (Rate mit Tonhöhenerhalt); Objekte werden vom Engine-Thread angelegt
    bool stretchOn = false;
    std::unique_ptr<signalsmith::stretch::SignalsmithStretch<float>> stretch;
    std::vector<float> stretchIn;  // kMaxFileChannels × (maxBlock × 4 + 8)
    int stretchStride = 0;
    double stretchCarry = 0.0;

    // nur Audio-Thread
    State state = State::Idle;
    double stopTime = kInfinite;
    double pauseTime = kInfinite;
    double resumeTime = kInfinite;
    float env = 1.0f;
    float envStep = 0.0f;
    bool stopping = false, pausing = false;
    bool devampPending = false;
    DevampMode devampMode = DevampMode::NextSlice;
    bool jumpPending = false, jumpRelative = false;
    int jumpSlice = 0;

    float crosspointGain (int in, int out, double t) const
    {
        for (auto& x : xramps)
            if (x.in == in && x.out == out)
                return gainOfDb (x.value.valueAt (t));
        return matrix[(size_t) in][(size_t) out];
    }
};

// ===================================================================== Einrichtung

AudioEngine::AudioEngine()
{
    voices.reserve (kMaxVoices);
    for (int i = 0; i < kMaxVoices; ++i)
    {
        voices.push_back (std::make_unique<Voice>());
        voices.back()->index = i;
        streamPos[(size_t) i].store (0);
    }
    prefetchThread = std::thread ([this] { prefetchLoop(); });
    commandBuffer.resize ((size_t) commandFifo.getTotalSize());
    returnBuffer.resize ((size_t) returnFifo.getTotalSize());
    for (auto& p : peaks) p.store (0.0f);
    rtPatches = new RtPatches();
    rtPatches->count = 1;
    rtPatches->patches[0].numRoutes = 2;
    rtPatches->patches[0].routes[0] = { 0, 0, 1.0f };
    rtPatches->patches[0].routes[1] = { 1, 1, 1.0f };
    prepare (48000.0, 2048);
}

AudioEngine::~AudioEngine()
{
    prefetchQuit.store (true);
    if (prefetchThread.joinable())
        prefetchThread.join();
    // ausstehende Patch-Tabellen aus der Warteschlange freigeben
    int s1, n1, s2, n2;
    commandFifo.prepareToRead (commandFifo.getNumReady(), s1, n1, s2, n2);
    for (int i = 0; i < n1; ++i) if (commandBuffer[(size_t) (s1 + i)].type == Command::Type::SetPatches) delete commandBuffer[(size_t) (s1 + i)].patches;
    for (int i = 0; i < n2; ++i) if (commandBuffer[(size_t) (s2 + i)].type == Command::Type::SetPatches) delete commandBuffer[(size_t) (s2 + i)].patches;
    commandFifo.finishedRead (n1 + n2);
    drainReturns();
    delete rtPatches;
}

void AudioEngine::prepare (double sampleRate, int maxBlockSize)
{
    // nur aufrufen, während kein Audio-Thread läuft
    sr = sampleRate > 0.0 ? sampleRate : 48000.0;
    maxBlock = std::max (64, maxBlockSize);
    scratch.assign ((size_t) kMaxFileChannels * (size_t) maxBlock, 0.0f);
    fxScratch.assign ((size_t) kMaxCueOutputs * (size_t) maxBlock, 0.0f);
    // Patch-Busse an die neue Blockgröße und Abtastrate anpassen
    std::lock_guard<std::mutex> g (patchLock);
    for (auto& [id, w] : patchWant) updatePatchHolder (id, true);
}

void AudioEngine::releaseEffects ()
{
    masterFx.store (nullptr);
    masterKeep.clear();
    for (auto& p : patchFx) p.store (nullptr);
    patchKeep.clear();
    std::lock_guard<std::mutex> g (patchLock);
    patchWant.clear();
    for (auto& v : voices) v->fx = nullptr;
    for (auto& s : slots) s.fx.reset();
}

void AudioEngine::setMasterEffects (std::shared_ptr<EffectProcessor> fx, int numChannels)
{
    if (fx != nullptr)
    {
        fx->prepare (sr, maxBlock, std::clamp (numChannels, 1, kMaxDeviceOutputs));
        fx->reset();
    }
    masterFx.store (fx.get());
    // alte Ketten noch eine Weile halten (der Audio-Thread könnte sie im laufenden Block nutzen)
    masterKeep.push_back (std::move (fx));
    if (masterKeep.size() > 8) masterKeep.erase (masterKeep.begin());
}

void AudioEngine::setPatchEffects (const std::string& patchId, std::shared_ptr<EffectProcessor> fx)
{
    std::lock_guard<std::mutex> g (patchLock);
    auto& w = patchWant[patchId];
    if (w.fx == fx) return; // unverändert: Effekte laufen ohne Unterbrechung (Hall-Fahnen bleiben)
    w.fx = std::move (fx);
    updatePatchHolder (patchId, true);
}

void AudioEngine::setPatchDevice (const std::string& patchId, std::shared_ptr<ExternalOutput> sink)
{
    std::lock_guard<std::mutex> g (patchLock);
    auto& w = patchWant[patchId];
    if (w.sink == sink) return;
    w.sink = std::move (sink);
    updatePatchHolder (patchId, false);
}

void AudioEngine::updatePatchHolder (const std::string& patchId, bool fxChanged)
{
    auto it = patchIndex.find (patchId);
    if (it == patchIndex.end()) return;
    const int i = it->second;
    const auto& w = patchWant[patchId];
    std::shared_ptr<PatchFx> holder;
    if (w.fx != nullptr || w.sink != nullptr)
    {
        holder = std::make_shared<PatchFx>();
        holder->channels = std::clamp (i < (int) patchOutputs.size() ? patchOutputs[(size_t) i] : 2, 1, kMaxCueOutputs);
        holder->frames = maxBlock;
        holder->bus.assign ((size_t) holder->channels * (size_t) maxBlock, 0.0f);
        holder->fx = w.fx;
        holder->sink = w.sink;
        if (holder->fx != nullptr && fxChanged)
        {
            holder->fx->prepare (sr, maxBlock, holder->channels);
            holder->fx->reset();
        }
    }
    patchFx[(size_t) i].store (holder.get(), std::memory_order_release);
    // alte Busse noch eine Weile halten (der Audio-Thread könnte sie im laufenden Block nutzen)
    if (holder != nullptr) patchKeep.push_back (holder);
    if (patchKeep.size() > 4 * (size_t) kMaxPatches) patchKeep.erase (patchKeep.begin());
}

void AudioEngine::renderPatchEffects (float* const* outputs, int numOutputs, int numSamples, float sinkGain)
{
    if (rtPatches == nullptr) return;
    // Zusatzgeräte: mehrere Patches können dasselbe Gerät nutzen → je Gerät einmal leeren, sammeln, einmal anhängen
    std::array<ExternalOutput*, kMaxPatches> sinks {};
    int numSinks = 0;
    for (int i = 0; i < rtPatches->count; ++i)
    {
        PatchFx* p = patchFx[(size_t) i].load (std::memory_order_acquire);
        if (p == nullptr || numSamples > p->frames) continue;
        // jeden Block bearbeiten, auch ohne laufende Cues: Hall-Fahnen klingen aus, Zusatzgeräte bekommen lückenlos Daten
        std::array<float*, kMaxCueOutputs> ch {};
        for (int c = 0; c < p->channels; ++c) ch[(size_t) c] = p->channel (c);
        if (p->fx != nullptr) p->fx->process (ch.data(), p->channels, numSamples);
        const auto& patch = rtPatches->patches[(size_t) i];
        ExternalOutput* sink = p->sink.get();
        if (sink != nullptr && std::find (sinks.begin(), sinks.begin() + numSinks, sink) == sinks.begin() + numSinks)
        {
            sink->clearScratch (numSamples);
            sinks[(size_t) numSinks++] = sink;
        }
        for (int r = 0; r < patch.numRoutes; ++r)
        {
            const auto& route = patch.routes[(size_t) r];
            if (route.cueOutput >= p->channels) continue;
            float* dst = nullptr;
            if (sink != nullptr) dst = route.device < sink->channels() ? sink->channel (route.device) : nullptr;
            else dst = route.device < numOutputs ? outputs[route.device] : nullptr;
            const float g = sink != nullptr ? route.gain * sinkGain : route.gain; // Hauptgerät wird danach gesamt gedämpft
            if (dst != nullptr && g != 0.0f) juce::FloatVectorOperations::addWithMultiply (dst, ch[(size_t) route.cueOutput], g, numSamples);
        }
        for (int c = 0; c < p->channels; ++c) juce::FloatVectorOperations::clear (ch[(size_t) c], numSamples);
        p->used = false;
    }
    for (int k = 0; k < numSinks; ++k) sinks[(size_t) k]->commit (numSamples);
}

void AudioEngine::setPatches (const std::vector<AudioPatch>& patches)
{
    auto* t = new RtPatches();
    for (auto& p : patchFx) p.store (nullptr); // Reihenfolge kann sich ändern: Patch-Effekte neu setzen (refresh)
    patchIndex.clear();
    patchOutputs.clear();
    t->count = std::min ((int) patches.size(), kMaxPatches);
    for (int i = 0; i < t->count; ++i)
    {
        const auto& src = patches[(size_t) i];
        auto& p = t->patches[(size_t) i];
        p.cueOutputs = std::clamp (src.cueOutputs, 1, kMaxCueOutputs);
        p.master = gainOfDb (src.masterDb);
        for (int o = 0; o < p.cueOutputs; ++o)
        {
            const auto sp = speakerPosition (src, o);
            p.spkX[(size_t) o] = sp.x;
            p.spkY[(size_t) o] = sp.y;
        }
        if (src.routes.empty())
        {
            p.numRoutes = p.cueOutputs;
            for (int o = 0; o < p.cueOutputs; ++o)
                p.routes[(size_t) o] = { (std::int16_t) o, (std::int16_t) o, 1.0f };
        }
        else
        {
            p.numRoutes = 0;
            for (auto& r : src.routes)
            {
                if (p.numRoutes >= kMaxRoutes) break;
                if (r.cueOutput < 0 || r.cueOutput >= p.cueOutputs || r.deviceOutput < 0 || r.deviceOutput >= kMaxDeviceOutputs) continue;
                const float g = gainOfDb (r.db);
                if (g <= 0.0f) continue;
                p.routes[(size_t) p.numRoutes++] = { (std::int16_t) r.cueOutput, (std::int16_t) r.deviceOutput, g };
            }
        }
        patchIndex[src.id] = i;
        patchOutputs.push_back (p.cueOutputs);
    }
    // gewünschte Patch-Bearbeitung (Effekte, Zusatzgerät) auf die neuen Indizes übertragen
    std::lock_guard<std::mutex> pg (patchLock);
    for (auto it = patchWant.begin(); it != patchWant.end();)
    {
        if (patchIndex.count (it->first) == 0) { it = patchWant.erase (it); continue; }
        updatePatchHolder (it->first, true);
        ++it;
    }
    Command c;
    c.type = Command::Type::SetPatches;
    c.patches = t;
    pushCommand (c);
}

// ===================================================================== Engine-Thread

void AudioEngine::pushCommand (const Command& c)
{
    int s1, n1, s2, n2;
    commandFifo.prepareToWrite (1, s1, n1, s2, n2);
    if (n1 + n2 < 1)
    {
        // Warteschlange voll (Audio-Thread steht): Befehl geht verloren, Patch-Tabelle freigeben
        if (c.type == Command::Type::SetPatches) delete c.patches;
        return;
    }
    commandBuffer[(size_t) (n1 > 0 ? s1 : s2)] = c;
    commandFifo.finishedWrite (1);
}

void AudioEngine::drainReturns ()
{
    int s1, n1, s2, n2;
    returnFifo.prepareToRead (returnFifo.getNumReady(), s1, n1, s2, n2);
    auto handle = [this] (const Return& r)
    {
        if (r.oldPatches != nullptr)
        {
            delete r.oldPatches;
            return;
        }
        if (r.voice >= 0 && r.voice < kMaxVoices)
        {
            auto& s = slots[(size_t) r.voice];
            if (s.id == r.id)
            {
                s.busy = false;
                s.data.reset();
                s.fx.reset();
                s.id = 0;
                std::lock_guard<std::mutex> g (prefetchLock);
                prefetchList.erase (r.voice);
            }
            finished[r.id] = r.finishTime;
        }
    };
    for (int i = 0; i < n1; ++i) handle (returnBuffer[(size_t) (s1 + i)]);
    for (int i = 0; i < n2; ++i) handle (returnBuffer[(size_t) (s2 + i)]);
    returnFifo.finishedRead (n1 + n2);
    if (finished.size() > 2000)
        finished.erase (finished.begin(), std::next (finished.begin(), 1000));
}

int AudioEngine::findVoice (InstanceId id) const
{
    for (int i = 0; i < kMaxVoices; ++i)
        if (slots[(size_t) i].busy && slots[(size_t) i].id == id)
            return i;
    return -1;
}

void AudioEngine::buildStaticMatrix (Voice& v, const VoiceSetup& s, int cueOutputs)
{
    for (auto& row : v.matrix) row.fill (0.0f);
    const float trim = gainOfDb (s.trimDb);
    if (s.crosspoints.empty())
    {
        if (v.inChannels == 1)
        {
            v.matrix[0][0] = trim;
            if (cueOutputs > 1) v.matrix[0][1] = trim;
        }
        else
            for (int c = 0; c < std::min (v.inChannels, cueOutputs); ++c)
                v.matrix[(size_t) c][(size_t) c] = trim;
    }
    else
    {
        for (auto& x : s.crosspoints)
            if (x.input >= 0 && x.input < v.inChannels && x.output >= 0 && x.output < cueOutputs)
                v.matrix[(size_t) x.input][(size_t) x.output] = gainOfDb (x.db) * trim;
    }
}

bool AudioEngine::start (InstanceId id, const VoiceSetup& s, double atTime, double offset)
{
    drainReturns();
    if (s.data == nullptr || s.data->numFrames() <= 0)
        return false;
    int v = -1;
    for (int i = 0; i < kMaxVoices; ++i)
        if (! slots[(size_t) i].busy) { v = i; break; }
    if (v < 0)
    {
        dropped.fetch_add (1);
        return false;
    }

    Voice& voice = *voices[(size_t) v];
    voice.id = id;
    voice.isMic = false;
    voice.isLtc = false;
    voice.data = s.data.get();
    voice.inChannels = std::min (s.data->numChannels(), kMaxFileChannels);
    voice.fileRate = s.data->sampleRate > 0.0 ? s.data->sampleRate : sr;
    MediaTiming t = s.timing;
    if (t.fileDuration <= 0.0) t.fileDuration = s.data->duration();
    if (t.fileDuration > s.data->duration()) t.fileDuration = s.data->duration();
    voice.rate = std::clamp (t.rate, 0.03, 33.0);
    // Mit Tonhöhenerhalt immer über den Stretcher (auch Rate 1), damit Rate-Fades die Tonhöhe halten
    voice.stretchOn = s.preservePitch;
    if (voice.stretchOn)
    {
        voice.rate = std::clamp (voice.rate, 0.25, 4.0);
        if (voice.stretch == nullptr)
            voice.stretch = std::make_unique<signalsmith::stretch::SignalsmithStretch<float>>();
        voice.stretch->presetCheaper (std::min (s.data->numChannels(), kMaxFileChannels), (float) sr);
        voice.stretch->reset();
        voice.stretchStride = maxBlock * 4 + 8;
        voice.stretchIn.assign ((size_t) kMaxFileChannels * (size_t) voice.stretchStride, 0.0f);
        voice.stretchCarry = 0.0;
    }
    voice.rateAuto.reset (voice.rate);
    voice.numObjects = std::min ((int) s.objects.size(), kMaxAudioObjects);
    voice.objectSpread = s.objectSpread;
    voice.trim = gainOfDb (s.trimDb);
    for (int k = 0; k < voice.numObjects; ++k)
    {
        auto& o = voice.objects[(size_t) k];
        o.x.reset (s.objects[(size_t) k].x);
        o.y.reset (s.objects[(size_t) k].y);
        o.channels = 0;
        for (int ch : s.objects[(size_t) k].channels)
            if (ch >= 0 && ch < std::min (voice.inChannels, 32)) o.channels |= 1u << ch;
    }
    voice.program.setup (t);
    if (offset > 0.0)
        voice.program.seek (offset * voice.rate);
    voice.streamed = s.data->isStreamed();
    voice.reader = voice.streamed ? s.data->stream.get() : nullptr;
    voice.cacheStart = 0;
    voice.cacheLen = 0;
    voice.cache2Start = 0;
    voice.cache2Len = 0;
    if (voice.streamed)
    {
        if (voice.cache.size() < (size_t) kMaxFileChannels * kCacheFrames)
            voice.cache.assign ((size_t) kMaxFileChannels * kCacheFrames, 0.0f);
        if (s.timing.loopCrossfade > 0.0 && voice.cache2.size() < (size_t) kMaxFileChannels * kCacheFrames)
            voice.cache2.assign ((size_t) kMaxFileChannels * kCacheFrames, 0.0f);
        // Startbereich vorab einlesen lassen
        const auto first = (std::int64_t) (voice.program.position() * voice.fileRate);
        for (std::int64_t i = first; i < std::min (s.data->numFrames(), first + (std::int64_t) (voice.fileRate * 5)); i += 512)
            voice.reader->touchSample (i);
        streamPos[(size_t) v].store (first);
        std::lock_guard<std::mutex> g (prefetchLock);
        prefetchList[v] = s.data;
    }

    auto it = patchIndex.find (s.patch);
    voice.patch = it != patchIndex.end() ? it->second : 0;
    voice.cueOutputs = voice.patch < (int) patchOutputs.size() ? patchOutputs[(size_t) voice.patch] : 2;
    buildStaticMatrix (voice, s, voice.cueOutputs);
    voice.main.reset (s.mainDb);
    for (int o = 0; o < kMaxCueOutputs; ++o)
        voice.outs[(size_t) o].reset (o < (int) s.outputDb.size() ? s.outputDb[(size_t) o] : 0.0);
    for (auto& x : voice.xramps) x.in = x.out = -1;
    voice.startTime = atTime;
    voice.fadeInAtStart = offset > 0.0;

    auto& slot = slots[(size_t) v];
    voice.fx = s.effects.get();
    if (voice.fx != nullptr)
    {
        voice.fx->prepare (sr, maxBlock, voice.cueOutputs);
        voice.fx->reset();
    }
    slot.busy = true;
    slot.id = id;
    slot.data = s.data;
    slot.fx = s.effects;
    finished.erase (id);

    Command c;
    c.type = Command::Type::Start;
    c.voice = v;
    c.id = id;
    c.time = atTime;
    pushCommand (c);
    return true;
}

bool AudioEngine::startMic (InstanceId id, const MicSetup& m, double atTime)
{
    drainReturns();
    if (m.inputs.empty())
        return false;
    int v = -1;
    for (int i = 0; i < kMaxVoices; ++i)
        if (! slots[(size_t) i].busy) { v = i; break; }
    if (v < 0)
    {
        dropped.fetch_add (1);
        return false;
    }
    Voice& voice = *voices[(size_t) v];
    voice.id = id;
    voice.isMic = true;
    voice.numObjects = 0;
    voice.fx = nullptr;
    voice.isLtc = false;
    voice.stretchOn = false;
    voice.streamed = false;
    voice.data = nullptr;
    voice.inChannels = std::min ((int) m.inputs.size(), kMaxFileChannels);
    for (int i = 0; i < voice.inChannels; ++i) voice.micInputs[(size_t) i] = m.inputs[(size_t) i];
    voice.rate = 1.0;
    auto it = patchIndex.find (m.patch);
    voice.patch = it != patchIndex.end() ? it->second : 0;
    voice.cueOutputs = voice.patch < (int) patchOutputs.size() ? patchOutputs[(size_t) voice.patch] : 2;
    VoiceSetup vs;
    vs.crosspoints = m.crosspoints;
    buildStaticMatrix (voice, vs, voice.cueOutputs);
    voice.main.reset (m.mainDb);
    for (int o = 0; o < kMaxCueOutputs; ++o)
        voice.outs[(size_t) o].reset (o < (int) m.outputDb.size() ? m.outputDb[(size_t) o] : 0.0);
    for (auto& x : voice.xramps) x.in = x.out = -1;
    voice.startTime = atTime;
    voice.fadeInAtStart = true;
    auto& slot = slots[(size_t) v];
    slot.busy = true;
    slot.id = id;
    slot.data.reset();
    finished.erase (id);
    Command c;
    c.type = Command::Type::Start;
    c.voice = v;
    c.id = id;
    c.time = atTime;
    pushCommand (c);
    return true;
}

bool AudioEngine::startLtc (InstanceId id, const LtcSetup& l, double atTime)
{
    drainReturns();
    int v = -1;
    for (int i = 0; i < kMaxVoices; ++i)
        if (! slots[(size_t) i].busy) { v = i; break; }
    if (v < 0)
    {
        dropped.fetch_add (1);
        return false;
    }
    Voice& voice = *voices[(size_t) v];
    voice.id = id;
    voice.isMic = false;
    voice.isLtc = true;
    voice.numObjects = 0;
    voice.fx = nullptr;
    voice.stretchOn = false;
    voice.streamed = false;
    voice.data = nullptr;
    voice.inChannels = 1;
    voice.rate = 1.0;
    voice.ltc.reset (sr, l.format, l.startSeconds, 1.0f);
    voice.ltcRemaining = std::isfinite (l.duration) ? (std::int64_t) std::llround (std::max (0.0, l.duration) * sr) : -1;
    auto it = patchIndex.find (l.patch);
    voice.patch = it != patchIndex.end() ? it->second : 0;
    voice.cueOutputs = voice.patch < (int) patchOutputs.size() ? patchOutputs[(size_t) voice.patch] : 2;
    VoiceSetup vs;
    vs.crosspoints = { Crosspoint { 0, std::clamp (l.channel, 0, kMaxCueOutputs - 1), 0.0 } };
    buildStaticMatrix (voice, vs, voice.cueOutputs);
    voice.main.reset (l.levelDb);
    for (int o = 0; o < kMaxCueOutputs; ++o)
        voice.outs[(size_t) o].reset (0.0);
    for (auto& x : voice.xramps) x.in = x.out = -1;
    voice.startTime = atTime;
    voice.fadeInAtStart = false; // Timecode beginnt sofort mit voller Flanke
    auto& slot = slots[(size_t) v];
    slot.busy = true;
    slot.id = id;
    slot.data.reset();
    finished.erase (id);
    Command c;
    c.type = Command::Type::Start;
    c.voice = v;
    c.id = id;
    c.time = atTime;
    pushCommand (c);
    return true;
}

void AudioEngine::stop (InstanceId id, double atTime)
{
    drainReturns();
    const int v = findVoice (id);
    if (v < 0) return;
    Command c;
    c.type = Command::Type::Stop;
    c.voice = v;
    c.id = id;
    c.time = atTime;
    pushCommand (c);
}

void AudioEngine::pause (InstanceId id, double atTime)
{
    const int v = findVoice (id);
    if (v < 0) return;
    Command c;
    c.type = Command::Type::Pause;
    c.voice = v;
    c.id = id;
    c.time = atTime;
    pushCommand (c);
}

void AudioEngine::resume (InstanceId id, double atTime)
{
    const int v = findVoice (id);
    if (v < 0) return;
    Command c;
    c.type = Command::Type::Resume;
    c.voice = v;
    c.id = id;
    c.time = atTime;
    pushCommand (c);
}

void AudioEngine::automate (InstanceId id, const ParamRamp& ramp)
{
    if (! ramp.param.isAudio() && ramp.param.kind != ParamId::Kind::Rate)
        return;
    const int v = findVoice (id);
    if (v < 0) return;
    Command c;
    c.type = Command::Type::Ramp;
    c.voice = v;
    c.id = id;
    c.ramp = ramp;
    pushCommand (c);
}

void AudioEngine::devamp (InstanceId id, DevampMode mode, double atTime)
{
    const int v = findVoice (id);
    if (v < 0) return;
    Command c;
    c.type = Command::Type::Devamp;
    c.voice = v;
    c.id = id;
    c.mode = mode;
    c.time = atTime;
    pushCommand (c);
}

void AudioEngine::jumpToSlice (InstanceId id, int slice, bool relative, double atTime)
{
    const int v = findVoice (id);
    if (v < 0) return;
    Command c;
    c.type = Command::Type::Jump;
    c.voice = v;
    c.id = id;
    c.a = slice;
    c.b = relative ? 1 : 0;
    c.time = atTime;
    pushCommand (c);
}

void AudioEngine::updateLevels (InstanceId id, const VoiceSetup& s)
{
    const int v = findVoice (id);
    if (v < 0) return;
    const Voice& voice = *voices[(size_t) v];
    auto send = [&] (ParamId p, double db)
    {
        Command c;
        c.type = Command::Type::Ramp;
        c.voice = v;
        c.id = id;
        c.ramp.param = p;
        c.ramp.to = db;
        c.ramp.startTime = -1.0; // sofort
        c.ramp.duration = 0.0;
        pushCommand (c);
    };
    send ({ ParamId::Kind::MainLevel }, s.mainDb);
    for (int o = 0; o < voice.cueOutputs; ++o)
        send ({ ParamId::Kind::OutputLevel, o }, o < (int) s.outputDb.size() ? s.outputDb[(size_t) o] : 0.0);
    // Objektpositionen (Anzahl und Kanäle gelten ab dem nächsten Start)
    for (int k = 0; k < std::min ((int) s.objects.size(), voice.numObjects); ++k)
    {
        send ({ ParamId::Kind::ObjectX, k }, s.objects[(size_t) k].x);
        send ({ ParamId::Kind::ObjectY, k }, s.objects[(size_t) k].y);
    }

    // neue statische Matrix berechnen und Unterschiede senden
    Voice tmp;
    tmp.inChannels = voice.inChannels;
    buildStaticMatrix (tmp, s, voice.cueOutputs);
    for (int i = 0; i < voice.inChannels; ++i)
        for (int o = 0; o < voice.cueOutputs; ++o)
        {
            Command c;
            c.type = Command::Type::SetCrosspoint;
            c.voice = v;
            c.id = id;
            c.a = i;
            c.b = o;
            c.value = tmp.matrix[(size_t) i][(size_t) o];
            pushCommand (c);
        }
}

std::optional<double> AudioEngine::finishedAt (InstanceId id)
{
    drainReturns();
    auto it = finished.find (id);
    if (it == finished.end()) return std::nullopt;
    return it->second;
}

bool AudioEngine::isPlaying (InstanceId id)
{
    drainReturns();
    return findVoice (id) >= 0;
}

void AudioEngine::stopAllNow ()
{
    Command c;
    c.type = Command::Type::StopAll;
    c.time = -kInfinite;
    pushCommand (c);
}

float AudioEngine::takePeak (int channel)
{
    if (channel < 0 || channel >= kMaxDeviceOutputs) return 0.0f;
    return peaks[(size_t) channel].exchange (0.0f);
}

void AudioEngine::prefetchLoop ()
{
    // Liest den Bereich vor der Abspielposition gestreamter Stimmen in den Speicher,
    // damit der Audio-Thread nie auf die Festplatte warten muss
    while (! prefetchQuit.load())
    {
        std::this_thread::sleep_for (std::chrono::milliseconds (25));
        std::vector<std::pair<int, AudioDataPtr>> work;
        {
            std::lock_guard<std::mutex> g (prefetchLock);
            work.assign (prefetchList.begin(), prefetchList.end());
        }
        for (auto& [voice, data] : work)
        {
            if (data == nullptr || data->stream == nullptr) continue;
            const std::int64_t pos = streamPos[(size_t) voice].load (std::memory_order_relaxed);
            const std::int64_t end = std::min (data->numFrames(), pos + (std::int64_t) (data->sampleRate * 8.0));
            for (std::int64_t i = std::max<std::int64_t> (0, pos); i < end; i += 256)
                data->stream->touchSample (i);
        }
    }
}

// ===================================================================== Audio-Thread

void AudioEngine::applyCommand (const Command& c)
{
    if (c.type == Command::Type::SetPatches)
    {
        RtPatches* old = rtPatches;
        rtPatches = c.patches;
        int s1, n1, s2, n2;
        returnFifo.prepareToWrite (1, s1, n1, s2, n2);
        if (n1 + n2 > 0)
        {
            Return r;
            r.oldPatches = old;
            returnBuffer[(size_t) (n1 > 0 ? s1 : s2)] = r;
            returnFifo.finishedWrite (1);
        }
        // sonst bleibt die alte Tabelle als kleines Leck bestehen – besser als im Audio-Thread freizugeben
        return;
    }
    if (c.type == Command::Type::StopAll)
    {
        for (int k = 0; k < numActive; ++k)
        {
            Voice& v = *voices[(size_t) active[(size_t) k]];
            if (v.state == Voice::State::Waiting || v.state == Voice::State::Paused)
            {
                v.state = Voice::State::Done;
                v.stopTime = -kInfinite;
            }
            else
                v.stopTime = -kInfinite;
        }
        return;
    }
    if (c.voice < 0 || c.voice >= kMaxVoices)
        return;
    Voice& v = *voices[(size_t) c.voice];
    if (c.type != Command::Type::Start && (v.id != c.id || v.state == Voice::State::Idle))
        return;

    switch (c.type)
    {
        case Command::Type::Start:
            for (auto& fp : v.fxParams) fp.slot = -1;
            v.state = Voice::State::Waiting;
            v.stopTime = v.pauseTime = v.resumeTime = kInfinite;
            v.stopping = v.pausing = false;
            v.devampPending = false;
            v.jumpPending = false;
            v.env = v.fadeInAtStart ? 0.0f : 1.0f;
            v.envStep = v.fadeInAtStart ? 1.0f / kDeclickSamples : 0.0f;
            active[(size_t) numActive++] = c.voice;
            break;
        case Command::Type::Stop:
            v.stopTime = std::min (v.stopTime, c.time);
            break;
        case Command::Type::Pause:
            v.pauseTime = c.time;
            v.resumeTime = kInfinite;
            break;
        case Command::Type::Resume:
            if (v.state == Voice::State::Paused)
                v.resumeTime = c.time;
            else
                v.pauseTime = kInfinite; // Pause noch nicht erreicht: aufheben
            break;
        case Command::Type::Ramp:
        {
            ParamRamp r = c.ramp;
            if (r.param.kind == ParamId::Kind::MainLevel)
                v.main.applyRamp (r);
            else if (r.param.kind == ParamId::Kind::OutputLevel && r.param.a >= 0 && r.param.a < kMaxCueOutputs)
                v.outs[(size_t) r.param.a].applyRamp (r);
            else if (r.param.kind == ParamId::Kind::Rate)
                v.rateAuto.applyRamp (r);
            else if (r.param.kind == ParamId::Kind::EffectParam && v.fx != nullptr)
            {
                Voice::FxParam* slot = nullptr;
                for (auto& fp : v.fxParams)
                    if (fp.slot == r.param.a && fp.index == r.param.b) { slot = &fp; break; }
                if (slot == nullptr)
                    for (auto& fp : v.fxParams)
                        if (fp.slot < 0)
                        {
                            slot = &fp;
                            slot->slot = r.param.a;
                            slot->index = r.param.b;
                            slot->value.reset (v.fx->getParameter (r.param.a, r.param.b)); // Startwert: aktueller Plugin-Wert
                            break;
                        }
                if (slot != nullptr)
                {
                    r.to = std::clamp (r.to, r.relative ? -1.0 : 0.0, 1.0);
                    slot->value.applyRamp (r);
                }
            }
            else if (r.param.isObject() && r.param.a >= 0 && r.param.a < v.numObjects)
                (r.param.kind == ParamId::Kind::ObjectX ? v.objects[(size_t) r.param.a].x : v.objects[(size_t) r.param.a].y).applyRamp (r);
            else if (r.param.kind == ParamId::Kind::Crosspoint && r.param.a >= 0 && r.param.a < kMaxFileChannels
                     && r.param.b >= 0 && r.param.b < kMaxCueOutputs)
            {
                Voice::XRamp* slot = nullptr;
                for (auto& x : v.xramps)
                    if (x.in == r.param.a && x.out == r.param.b) { slot = &x; break; }
                if (slot == nullptr)
                    for (auto& x : v.xramps)
                        if (x.in < 0)
                        {
                            slot = &x;
                            slot->in = r.param.a;
                            slot->out = r.param.b;
                            slot->value.reset (gainToDb (v.matrix[(size_t) r.param.a][(size_t) r.param.b]));
                            break;
                        }
                if (slot != nullptr)
                    slot->value.applyRamp (r);
            }
            break;
        }
        case Command::Type::Devamp:
            v.devampPending = true;
            v.devampMode = c.mode;
            break;
        case Command::Type::Jump:
            v.jumpPending = true;
            v.jumpSlice = c.a;
            v.jumpRelative = c.b != 0;
            break;
        case Command::Type::SetCrosspoint:
            if (c.a >= 0 && c.a < kMaxFileChannels && c.b >= 0 && c.b < kMaxCueOutputs)
            {
                v.matrix[(size_t) c.a][(size_t) c.b] = (float) c.value;
                for (auto& x : v.xramps)
                    if (x.in == c.a && x.out == c.b)
                        x.value.setImmediate (gainToDb (c.value));
            }
            break;
        default:
            break;
    }
}

void AudioEngine::process (const float* const* inputs, int numInputs, float* const* outputs, int numOutputs, int numSamples, double blockStartTime)
{
    currentInputs = inputs;
    currentNumInputs = inputs != nullptr ? numInputs : 0;
    // große Blöcke in Teilstücke zerlegen
    if (numSamples > maxBlock)
    {
        std::array<float*, kMaxDeviceOutputs> sub {};
        int done = 0;
        while (done < numSamples)
        {
            const int n = std::min (maxBlock, numSamples - done);
            std::array<const float*, kMaxDeviceOutputs> subIn {};
            for (int c = 0; c < std::min (numOutputs, kMaxDeviceOutputs); ++c)
                sub[(size_t) c] = outputs[c] + done;
            for (int c = 0; c < std::min (numInputs, kMaxDeviceOutputs); ++c)
                subIn[(size_t) c] = inputs != nullptr && inputs[c] != nullptr ? inputs[c] + done : nullptr;
            process (inputs != nullptr ? subIn.data() : nullptr, std::min (numInputs, kMaxDeviceOutputs), sub.data(),
                     std::min (numOutputs, kMaxDeviceOutputs), n, blockStartTime + done / sr);
            done += n;
        }
        return;
    }

    for (int c = 0; c < numOutputs; ++c)
        if (outputs[c] != nullptr)
            juce::FloatVectorOperations::clear (outputs[c], numSamples);

    // Befehle übernehmen
    {
        int s1, n1, s2, n2;
        commandFifo.prepareToRead (commandFifo.getNumReady(), s1, n1, s2, n2);
        for (int i = 0; i < n1; ++i) applyCommand (commandBuffer[(size_t) (s1 + i)]);
        for (int i = 0; i < n2; ++i) applyCommand (commandBuffer[(size_t) (s2 + i)]);
        commandFifo.finishedRead (n1 + n2);
    }

    for (int k = 0; k < numActive;)
    {
        const int vi = active[(size_t) k];
        Voice& v = *voices[(size_t) vi];
        if (v.state != Voice::State::Done)
            renderVoice (v, outputs, numOutputs, numSamples, blockStartTime);
        if (v.state == Voice::State::Done)
        {
            int s1, n1, s2, n2;
            returnFifo.prepareToWrite (1, s1, n1, s2, n2);
            if (n1 + n2 < 1)
            {
                ++k; // Rückmeldung später erneut versuchen
                continue;
            }
            Return r;
            r.voice = vi;
            r.id = v.id;
            r.finishTime = std::isfinite (v.stopTime) ? std::max (v.stopTime, v.startTime) : blockStartTime;
            returnBuffer[(size_t) (n1 > 0 ? s1 : s2)] = r;
            returnFifo.finishedWrite (1);
            v.state = Voice::State::Idle;
            active[(size_t) k] = active[(size_t) (numActive - 1)];
            --numActive;
            continue;
        }
        ++k;
    }
    activeCount.store (numActive, std::memory_order_relaxed);

    // Stummschaltung (Backup in Bereitschaft): Zusatzgeräte im Patch-Pfad, Hauptgerät unten
    const float muteFrom = muteGain, muteTo = outputMuted.load (std::memory_order_relaxed) ? 0.0f : 1.0f;
    muteGain = muteTo;
    renderPatchEffects (outputs, std::min (numOutputs, kMaxDeviceOutputs), numSamples, muteTo);

    if (auto* m = masterFx.load (std::memory_order_acquire))
        m->process (outputs, std::min (numOutputs, kMaxDeviceOutputs), numSamples);
    if (muteFrom != 1.0f || muteTo != 1.0f)
        for (int c = 0; c < std::min (numOutputs, kMaxDeviceOutputs); ++c)
            if (outputs[c] != nullptr)
            {
                if (muteFrom == muteTo) juce::FloatVectorOperations::multiply (outputs[c], muteTo, numSamples);
                else for (int i = 0; i < numSamples; ++i) outputs[c][i] *= muteFrom + (muteTo - muteFrom) * (float) i / (float) numSamples;
            }

    for (int c = 0; c < std::min (numOutputs, kMaxDeviceOutputs); ++c)
    {
        if (outputs[c] == nullptr) continue;
        const auto range = juce::FloatVectorOperations::findMinAndMax (outputs[c], numSamples);
        const float pk = std::max (std::abs (range.getStart()), std::abs (range.getEnd()));
        float prev = peaks[(size_t) c].load (std::memory_order_relaxed);
        while (pk > prev && ! peaks[(size_t) c].compare_exchange_weak (prev, pk, std::memory_order_relaxed)) {}
    }
}

void AudioEngine::renderVoice (Voice& v, float* const* outputs, int numOutputs, int numSamples, double blockStart)
{
    const double blockEnd = blockStart + numSamples / sr;
    auto sampleAt = [&] (double t)
    {
        const double s = std::ceil ((t - blockStart) * sr - 1e-6);
        return (int) std::clamp (s, 0.0, (double) numSamples);
    };

    int s0 = 0;
    if (v.state == Voice::State::Waiting)
    {
        if (v.stopTime <= v.startTime)
        {
            v.state = Voice::State::Done;
            v.stopTime = v.startTime;
            return;
        }
        if (v.startTime >= blockEnd)
            return;
        s0 = sampleAt (v.startTime);
        v.state = Voice::State::Playing;
    }
    if (v.state == Voice::State::Paused)
    {
        if (v.stopTime < blockEnd)
        {
            v.state = Voice::State::Done;
            return;
        }
        if (v.resumeTime >= blockEnd)
            return;
        s0 = sampleAt (v.resumeTime);
        v.resumeTime = kInfinite;
        v.state = Voice::State::Playing;
        v.env = 0.0f;
        v.envStep = 1.0f / kDeclickSamples;
    }

    const bool live = v.isMic || v.isLtc; // keine Datei
    if (v.devampPending && ! live)
    {
        v.program.devamp (v.devampMode);
        v.devampPending = false;
    }
    if (v.jumpPending && ! live)
    {
        v.program.jumpToSegment (v.jumpSlice, v.jumpRelative); // Sprung zum Blockbeginn
        v.jumpPending = false;
    }

    const int stopIdx = v.stopTime < blockEnd ? sampleAt (v.stopTime) : numSamples + 1;
    const int pauseIdx = v.pauseTime < blockEnd ? sampleAt (v.pauseTime) : numSamples + 1;

    const int frames = live ? 0 : (int) v.data->numFrames();
    const int inCh = v.inChannels;
    const float* const* src = (live || v.streamed) ? nullptr : v.data->samples.getArrayOfReadPointers();
    auto readFrame = [&v, src, frames] (int c, int i0, int j1, int i2, int i3, float t)
    {
        if (v.streamed)
        {
            v.ensureCache (i0, i3, frames);
            return t == 0.0f ? v.cached (c, j1) : hermite (v.cached (c, i0), v.cached (c, j1), v.cached (c, i2), v.cached (c, i3), t);
        }
        const float* sp = src[c];
        return t == 0.0f ? sp[j1] : hermite (sp[i0], sp[j1], sp[i2], sp[i3], t);
    };
    // Loop-Crossfade: Sample an der Gegenposition (Dateisekunden), gleichleistungs-überblendet
    auto readOther = [&v, src, frames] (int c, double filePos)
    {
        const double p = filePos * v.fileRate;
        const int i1 = (int) std::floor (p);
        const float t = (float) (p - i1);
        const int i0 = std::max (i1 - 1, 0), i2 = std::min (i1 + 1, frames - 1), i3 = std::min (i1 + 2, frames - 1);
        const int j1 = std::clamp (i1, 0, frames - 1);
        if (v.streamed)
        {
            if (v.cache2.empty()) return 0.0f;
            v.ensureCache2 (i0, i3, frames);
            return hermite (v.cached2 (c, i0), v.cached2 (c, j1), v.cached2 (c, i2), v.cached2 (c, i3), t);
        }
        const float* sp = src[c];
        return hermite (sp[i0], sp[j1], sp[i2], sp[i3], t);
    };
    if (! live) // Rate-Fades: Rate je Block nachführen
        v.rate = v.stretchOn ? std::clamp (v.rateAuto.valueAt (blockStart), 0.25, 4.0) : std::clamp (v.rateAuto.valueAt (blockStart), 0.03, 33.0);
    const double step = v.rate / sr; // Dateisekunden je Ausgabesample
    float* tmp = scratch.data();
    const int stride = maxBlock;

    int e = s0;
    bool done = false, paused = false;
    if (v.stretchOn && s0 < numSamples)
    {
        // Eingang mit Tempo 1 lesen (Samplerate gewandelt), dann auf die Ausgabelänge strecken
        const int nOut = numSamples - s0;
        const double wanted = nOut * v.rate + v.stretchCarry;
        const int nIn = std::clamp ((int) std::floor (wanted), 0, v.stretchStride - 8);
        v.stretchCarry = wanted - nIn;
        const double inStep = 1.0 / sr;
        for (int k = 0; k < nIn; ++k)
        {
            const bool fin = v.program.finished();
            const double p = v.program.position() * v.fileRate;
            const int i1 = (int) std::floor (p);
            const float t = (float) (p - i1);
            const int i0 = std::max (i1 - 1, 0), i2 = std::min (i1 + 1, frames - 1), i3 = std::min (i1 + 2, frames - 1);
            const int j1 = std::clamp (i1, 0, frames - 1);
            double op, g;
            const bool xfade = ! fin && v.program.crossfadeAt (op, g);
            const float ga = xfade ? std::cos ((float) g * 1.5707963f) : 1.0f, gb = xfade ? std::sin ((float) g * 1.5707963f) : 0.0f;
            for (int c = 0; c < inCh; ++c)
                v.stretchIn[(size_t) c * (size_t) v.stretchStride + (size_t) k]
                    = fin ? 0.0f : (xfade ? readFrame (c, i0, j1, i2, i3, t) * ga + readOther (c, op) * gb : readFrame (c, i0, j1, i2, i3, t));
            if (! fin) v.program.advance (inStep, [] (double, double) {});
        }
        std::array<float*, kMaxFileChannels> ins {}, outs {};
        for (int c = 0; c < inCh; ++c)
        {
            ins[(size_t) c] = v.stretchIn.data() + (size_t) c * (size_t) v.stretchStride;
            outs[(size_t) c] = tmp + (size_t) c * (size_t) stride + (size_t) s0;
        }
        v.stretch->process (ins.data(), nIn, outs.data(), nOut);
        for (int i = s0; i < numSamples; ++i)
        {
            if (! v.stopping && i >= stopIdx) { v.stopping = true; v.envStep = -1.0f / kDeclickSamples; }
            if (! v.pausing && ! v.stopping && i >= pauseIdx) { v.pausing = true; v.envStep = -1.0f / kDeclickSamples; }
            for (int c = 0; c < inCh; ++c)
                tmp[(size_t) c * (size_t) stride + (size_t) i] *= v.env;
            e = i + 1;
            if (v.envStep != 0.0f)
            {
                v.env += v.envStep;
                if (v.env >= 1.0f) { v.env = 1.0f; v.envStep = 0.0f; }
                if (v.env <= 0.0f)
                {
                    v.env = 0.0f;
                    v.envStep = 0.0f;
                    if (v.stopping) { done = true; break; }
                    if (v.pausing) { paused = true; break; }
                }
            }
        }
        if (! done && ! paused && v.program.finished())
        {
            done = true;
            v.stopTime = std::min (v.stopTime, blockEnd);
        }
    }
    else
    for (int i = s0; i < numSamples; ++i)
    {
        if (! v.stopping && i >= stopIdx)
        {
            v.stopping = true;
            v.envStep = -1.0f / kDeclickSamples;
        }
        if (! v.pausing && ! v.stopping && i >= pauseIdx)
        {
            v.pausing = true;
            v.envStep = -1.0f / kDeclickSamples;
        }
        if (live)
        {
            if (v.isLtc)
            {
                if (v.ltcRemaining == 0)
                {
                    done = true;
                    v.stopTime = std::min (v.stopTime, blockStart + i / sr);
                    break;
                }
                if (v.ltcRemaining > 0) --v.ltcRemaining;
                tmp[(size_t) i] = v.ltc.next() * v.env;
            }
            else
                for (int c = 0; c < inCh; ++c)
                {
                    const int dev = v.micInputs[(size_t) c];
                    const float y = (dev >= 0 && dev < currentNumInputs && currentInputs[dev] != nullptr) ? currentInputs[dev][i] : 0.0f;
                    tmp[(size_t) c * (size_t) stride + (size_t) i] = y * v.env;
                }
            if (v.envStep != 0.0f)
            {
                v.env += v.envStep;
                if (v.env >= 1.0f) { v.env = 1.0f; v.envStep = 0.0f; }
                if (v.env <= 0.0f)
                {
                    v.env = 0.0f;
                    v.envStep = 0.0f;
                    e = i + 1;
                    if (v.stopping) { done = true; break; }
                    if (v.pausing) { paused = true; break; }
                }
            }
            e = i + 1;
            continue;
        }
        if (v.program.finished())
        {
            done = true;
            v.stopTime = std::min (v.stopTime, blockStart + i / sr);
            break;
        }
        const double p = v.program.position() * v.fileRate;
        const int i1 = (int) std::floor (p);
        const float t = (float) (p - i1);
        const int i0 = std::max (i1 - 1, 0), i2 = std::min (i1 + 1, frames - 1), i3 = std::min (i1 + 2, frames - 1);
        const int j1 = std::clamp (i1, 0, frames - 1);
        double op, g;
        if (v.program.crossfadeAt (op, g))
        {
            const float ga = std::cos ((float) g * 1.5707963f), gb = std::sin ((float) g * 1.5707963f);
            for (int c = 0; c < inCh; ++c)
                tmp[(size_t) c * (size_t) stride + (size_t) i] = (readFrame (c, i0, j1, i2, i3, t) * ga + readOther (c, op) * gb) * v.env;
        }
        else
            for (int c = 0; c < inCh; ++c)
                tmp[(size_t) c * (size_t) stride + (size_t) i] = readFrame (c, i0, j1, i2, i3, t) * v.env;
        if (v.envStep != 0.0f)
        {
            v.env += v.envStep;
            if (v.env >= 1.0f) { v.env = 1.0f; v.envStep = 0.0f; }
            if (v.env <= 0.0f)
            {
                v.env = 0.0f;
                v.envStep = 0.0f;
                e = i + 1;
                if (v.stopping) { done = true; break; }
                if (v.pausing) { paused = true; break; }
            }
        }
        v.program.advance (step, [] (double, double) {});
        e = i + 1;
    }

    // Mischen: Dateikanal → Cue-Ausgang → Patch-Route → Gerätekanal
    const int n = e - s0;
    if (n > 0 && rtPatches != nullptr && v.patch < rtPatches->count)
    {
        const auto& patch = rtPatches->patches[(size_t) v.patch];
        const double t0 = blockStart + s0 / sr;
        const double t1 = blockStart + e / sr;
        const float main0 = gainOfDb (v.main.valueAt (t0)) * patch.master;
        const float main1 = gainOfDb (v.main.valueAt (t1)) * patch.master;
        const bool objects = v.numObjects > 0;
        if (objects)
        {
            v.objectMatrix (t0, patch.spkX.data(), patch.spkY.data(), v.objGain0);
            v.objectMatrix (t1, patch.spkX.data(), patch.spkY.data(), v.objGain1);
        }
        PatchFx* pfx = patchFx[(size_t) v.patch].load (std::memory_order_acquire);
        if (pfx != nullptr && (pfx->channels < v.cueOutputs || e > pfx->frames)) pfx = nullptr; // passt nicht (Umbau läuft)
        if (v.fx != nullptr || pfx != nullptr)
        {
            // Mit Effekten: erst die Cue-Ausgänge bilden, bearbeiten, dann über die Routen bzw. in den Patch-Bus
            std::array<float*, kMaxCueOutputs> bus {};
            for (int o = 0; o < v.cueOutputs; ++o)
            {
                bus[(size_t) o] = fxScratch.data() + (size_t) o * (size_t) maxBlock;
                juce::FloatVectorOperations::clear (bus[(size_t) o], n);
                const float out0 = gainOfDb (v.outs[(size_t) o].valueAt (t0)) * main0;
                const float out1 = gainOfDb (v.outs[(size_t) o].valueAt (t1)) * main1;
                for (int c = 0; c < inCh; ++c)
                {
                    const float g0 = (objects ? v.objGain0[(size_t) c][(size_t) o] : v.crosspointGain (c, o, t0)) * out0;
                    const float g1 = (objects ? v.objGain1[(size_t) c][(size_t) o] : v.crosspointGain (c, o, t1)) * out1;
                    if (g0 == 0.0f && g1 == 0.0f) continue;
                    const float* in = tmp + (size_t) c * (size_t) stride + (size_t) s0;
                    const float dg = (g1 - g0) / (float) n;
                    float g = g0;
                    for (int i = 0; i < n; ++i, g += dg) bus[(size_t) o][i] += in[i] * g;
                }
            }
            if (v.fx != nullptr)
            {
                for (auto& fp : v.fxParams)
                    if (fp.slot >= 0)
                        v.fx->setParameter (fp.slot, fp.index, (float) std::clamp (fp.value.valueAt (t1), 0.0, 1.0));
                v.fx->process (bus.data(), v.cueOutputs, n);
            }
            if (pfx != nullptr)
            {
                for (int o = 0; o < v.cueOutputs; ++o)
                    juce::FloatVectorOperations::add (pfx->channel (o) + s0, bus[(size_t) o], n);
                pfx->used = true;
            }
            else
            for (int r = 0; r < patch.numRoutes; ++r)
            {
                const auto& route = patch.routes[(size_t) r];
                if (route.device >= numOutputs || outputs[route.device] == nullptr || route.cueOutput >= v.cueOutputs) continue;
                juce::FloatVectorOperations::addWithMultiply (outputs[route.device] + s0, bus[(size_t) route.cueOutput], route.gain, n);
            }
        }
        else
        for (int r = 0; r < patch.numRoutes; ++r)
        {
            const auto& route = patch.routes[(size_t) r];
            if (route.device >= numOutputs || outputs[route.device] == nullptr || route.cueOutput >= v.cueOutputs)
                continue;
            const float out0 = gainOfDb (v.outs[(size_t) route.cueOutput].valueAt (t0));
            const float out1 = gainOfDb (v.outs[(size_t) route.cueOutput].valueAt (t1));
            float* dst = outputs[route.device] + s0;
            for (int c = 0; c < inCh; ++c)
            {
                const float x0 = objects ? v.objGain0[(size_t) c][(size_t) route.cueOutput] : v.crosspointGain (c, route.cueOutput, t0);
                const float x1 = objects ? v.objGain1[(size_t) c][(size_t) route.cueOutput] : v.crosspointGain (c, route.cueOutput, t1);
                const float g0 = x0 * out0 * main0 * route.gain;
                const float g1 = x1 * out1 * main1 * route.gain;
                if (g0 == 0.0f && g1 == 0.0f)
                    continue;
                const float* in = tmp + (size_t) c * (size_t) stride + (size_t) s0;
                if (g0 == g1)
                    juce::FloatVectorOperations::addWithMultiply (dst, in, g0, n);
                else
                {
                    const float dg = (g1 - g0) / (float) n;
                    float g = g0;
                    for (int i = 0; i < n; ++i, g += dg)
                        dst[i] += in[i] * g;
                }
            }
        }
    }

    if (v.streamed)
        streamPos[(size_t) v.index].store ((std::int64_t) (v.program.position() * v.fileRate), std::memory_order_relaxed);
    if (done)
        v.state = Voice::State::Done;
    else if (paused)
    {
        v.state = Voice::State::Paused;
        v.pausing = false;
        v.pauseTime = kInfinite;
    }
}
} // namespace avc::media
