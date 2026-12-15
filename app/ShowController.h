// AVC Studio – zentrale Steuerung: Workspace, Engines, Audiogerät, Dateien, Rückgängig
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "AsyncWriter.h"
#include <avc/Stability.h>

#include "AppHost.h"
#include "StageRenderer.h"

#include "light/DmxEngine.h"

#include "audio/EngineClock.h"

#include <avc/SessionState.h>
#include <avc/UndoStack.h>

#include <juce_audio_devices/juce_audio_devices.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <deque>
#include <mutex>
#include <optional>
#include <set>

namespace avc::app
{
class ExtraAudioDevices;
class WorkspaceSender;
class WorkspaceReceiver;
class ShowControl;

class PluginLibrary;

class ShowController : public juce::ChangeBroadcaster,
                       private juce::AudioIODeviceCallback,
                       private juce::Timer,
                       private juce::ChangeListener,
                       private juce::AsyncUpdater
{
public:
    enum class BackupState { Off, WaitingForPrimary, Standby, Active }; // Rolle als Backup-Rechner
    ShowController();
    ~ShowController() override;

    // Gemeinsame Sperre für Workspace und Engine (Oberfläche und Engine-Thread)
    std::recursive_mutex& modelLock () { return lock; }
    using Guard = std::lock_guard<std::recursive_mutex>;

    Workspace& workspace () { return ws; }
    Engine& engine () { return *cueEngine; }
    AppHost& host () { return *appHost; }
    media::EngineClock& clock () { return engineClock; }
    media::AudioEngine& audio () { return audioEngine; }
    media::AudioFileCache& files () { return fileCache; }
    media::VideoEngine& video () { return videoEngine; }
    media::StageManager& stages () { return *stageManager; }
    media::DmxEngine& dmx () { return dmxEngine; }
    media::DmxEngine& previewDmx () { return previewDmxEngine; }
    // Läuft gerade ein Vorhören von Video/Text/Kamera bzw. Licht? (für die Vorschau-Ansichten)
    bool videoAuditionActive () const { return auditionId != 0 && auditionKind == CueType::Video; }
    bool lightAuditionActive () const { return auditionId != 0 && auditionKind == CueType::Light; }
    ShowControl& control () { return *showControl; }
    PluginLibrary& plugins () { return *pluginLibrary; }
    // Effektketten (Cue-Effekte und Geräteausgänge) neu aufbauen – asynchron im Nachrichtenthread
    void requestEffectRefresh () { triggerAsyncUpdate(); }
    // Kette für den Plugin-Editor: Cue-Effekte (cue) bzw. Ausgangs-Effekte (leere Kennung)
    // Kette für den Effekt-Editor: Cue-Kennung, leer = Ausgangs-Effekte, patchEffectsKey (id) = Patch-Effekte
    std::shared_ptr<class PluginChain> editorChain (const CueId& cue);
    static CueId patchEffectsKey (const std::string& patchId) { return "patch:" + patchId; }
    // Zusatzgeräte (Audio-Patch auf ein weiteres Gerät)
    ExtraAudioDevices& extraAudio () { return *extraDevices; }
    void updateExtraDevices (bool rebuild);
    // Netzwerk-Ziel (Name oder Kennung) ein-/ausschalten; nur Message-Thread. false, wenn es das Ziel nicht gibt
    bool setNetworkPatchEnabled (const std::string& nameOrId, bool enabled);
    juce::AudioDeviceManager& devices () { return deviceManager; }
    double now () const { return engineClock.now(); }

    // ---- Bearbeiten (Nachrichten-Thread). label erscheint bei „Rückgängig“.
    // Mehrere gleichartige Änderungen kurz hintereinander werden zu einem Schritt zusammengefasst.
    void edit (const juce::String& label, const std::function<void (Workspace&)>& fn, const void* mergeKey = nullptr);
    bool undo ();
    bool redo ();
    juce::String undoLabel () const;
    juce::String redoLabel () const;
    bool isDirty () const { return dirty; }

    // ---- Dateien
    void newWorkspace ();
    bool open (const juce::File& f, juce::String& error, bool asTemplate = false); // Vorlage: als „Unbenannt“ öffnen
    // Workspace-Vorlagen (im Benutzerordner „AVC Studio/Vorlagen“)
    static juce::File templateFolder ();
    bool saveTemplate (const juce::String& name, juce::String& error);
    bool save (juce::String& error);
    bool saveAs (const juce::File& f, juce::String& error);
    juce::File currentFile () const;
    juce::File autosaveFile () const;
    juce::String title () const;

    // ---- Bedienung
    void go (const CueId& listId);
    // Macro anwenden (rückgängig machbar): legt fest, welche Cues gespielt bzw. ausgelassen werden
    bool applyMacro (const std::string& macroId);
    CueId mainListId () const;

    // ---- Spielplan: Vorwarnung vor automatischen Starts
    struct UpcomingShow
    {
        std::string entryId, name, macro, macroName;
        DayKey day = 0;           // Tag des Starts
        double time = 0.0;        // Uhrzeit des Starts (Sekunden ab Mitternacht)
        double secondsLeft = 0.0; // Restzeit bis zum Start
        bool skipped = false;     // „Heute nicht starten“ gewählt
    };
    // Frühester Start innerhalb der Vorwarnzeit (Einstellung im Spielplan); leer, wenn keiner ansteht
    std::optional<UpcomingShow> upcomingShow ();
    // Einen einzelnen Start absagen bzw. wieder einschalten (gilt nur für diesen Tag)
    void setStartSkipped (const std::string& entryId, DayKey day, bool skipped);

    // ---- Sitzung: wird laufend gesichert; nach einem Absturz geht die Show an der letzten Stelle weiter
    bool trackSession = true;
    SessionState captureSession ();
    void applySession (const SessionState& s); // Playheads und abgesagte Starts wiederherstellen
    static void refreshLightLevels (Workspace& w);            // erste Cue-Liste (für OSC/MIDI-GO)
    void panicCue (const CueId& id);
    void panic ();
    void stopAll ();
    void pauseAll ();
    void resumeAll ();
    void startCue (const CueId& id);
    void stopCue (const CueId& id);
    // Proben ab hier: alles stoppen, Zustand bis vor den Cue herstellen (Licht, Loops, Fades), Playhead auf den Cue
    void rehearseFrom (const CueId& id);
    void pauseOrResumeCue (const CueId& id);
    // laufenden Cue zu einem Slice springen lassen (relative: +1 nächster, −1 vorheriger; sonst Index ab 0)
    void jumpToSlice (const CueId& id, int slice, bool relative);
    void loadCue (const CueId& id, double time);
    void audition (const CueId& id);
    void revertFade (const CueId& fadeId);

    // ---- Cue-Folge aufnehmen: manuelle Starts (GO, Start) mit Zeitpunkt mitschreiben
    struct RecordedStart
    {
        CueId cue;
        double time = 0.0;
    };
    void startRecording ();
    std::vector<RecordedStart> stopRecording ();
    bool isRecording () const { return recording; }
    void stopAudition ();

    // ---- Einstellungen
    void applyAudioDevice ();      // Gerät aus den Workspace-Einstellungen öffnen
    // Name des ausgefallenen Audiogeräts (leer = alles in Ordnung)
    void setChoosingDevice (bool on) { choosingDevice = on; }
    juce::String lostDevice () const { return deviceWatch.lost() ? juce::String::fromUTF8 (deviceWatch.name().c_str()) : juce::String(); }
    std::function<void (const juce::String&)> onDeviceLost; // Oberfläche: Warnung zeigen
    void storeAudioDevice ();      // aktuelles Gerät in die Workspace-Einstellungen übernehmen
    void applyPatchesAndStages (bool onlyChanged = false); // nach Änderung von Patches/Stages; true: nur geänderte Teile
    void addMediaFiles (const juce::StringArray& paths, Cue* insertAfter, Cue* list);

    bool showMode = false;         // Show-Modus: Bearbeiten gesperrt

    // ---- Backup-Übernahme: Hauptrechner sendet Lebenszeichen; der Backup hält Ton und Licht stumm,
    // bis sie ausbleiben, dann übernimmt er (bleibt aktiv, bis man ihn zurück in Bereitschaft setzt)
    BackupState backupState () const { return backupStateValue.load(); }
    void backupHeartbeat ();          // Lebenszeichen empfangen (OSC /avc/heartbeat)
    void backupBackToStandby ();      // nach einer Übernahme: wieder stumm mitlaufen
    // Oberfläche: Auswahl und neue Cues auf Wunsch von außen (OSC /select, /new); selectedCueId pflegt die Oberfläche
    std::function<void (CueType)> onNewCueRequest;
    std::function<void (const CueId&)> onSelectRequest;
    CueId selectedCueId;
    std::function<void()> onBackupTakeover; // Oberfläche: Warnung zeigen

    // ---- Protokoll (Statusfenster)
    struct LogLine
    {
        juce::Time time;
        juce::String text;
    };
    std::vector<LogLine> logLines () const;
    void log (const juce::String& text);

    // ---- Show-Protokoll: jeder Bedienbefehl mit Uhrzeit und Quelle, laufend als CSV gesichert
    // (Ordner „Show-Protokolle“ neben dem Workspace, eine Datei je Tag) – für die Abendmeldung
    struct SourceScope // Quelle der folgenden Befehle im aktuellen Thread („OSC“, „MIDI“, „Fernbedienung“ …)
    {
        explicit SourceScope (const char* s) : prev (currentSource) { currentSource = s; }
        ~SourceScope () { currentSource = prev; }
        const char* prev;
    };
    static thread_local const char* currentSource;
    juce::File showLogFolder () const;
    juce::File showLogFile () const;
    void showEvent (const juce::String& what, const CueId& cue, const juce::String& error = {});

    double cpuLoad () const { return deviceManager.getCpuUsage(); }

private:
    void audioDeviceIOCallbackWithContext (const float* const* inputs, int numInputs, float* const* outputs, int numOutputs,
                                           int numSamples, const juce::AudioIODeviceCallbackContext&) override;
    void audioDeviceAboutToStart (juce::AudioIODevice*) override;
    void audioDeviceStopped () override;
    void timerCallback () override;

    void afterWorkspaceReplaced (bool loaded = false); // loaded: anderer Workspace geöffnet bzw. neu
    void handleAsyncUpdate () override { refreshEffects(); }
    void refreshEffects ();
    void engineTick ();
    void markDirty ();

    mutable std::recursive_mutex lock;
    Workspace ws;
    media::EngineClock engineClock;
    media::AudioFileCache fileCache;
    media::AudioEngine audioEngine;
    media::VideoEngine videoEngine { &engineClock };
    media::DmxEngine dmxEngine { &engineClock };
    media::DmxEngine previewDmxEngine { &engineClock, false }; // Licht-Vorhören: rechnet nur, sendet nichts
    std::unique_ptr<AppHost> appHost;
    std::unique_ptr<Engine> cueEngine;
    std::unique_ptr<media::StageManager> stageManager;
    std::unique_ptr<ShowControl> showControl;
    std::unique_ptr<PluginLibrary> pluginLibrary;
    std::shared_ptr<PluginChain> masterChain;
    std::map<std::string, std::shared_ptr<PluginChain>> patchChains; // Effekte je Patch
    std::unique_ptr<ExtraAudioDevices> extraDevices;
    // Workspace-Abgleich mit dem Backup-Rechner
    std::unique_ptr<WorkspaceSender> syncSender;
    std::unique_ptr<WorkspaceReceiver> syncReceiver;
    std::uint64_t changeCounter = 1, syncedCounter = 0;
    juce::uint32 lastChangeMs = 0;
    void configureSync ();
    void publishSync ();
    std::shared_ptr<bool> alive = std::make_shared<bool> (true); // für Rückrufe aus Empfangsthreads
    // Talkback-Ansagen beim Standby-Wechsel
    CueId lastStandby;
    bool standbySeen = false;
    std::mutex speechLock;
    std::map<std::string, media::AudioDataPtr> speechCache;
    void checkAnnouncements ();
    void playAnnouncement (media::AudioDataPtr data);
    std::atomic<BackupState> backupStateValue { BackupState::Off };
    std::atomic<juce::uint32> lastHeartbeatMs { 0 };
    juce::uint32 lastHeartbeatSentMs = 0;
    void updateBackupState ();

    // Vom Hauptrechner übertragenen Workspace übernehmen, ohne laufende Cues anzuhalten
    bool applyRemoteWorkspace (const std::string& json, juce::String& error);
    void mirror (const juce::String& oscText);           // Backup-Rechner spiegeln
    void mirrorCue (const CueId& id, const char* action);
    std::array<std::string, 5> appliedSettings; // zuletzt eingerichtet: Audio, Video, Licht, Netzwerk, Sonstiges                  // Zusatzgeräte je Patch
    juce::AudioDeviceManager deviceManager;
    DeviceWatch deviceWatch;
    bool choosingDevice = false;
    juce::uint32 lastReopen = 0;
    std::atomic<juce::uint32> lastCallbackMs { 0 }; // steht er still, ist das Gerät weg (ASIO meldet das nicht immer)
    std::atomic<juce::uint32> lastUiMs { 0 };                    // Oberfläche lebt (sonst kein Lebenszeichen an den Backup)
    void watchDevice ();
    void changeListenerCallback (juce::ChangeBroadcaster*) override { watchDevice(); }
    UndoStack undoStack;

    // Engine-Takt (eigener Thread, 2 ms)
    class TickThread;
    std::unique_ptr<TickThread> tickThread;
    // Ersatz-Audiotakt, solange kein Gerät läuft
    class NullAudioThread;
    std::unique_ptr<NullAudioThread> nullAudio;
    std::mutex processLock;
    std::atomic<bool> deviceActive { false };
    double deviceRate = 48000.0;

    bool dirty = false;
    std::uint64_t editCount = 0; // zählt Änderungen, damit Speichern nur den gespeicherten Stand als sauber markiert
    juce::String lastEditLabel;
    const void* lastMergeKey = nullptr;
    juce::uint32 lastEditTime = 0;
    juce::uint32 lastAutosave = 0;
    InstanceId auditionId = 0;
    CueType auditionKind = CueType::Audio;
    bool recording = false;
    std::vector<RecordedStart> recorded;
    double lastWallClock = -1.0;
    void checkWallClock ();
    std::set<std::pair<std::string, DayKey>> skippedStarts; // abgesagte Starts (Eintrag, Tag); nur unter lock
    SessionState lastSession;
    juce::uint32 lastSessionWrite = 0, lastCrashContext = 0;
    void updateSession ();

    mutable std::mutex logLock;
    std::deque<LogLine> logs;
    std::unique_ptr<juce::FileLogger> fileLogger;
    std::unique_ptr<AsyncWriter> writer = std::make_unique<AsyncWriter>(); // Protokolle im Hintergrund
};
} // namespace avc::app
