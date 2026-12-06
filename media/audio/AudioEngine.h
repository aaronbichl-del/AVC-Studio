// AVC Studio – Audio-Engine: Stimmen, Matrix-Mixer, Patches, sampelgenaue Starts
//
// Steuerung vom Engine-Thread (ein Erzeuger), Verarbeitung im Audio-Thread.
// Zwischen beiden liegt eine sperrfreie Befehlswarteschlange; der Audio-Thread
// allokiert nie und sperrt nie.
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "AudioData.h"

#include <avc/Workspace.h>

#include <array>
#include <atomic>
#include <map>
#include <mutex>
#include <thread>
#include <optional>

namespace avc::media
{
class ExternalOutput;
constexpr int kMaxVoices = 128;
constexpr int kMaxFileChannels = 24;
constexpr int kMaxCueOutputs = 64;
constexpr int kMaxDeviceOutputs = 128;
constexpr int kMaxPatches = 32;
constexpr int kMaxRoutes = 512;
constexpr int kMaxCrosspointRamps = 32;

// Effektkette (z. B. VST3-Plugins), unabhängig von JUCEs Plugin-Hosting
class EffectProcessor
{
public:
    virtual ~EffectProcessor() = default;
    // außerhalb des Audio-Threads
    virtual void prepare (double sampleRate, int maxBlock, int numChannels) = 0;
    virtual void reset () {}
    // Audio-Thread: in place, ohne Allokation
    virtual void process (float* const* channels, int numChannels, int numSamples) = 0;
    // Audio-Thread: Parameter (normiert 0 … 1) eines Effekts; slot = Index in der Effektliste des Cues
    virtual void setParameter (int /*slot*/, int /*index*/, float /*value*/) {}
    virtual float getParameter (int /*slot*/, int /*index*/) const { return 0.0f; }
};

// Was eine Stimme zum Start braucht (aus Audio-Cue oder Tonspur eines Video-Cues)
struct VoiceSetup
{
    AudioDataPtr data;
    std::string patch;
    MediaTiming timing;
    double mainDb = 0.0;
    std::vector<double> outputDb;
    std::vector<Crosspoint> crosspoints; // leer = Standardrouting
    double trimDb = 0.0;
    bool preservePitch = false; // Rate ändert nur das Tempo (Time-Stretch)
    // Objekt-Audio: ersetzt die Matrix, wenn nicht leer
    std::vector<AudioObject> objects;
    double objectSpread = 0.0;
    // Cue-Effekte: bearbeiten die Cue-Ausgänge vor dem Patch (eine Kette je laufender Stimme)
    std::shared_ptr<EffectProcessor> effects;
};

// Live-Eingang (Mic-Cue)
struct MicSetup
{
    std::string patch;
    std::vector<int> inputs;             // Gerätekanäle
    double mainDb = 0.0;
    std::vector<double> outputDb;
    std::vector<Crosspoint> crosspoints; // leer = Eingang n → Ausgang n
};

// LTC-Generator (Timecode-Cue mit Ausgabe „LTC“)
struct LtcSetup
{
    std::string patch;
    int channel = 0;            // Cue-Ausgang
    double levelDb = -10.0;
    TimecodeFormat format = TimecodeFormat::Fps25;
    double startSeconds = 0.0;  // Timecode beim Start
    double duration = kInfinite;
};

class AudioEngine
{
public:
    AudioEngine();
    ~AudioEngine();

    // ---- Einrichtung (Engine-/Nachrichten-Thread)
    void prepare (double sampleRate, int maxBlockSize);
    void setPatches (const std::vector<AudioPatch>& patches);
    double sampleRate () const { return sr; }
    int maxBlockSize () const { return maxBlock; }

    // ---- Steuerung (Engine-Thread)
    bool start (InstanceId id, const VoiceSetup& setup, double atTime, double offset);
    bool startMic (InstanceId id, const MicSetup& setup, double atTime);
    bool startLtc (InstanceId id, const LtcSetup& setup, double atTime);
    // Effekte auf allen Geräteausgängen (z. B. Limiter, EQ der Anlage); nullptr = keine
    void setMasterEffects (std::shared_ptr<EffectProcessor> fx, int numChannels);
    // Effekte auf den Cue-Ausgängen eines Patches (Summe aller Cues dieses Patches); nullptr = keine
    void setPatchEffects (const std::string& patchId, std::shared_ptr<EffectProcessor> fx);
    // Patch auf ein weiteres Audiogerät ausgeben (Routen zeigen dann auf dessen Kanäle); nullptr = Hauptgerät
    void setPatchDevice (const std::string& patchId, std::shared_ptr<class ExternalOutput> sink);
    // nur ohne laufenden Audio-Thread: alle gehaltenen Effekte (Ausgänge und Stimmen) freigeben
    void releaseEffects ();
    void stop (InstanceId id, double atTime);
    void pause (InstanceId id, double atTime);
    void resume (InstanceId id, double atTime);
    void automate (InstanceId id, const ParamRamp& ramp);
    void devamp (InstanceId id, DevampMode mode, double atTime);
    void jumpToSlice (InstanceId id, int slice, bool relative, double atTime);
    void updateLevels (InstanceId id, const VoiceSetup& setup); // Live-Bearbeitung
    std::optional<double> finishedAt (InstanceId id);
    bool isPlaying (InstanceId id);
    void stopAllNow ();
    int activeVoiceCount () const { return activeCount.load(); }

    // ---- Verarbeitung (Audio-Thread)
    void process (float* const* outputs, int numOutputs, int numSamples, double blockStartTime)
    {
        process (nullptr, 0, outputs, numOutputs, numSamples, blockStartTime);
    }
    void process (const float* const* inputs, int numInputs, float* const* outputs, int numOutputs, int numSamples, double blockStartTime);

    // Pegelanzeige je Gerätekanal (linear, Spitzenwert seit letzter Abfrage)
    float takePeak (int channel);
    // Anzahl übersprungener Starts, weil keine Stimme frei war
    int droppedStarts () const { return dropped.load(); }

    struct Voice;
    struct RtPatches;
    struct Command;

private:
    void drainReturns ();
    void pushCommand (const Command& c);
    void applyCommand (const Command& c);
    void renderVoice (Voice& v, float* const* outputs, int numOutputs, int numSamples, double blockStart);
    const float* const* currentInputs = nullptr;
    int currentNumInputs = 0;
    void buildStaticMatrix (Voice& v, const VoiceSetup& s, int cueOutputs);
    int findVoice (InstanceId id) const;

    double sr = 48000.0;
    int maxBlock = 0;

    // Stimmen (fester Speicher)
    std::vector<std::unique_ptr<Voice>> voices;
    // Engine-Thread-Seite
    struct Slot
    {
        InstanceId id = 0;
        bool busy = false;
        AudioDataPtr data; // hält die Daten am Leben, solange die Stimme sie nutzt
        std::shared_ptr<EffectProcessor> fx;
    };
    std::vector<float> fxScratch; // Cue-Ausgänge einer Stimme mit Effekten
public:
    // Alle Ausgänge stumm (Backup in Bereitschaft); weich ein- und ausgeblendet, Cues laufen weiter
    std::atomic<bool> outputMuted { false };
private:
    float muteGain = 1.0f; // nur Audio-Thread
    std::atomic<EffectProcessor*> masterFx { nullptr };
    std::vector<std::shared_ptr<EffectProcessor>> masterKeep;
    // Patch-Effekte: Summenbus je Patch, nach den Effekten über die Routen verteilt
    struct PatchFx
    {
        std::shared_ptr<EffectProcessor> fx;
        std::shared_ptr<ExternalOutput> sink;
        std::vector<float> bus;   // channels × frames
        int channels = 0, frames = 0;
        bool used = false;        // Audio-Thread: im laufenden Block beschrieben
        float* channel (int c) { return bus.data() + (size_t) c * (size_t) frames; }
    };
    std::array<std::atomic<PatchFx*>, kMaxPatches> patchFx {};
    std::vector<std::shared_ptr<PatchFx>> patchKeep;
    struct PatchWant { std::shared_ptr<EffectProcessor> fx; std::shared_ptr<ExternalOutput> sink; };
    std::map<std::string, PatchWant> patchWant; // gewünschte Bearbeitung je Patch-Kennung (nie im Audio-Thread)
    std::mutex patchLock;                       // schützt patchWant und patchKeep (Bedien- und Geräte-Thread)
    void updatePatchHolder (const std::string& patchId, bool fxChanged);
    void renderPatchEffects (float* const* outputs, int numOutputs, int numSamples, float sinkGain = 1.0f);
    std::array<Slot, kMaxVoices> slots;
    std::map<InstanceId, double> finished;
    std::map<std::string, int> patchIndex;
    std::vector<int> patchOutputs;

    // Befehle Engine → Audio
    juce::AbstractFifo commandFifo { 8192 };
    std::vector<Command> commandBuffer;
    // Rückmeldungen Audio → Engine
    struct Return
    {
        int voice = -1;
        InstanceId id = 0;
        double finishTime = 0.0;
        RtPatches* oldPatches = nullptr;
    };
    juce::AbstractFifo returnFifo { 8192 };
    std::vector<Return> returnBuffer;

    // Audio-Thread-Seite
    std::array<int, kMaxVoices> active {};
    int numActive = 0;
    RtPatches* rtPatches = nullptr;
    std::vector<float> scratch; // kMaxFileChannels × maxBlock
    std::atomic<int> activeCount { 0 };
    std::atomic<int> dropped { 0 };
    std::array<std::atomic<float>, kMaxDeviceOutputs> peaks {};

    // Streaming langer Dateien: Vorauslesen auf einem eigenen Thread
    void prefetchLoop ();
    std::array<std::atomic<std::int64_t>, kMaxVoices> streamPos {};
    std::mutex prefetchLock;
    std::map<int, AudioDataPtr> prefetchList;
    std::atomic<bool> prefetchQuit { false };
    std::thread prefetchThread;
};
} // namespace avc::media
