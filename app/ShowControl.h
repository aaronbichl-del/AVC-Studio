// AVC Studio – Show Control: OSC (QLab-kompatibel), MIDI/MSC, Timecode (MTC), Netzwerk- und Script-Cues
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <avc/Timecode.h>
#include <avc/Workspace.h>

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_osc/juce_osc.h>

#include <atomic>
#include <map>
#include <mutex>
#include <optional>

namespace avc::media { class EngineClock; }

namespace avc::app
{
class ShowController;

// Zeitangabe in Timecode-Rahmen
struct Timecode
{
    int hours = 0, minutes = 0, seconds = 0, frames = 0;
    static double fps (TimecodeFormat f);
    static Timecode fromSeconds (double s, TimecodeFormat f);
    double toSeconds (TimecodeFormat f) const;
    juce::String toString () const;
};

// Bausteine, die sich ohne Geräte prüfen lassen
namespace showcontrol
{
    // MIDI-Nachricht(en) für einen MIDI-Cue
    std::vector<juce::MidiMessage> buildMidi (const MidiParams& p, juce::String& error);
    // MIDI-Auslöser eines Cues prüfen („note 1 60“, „cc 1 20 127“, „pc 1 5“)
    bool matchesTrigger (const std::string& trigger, const juce::MidiMessage& m);
    // MTC-Viertelbild k (0–7) für eine Zeit
    juce::MidiMessage quarterFrame (int piece, const Timecode& tc, TimecodeFormat f);
    // MSC-Befehl auslesen (GO/STOP/…); liefert false, wenn keine MSC-Nachricht
    struct Msc
    {
        int device = 0, format = 0, command = 0;
        juce::String cue, list;
    };
    bool parseMsc (const juce::MidiMessage& m, Msc& out);
}

class OscServer;
class RemoteServer;
class NetworkSender;

// Übersteuerungen (wie QLab „Override Controls“): true = ausgesetzt, Ein- und Ausgang
struct Overrides
{
    std::atomic<bool> midiVoice { false }, msc { false }, sysex { false }, networkExternal { false }, networkLocal { false },
        timecode { false }, dmx { false };
    bool any () const
    {
        return midiVoice || msc || sysex || networkExternal || networkLocal || timecode || dmx;
    }
};

class ShowControl : private juce::MidiInputCallback, private juce::Timer
{
public:
    ShowControl (ShowController& controller, const media::EngineClock& clock);
    ~ShowControl() override;

    // Einstellungen übernehmen (OSC-Port, MIDI-Geräte, Netzwerk-Patches)
    void configure (const WorkspaceSettings& settings, bool devices = true); // devices false: nur Netzwerk-Ziele

    // ---- vom Engine-Thread
    std::string brokenReason (const Cue& c) const;
    void fire (const Cue& c, double atTime);                 // Netzwerk, MIDI, Script
    void startTimecode (InstanceId id, const Cue& c, double atTime, double offset);
    void stopTimecode (InstanceId id, double atTime);
    void pauseTimecode (InstanceId id, double atTime);
    void resumeTimecode (InstanceId id, double atTime);
    std::optional<double> timecodeFinishedAt (InstanceId id);
    // MIDI-Datei-Cues
    void startMidiFile (InstanceId id, const Cue& c, double atTime, double offset);
    void stopMidiFile (InstanceId id, double atTime);
    void pauseMidiFile (InstanceId id, double atTime);
    void resumeMidiFile (InstanceId id, double atTime);
    std::optional<double> midiFileFinishedAt (InstanceId id);
    // Netzwerk- und MIDI-Cues mit Fade (Wert über Zeit)
    void startValueFade (InstanceId id, const Cue& c, double atTime, double offset);
    // Backup-Rechner: Bedienbefehl als OSC spiegeln (nur wenn eingeschaltet)
    void mirror (const std::string& oscText);
    void stopValueFade (InstanceId id, double atTime);
    void pauseValueFade (InstanceId id, double atTime);
    void resumeValueFade (InstanceId id, double atTime);
    std::optional<double> valueFadeFinishedAt (InstanceId id);
    // MIDI-Datei lesen: Ereignisse (Sekunden, sortiert, ohne Meta-Ereignisse) und Länge
    using MidiEvents = std::vector<std::pair<double, juce::MidiMessage>>;
    static bool loadMidiFile (const std::string& path, MidiEvents& events, double& duration, std::string& error);

    // ---- vom Audio-Thread: LTC am gewählten Eingang erkennen (ohne Sperren, ohne Allokation)
    void processAudioInput (const float* const* inputs, int numInputs, int numSamples, double sampleRate);

    // Übersteuerungen (Fenster „Übersteuerungen“)
    Overrides overrides;
    bool networkSuspended (const juce::String& host) const;

    // Show-Control-Broadcast per MSC (vom Nachrichtenthread)
    void broadcastGo (const std::string& cueNumber);
    void broadcastAllOff ();
    void broadcastReset ();

    // Nachrichtenthread, ~4×/s: OSC-Updates an /listen-Clients
    void tick ();

    // Anzeige
    int oscListeners () const;
    juce::StringArray remoteAddresses () const;
    void testSend (const std::string& patchId, const std::string& text) { sendNetwork (patchId, text); } // Hardware-Test
    juce::String remoteAddress () const;   // leer = Fernbedienung aus
    struct TimecodeStatus
    {
        juce::String value, source, format;   // source: „MTC“ oder „LTC“
        double secondsSinceLast = -1.0;      // < 0 = noch nie empfangen
        bool enabled = false;
    };
    TimecodeStatus timecodeStatus () const;
    juce::String lastIncoming () const;
    juce::String receivedTimecode () const;
    // MIDI lernen: solange gesetzt, gehen Note-an, Controller und Programmwechsel hierhin statt an die Cue-Auslöser
    // (Nachrichten-Thread)
    std::function<void (const juce::MidiMessage&)> midiLearn;
    static juce::StringArray midiInputNames ();
    static juce::StringArray midiOutputNames ();

private:
    void handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage&) override;
    void handleMidiOnMessageThread (const juce::MidiMessage&);
    void handleTimecode (double seconds);
    void pollLtc ();
    void runScript (const std::string& code, const std::string& cueName);
    void sendMidi (const juce::MidiMessage& m);
    bool midiSuspended (const juce::MidiMessage& m) const;
    void noteIncoming (const juce::String& text);
    void sendNetwork (const std::string& patchId, const std::string& text); // beachtet die Übersteuerungen

    class TimecodeThread;

    ShowController& controller;
    const media::EngineClock& clock;
    std::unique_ptr<OscServer> oscServer;
    std::unique_ptr<RemoteServer> remoteServer;
    int oscPort = 0;
    juce::String timecodeSource;
    juce::uint32 lastTimecodeMs = 0;
    std::unique_ptr<NetworkSender> net;
    std::unique_ptr<NetworkSender> backupNet; // eigener Thread: ein hängendes Ziel verzögert kein Lebenszeichen
    void configureNetwork (const WorkspaceSettings& settings);
    static constexpr const char* kBackupPatch = "__backup";
    std::atomic<bool> backupOn { false };
    std::vector<NetworkPatch> networkPatches;
    std::vector<std::unique_ptr<juce::MidiInput>> midiInputs;
    std::unique_ptr<juce::MidiOutput> midiOut;
    mutable std::mutex lock;
    ControlSettings settings;
    juce::String incoming;
    // MTC-Empfang
    int mtcPieces[8] {};
    int mtcMask = 0;
    TimecodeFormat mtcFormat = TimecodeFormat::Fps25;
    double lastTimecode = -1.0;
    bool freewheeling = false;       // Zeit läuft ohne Eingang weiter
    double freewheelBase = 0.0;      // Timecode beim Ausfall
    juce::uint32 freewheelStartMs = 0;
    void timerCallback() override;
    void fireTimecodeRange (double prev, double now);
    void chaseTimecode (double now, bool stopRunning);
    // LTC-Empfang (Audio-Thread schreibt, Timecode-Thread liest)
    std::atomic<int> ltcChannel { -1 };
    std::atomic<int> ltcFormat { (int) TimecodeFormat::Fps25 };
    LtcDecoder ltcDecoder;
    double ltcRate = 0.0;
    std::atomic<double> ltcSeconds { -1.0 };
    std::atomic<std::uint32_t> ltcCount { 0 };
    std::uint32_t ltcHandled = 0;
    std::unique_ptr<TimecodeThread> tcThread;
};
} // namespace avc::app
