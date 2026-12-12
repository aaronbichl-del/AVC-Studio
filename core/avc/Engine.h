// AVC Studio – Cue-Engine: GO, Playhead, Waits, Continue-Modi, Gruppen, Steuer-Cues
//
// Die Engine ist nicht threadsicher; die Anwendung ruft sie unter einer gemeinsamen
// Sperre auf (Engine-Thread mit ~2 ms Takt plus Bedienbefehle aus der Oberfläche).
// Alle Zeiten sind Sekunden auf der Engine-Uhr (in der App: Audio-Geräteuhr).
// Ereignisse werden mit Vorlauf (lookahead) an den Host gegeben, damit Audio sampelgenau startet.
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Workspace.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace avc
{
// Schnittstelle zu Audio- und Video-Wiedergabe
class MediaHost
{
public:
    virtual ~MediaHost() = default;

    // Leerer Text = Cue ist spielbereit; sonst Grund (z. B. „Datei fehlt“)
    virtual std::string brokenReason (const Cue&) { return {}; }
    // Medien vorladen, damit der Start ohne Verzögerung gelingt (offset = Sekunden in die Aktion)
    virtual void prepare (const Cue&, double /*offset*/) {}
    virtual void start (InstanceId, const Cue&, double atTime, double offset) = 0;
    // Sofort-Aktionen (Netzwerk, MIDI, Script) zum Zeitpunkt atTime ausführen
    virtual void fire (const Cue&, double /*atTime*/) {}
    // true, solange der zuletzt gestartete Ton noch auf seine Datei wartet (Start folgt später)
    virtual bool startDeferred (InstanceId) { return false; }
    virtual void stop (InstanceId, double atTime) = 0;
    virtual void pause (InstanceId, double atTime) = 0;
    virtual void resume (InstanceId, double atTime) = 0;
    virtual void automate (InstanceId, const ParamRamp&) = 0;
    virtual void devamp (InstanceId, DevampMode, double atTime) = 0;
    // Während der Wiedergabe zu einem Slice-Abschnitt springen (relative: +1 nächster, −1 vorheriger)
    virtual void jumpToSlice (InstanceId, int /*slice*/, bool /*relative*/, double /*atTime*/) {}
    // Live-Änderung der Cue-Einstellungen (Pegel, Geometrie …) während der Wiedergabe
    virtual void cueEdited (InstanceId, const Cue&) {}
    // Genaue Endzeit (Engine-Uhr), sobald die Wiedergabe von selbst geendet hat
    virtual std::optional<double> finishedAt (InstanceId) = 0;
};

enum class RunPhase { PreWait, Action, PostWait, Paused };

struct RunInfo
{
    InstanceId id = 0;
    InstanceId parent = 0;
    CueId cue;
    RunPhase phase = RunPhase::PreWait;
    double preWaitRemaining = 0.0;
    double actionElapsed = 0.0;
    double actionDuration = 0.0;  // kInfinite möglich
    double postWaitRemaining = 0.0;
    bool panicking = false;
};

enum class CueStatus { Idle, Loaded, PreWait, Running, Paused, Broken };

class Engine
{
public:
    Engine (Workspace& ws, MediaHost& host);

    void setLookahead (double seconds) { lookahead = seconds; }
    void setRandomSeed (unsigned seed);
    void setLogger (std::function<void (const std::string&)> fn) { logger = std::move (fn); }

    // ---- Bedienung
    void go (const CueId& listId, double now);
    void setPlayhead (const CueId& listId, const CueId& cueId);
    CueId playhead (const CueId& listId) const;
    void playheadNext (const CueId& listId);
    // Steht der Playhead auf einem ausgelassenen (deaktivierten) Cue, rückt er zum nächsten gespielten vor
    void skipDisarmedPlayhead (const CueId& listId);
    void playheadPrevious (const CueId& listId);

    void startCue (const CueId& id, double now);   // wie Start-Cue / Klick im Cart
    // ohne Auto-Continue/-Follow (Zustand nachziehen beim Proben ab hier)
    void startCueWithoutContinue (const CueId& id, double now);
    void stopCue (const CueId& id, double now);
    void pauseCue (const CueId& id, double now);
    void resumeCue (const CueId& id, double now);
    void loadCue (const CueId& id, double offset); // „Load to time“
    void resetCue (const CueId& id, double now);
    void devampCue (const CueId& id, DevampMode mode, double now);
    // Laufende Medien-Cues (auch in Gruppen) zu einem Slice springen lassen
    void jumpToSlice (const CueId& id, int slice, bool relative, double now);
    // Playlist: zum nächsten/vorherigen Titel springen
    void playlistStep (const CueId& groupId, int direction, double now);

    void stopAll (double now);
    void pauseAll (double now);
    void resumeAll (double now);
    void panic (double now);  // zweimal innerhalb der Panik-Zeit = sofort stoppen
    void panicCue (const CueId& id, double now);
    // „Fade-Aktion zurücknehmen“: setzt die Parameter, die der Fade-Cue ändert, beim laufenden Ziel
    // wieder auf die eigenen Werte des Ziel-Cues (über duration Sekunden)
    void revertFade (const CueId& fadeId, double now, double duration = 0.0);

    // ---- Takt
    void tick (double now);

    // ---- Abfragen für die Oberfläche
    std::vector<RunInfo> running (double now) const;
    CueStatus status (const Cue& cue, double now) const;
    bool isActive (const Cue& cue) const;  // läuft, pausiert oder wartet
    bool anyActive () const { return ! instances.empty(); }
    std::optional<double> loadedOffset (const CueId& id) const;
    CueId effectiveTarget (const Cue& c) const; // berücksichtigt Target-Cues

    // Nach strukturellen Änderungen am Workspace (Löschen, Rückgängig, Laden) aufrufen
    void rebind (double now);
    // Nach Änderung von Einstellungen eines laufenden Cues aufrufen (Pegel live nachführen)
    void cueEdited (const Cue& cue);
    // Laufzeit-Zustand vollständig verwerfen (neuer Workspace)
    void resetAll (double now);

private:
    struct Instance
    {
        InstanceId id = 0;
        CueId cueId;
        Cue* cue = nullptr;
        InstanceId parent = 0;
        double origin = 0.0;            // Engine-Zeit, die lokal 0 entspricht
        std::optional<double> pausedAt;
        double offset = 0.0;            // lokale Startposition (Load to time)
        bool actionStarted = false;
        bool actionDone = false;
        bool continueDone = false;
        bool endFromHost = false;       // Ende wird vom Host gemeldet (Endlosschleife, Devamp)
        double actionEnd = kInfinite;   // lokal
        bool panicking = false;
        double panicEnd = 0.0;
        bool fadeIn = false;
        bool deferred = false;           // Ton wartet noch auf die Datei
        double markersUpTo = 0.0;        // Sekunden der Aktion, bis zu denen das Marker-Programm gelaufen ist
        std::unique_ptr<PlaybackProgram> markerProgram; // Wiedergabeposition für die Cue-Marker
        std::vector<CueMarker> firedMarkers;            // jeder Marker löst je Start nur einmal aus
        double childEnd = -1e300;       // Gruppe: spätestes Ende eines Kindes (Engine-Zeit)            // Playlist-Crossfade: beim Aktionsstart einblenden
        bool media = false;
        bool didAction = false;         // Aktion tatsächlich ausgeführt (nicht kaputt/deaktiviert)
        // Playlist
        std::vector<CueId> order;
        int playlistIndex = -1;
        InstanceId playlistCurrent = 0;
        bool playlistAdvanced = false;
        // Fade mit „Ziel stoppen“
        std::vector<InstanceId> fadeVictims;
        std::vector<std::pair<InstanceId, ParamId>> fadeApplied;

        double local (double now) const { return (pausedAt ? *pausedAt : now) - origin; }
        double global (double localTime) const { return origin + localTime; }
    };

    Instance* startInstance (Cue& cue, double at, InstanceId parent, bool force = false);
    void beginAction (Instance& inst, double at);
    void fireContinue (Instance& inst, double at);
    void fireMarkers (size_t index, double horizon);
    void finishAction (Instance& inst, double at);
    void stopInstance (Instance& inst, double at);
    void pauseInstance (Instance& inst, double at);
    void resumeInstance (Instance& inst, double now);
    void panicInstance (Instance& inst, double now, double duration);
    void playlistStart (Instance& group, int index, double at, bool crossfadeIn);
    void stopTree (const Cue& cue, double at);
    void collectUnder (const Cue& cue, std::vector<Instance*>& out);
    void advancePlayhead (Cue& fired);
    void goList (Cue& list, double now);
    void applyFade (Instance& fadeInst, double at);
    void cleanup ();

    Instance* findInstance (InstanceId id);
    const Instance* findInstance (InstanceId id) const;
    bool hasLiveChildren (InstanceId id) const;
    Cue* resolve (const CueId& id) const { return ws.find (id); }
    void log (const std::string& msg) { if (logger) logger (msg); }

    Workspace& ws;
    MediaHost& host;
    double lookahead = 0.02;
    InstanceId nextId = 1;
    std::vector<std::unique_ptr<Instance>> instances;
    std::map<CueId, CueId> playheads;           // Liste → Cue
    std::map<CueId, double> loaded;             // Cue → Offset
    std::map<CueId, CueId> targetOverrides;     // Target-Cues
    std::map<CueId, std::set<CueId>> randomPlayed; // Start-Random-Gedächtnis
    double lastGo = -1e9;
    double lastPanic = -1e9;
    unsigned rngState = 0x1234567u;
    std::function<void (const std::string&)> logger;
    int depthGuard = 0;
    int startsThisTick = 0;
};
} // namespace avc
