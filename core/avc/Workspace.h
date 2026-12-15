// AVC Studio – Workspace: Cue-Listen, Einstellungen, Speichern/Laden
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "Access.h"

#include "Cue.h"
#include "Macro.h"
#include "Schedule.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace avc
{
struct PatchRoute
{
    int cueOutput = 0;
    int deviceOutput = 0;
    double db = 0.0;
};

// Lautsprecherposition für Objekt-Audio (Raum −1 … 1, y = 1 vorn)
struct SpeakerPos
{
    double x = 0.0, y = 0.0;
};

// Audio-Output-Patch: verteilt Cue-Ausgänge auf Kanäle des Audiogeräts
struct AudioPatch
{
    std::string id = makeId();
    std::string name = "Patch 1";
    int cueOutputs = 2;                   // Anzahl Cue-Ausgänge (Spalten der Cue-Matrix)
    std::vector<PatchRoute> routes;       // leer = Ausgang n → Gerätekanal n
    std::vector<std::string> outputNames; // Namen der Cue-Ausgänge
    double masterDb = 0.0;
    std::vector<SpeakerPos> speakers;     // je Cue-Ausgang; fehlend = Standardaufstellung
    std::vector<EffectSlot> effects;      // Effekte auf den Cue-Ausgängen des Patches (Summe aller Cues)
    std::string device;                   // weiteres Audiogerät („Typ: Name“); leer = Hauptgerät
};

struct StageOutput
{
    int displayIndex = 1;    // 0 = Hauptbildschirm, −1 = nur Vorschaufenster
    bool fullscreen = true;
    int x = 0, y = 0, width = 0, height = 0; // Ausschnitt der Stage (0 = ganze Stage)
    // Eckpunkt-Entzerrung: Lage der vier Ecken im Ausgabefenster (0 … 1; oben links, oben rechts, unten rechts, unten links)
    bool cornerPin = false;
    std::array<double, 8> corners { 0, 0, 1, 0, 1, 1, 0, 1 };
    // Weiche Kanten für überlappende Projektoren: Breite in Stage-Pixeln je Seite, Gamma der Projektoren
    int blendLeft = 0, blendRight = 0, blendTop = 0, blendBottom = 0;
    double blendGamma = 2.2;
    std::string mask;        // Maske (Bilddatei, Helligkeit = Durchlässigkeit); leer = keine
    bool operator== (const StageOutput&) const = default;
};

// Video-Stage: virtuelle Bühne mit fester Pixelgröße, ausgegeben auf Bildschirme
// Unsichtbare Stage nur für das Vorhören (Vorschau in der Seitenleiste, nie auf einer Ausgabe)
inline constexpr const char* kAuditionStageId = "__vorhoeren__";

struct VideoStage
{
    std::string id = makeId();
    std::string name = "Stage 1";
    int width = 1920, height = 1080;
    std::string ndiName;     // NDI-Ausgang der ganzen Stage (leer = aus)
    std::string spoutName;   // Spout-Ausgang der ganzen Stage (nur Windows; leer = aus)
    std::vector<StageOutput> outputs { StageOutput {} };
};

// Netzwerk-Ziel für Netzwerk-Cues
struct NetworkPatch
{
    std::string id = makeId();
    std::string name = "Netzwerk 1";
    std::string host = "127.0.0.1";
    int port = 53000;
    bool osc = true;            // false = reiner Text
    bool tcp = false;           // TCP statt UDP (OSC dann mit SLIP-Rahmung wie QLab)
    bool enabled = true;        // ausgeschaltet: Nachrichten an dieses Ziel werden verworfen
    bool avantis = false;       // A&H Avantis: Nachricht „/scene N“ wird als MIDI über TCP gesendet
    int midiChannel = 12;       // Basis-MIDI-Kanal des Pults (Avantis/dLive 1…12, SQ 1…16)
    int console = 0;            // 0 Avantis, 1 dLive (S3000/S7000 …), 2 SQ
};

// Scheinwerfer im Licht-Patch
struct Fixture
{
    std::string id = makeId();
    std::string name = "1";     // Kurzname, in der Befehlszeile verwendet (z. B. „1“, „Front“)
    int universe = 0;           // Art-Net-Universum (0-basiert) bzw. sACN-Universum − 1
    int address = 1;            // DMX-Startadresse 1–512
    std::vector<std::string> channels { "intensity" }; // Parameter je Kanal, z. B. intensity, red, green, blue
    std::string type;           // Gerätetyp aus der Licht-Bibliothek (nur Anzeige; die Kanäle zählen)
};

// Gerätetyp der Licht-Bibliothek: Name und Kanalbelegung
struct LightDefinition
{
    std::string name;
    std::vector<std::string> channels;
    bool operator== (const LightDefinition&) const = default;
};

// Licht-Gruppe: Name, in der Befehlszeile wie ein Scheinwerfer verwendbar („front @ 50“)
struct LightGroup
{
    std::string name;
    std::vector<std::string> members; // Namen der Scheinwerfer
    bool operator== (const LightGroup&) const = default;
};

struct LightSettings
{
    bool artnet = true;
    bool sacn = false;
    std::string artnetHost = "255.255.255.255"; // Broadcast oder Knoten-IP
    std::vector<Fixture> fixtures;
    std::vector<LightGroup> groups;
    std::vector<LightDefinition> definitions; // eigene Gerätetypen (zusätzlich zur eingebauten Bibliothek)
};

struct ControlSettings
{
    bool oscEnabled = true;
    int oscPort = 53000;        // wie QLab
    std::string midiInput;      // Name des MIDI-Eingangs (leer = alle)
    std::string midiOutput;     // Name des MIDI-Ausgangs
    bool mscReceive = true;
    int mscDeviceId = 0;
    bool timecodeChase = false;    // bei Sprung oder Start laufen Audio- und Video-Cues an der passenden Stelle mit
    bool timecodeFreewheel = false; // bleibt der Timecode aus, läuft die Zeit mit der Uhr weiter
    bool timecodeEnabled = false; // Timecode empfangen (MTC und LTC) und Auslöser auswerten
    int ltcInput = -1;            // Geräte-Eingang für LTC (0-basiert, -1 = aus)
    TimecodeFormat ltcFormat = TimecodeFormat::Fps25;
    // Show-Control-Broadcast per MSC (GO mit Cue-Nummer, ALL_OFF, RESET)
    bool mscBroadcast = false;
    int mscBroadcastDevice = 0x7F; // 127 = alle Geräte
    int mscBroadcastFormat = 0x10; // Befehlsformat (0x10 = Sound, 0x01 = Licht, 0x30 = Video …)
    // Fernbedienung im Browser (lokales Netz)
    bool remoteEnabled = false;
    int remotePort = 8080;
    std::vector<AccessCode> accessCodes; // weitere Zugangscodes mit Rolle (Ansehen, Steuern, Bearbeiten)
    std::string remotePin;         // leer = ohne Kennwort
    // Backup-Rechner: alle Bedienbefehle (GO mit Playhead, Stop, Pause …) per OSC spiegeln
    bool backupEnabled = false;
    std::string backupHost = "192.168.1.2";
    int backupPort = 53000;
    bool backupSync = true;        // Workspace bei jeder Änderung an den Backup-Rechner übertragen (TCP, OSC-Port + 1)
    bool backupReceive = false;    // dieser Rechner ist Backup: Workspace vom Hauptrechner übernehmen
    bool backupTakeover = true;    // Backup: Ton und Licht stumm, solange der Hauptrechner Lebenszeichen sendet; bei Ausfall freigeben
    double backupTimeout = 1.5;    // Sekunden ohne Lebenszeichen bis zur Übernahme
    // Backup-Rolle gehört zum Rechner, nicht zum übertragenen Workspace
    void keepBackupRole (const ControlSettings& local)
    {
        backupEnabled = local.backupEnabled; backupHost = local.backupHost; backupPort = local.backupPort;
        backupSync = local.backupSync; backupReceive = local.backupReceive;
        backupTakeover = local.backupTakeover; backupTimeout = local.backupTimeout;
    }
};

// Kennwortschutz (wie QLab-Passcodes): Show-Modus verlassen, Bearbeiten und Einstellungen nur mit Kennwort
struct LockSettings
{
    std::string passcodeHash;     // leer = kein Schutz
    bool protectSettings = true;  // Einstellungen nur mit Kennwort
    bool isLocked () const { return ! passcodeHash.empty(); }
};

constexpr size_t kMaxMemoColumns = 6; // Memo-Spalten vor der Cue-Nummer

// sichtbare Spalten der Cue-Liste (Rechtsklick auf die Kopfzeile)
struct ListColumns
{
    bool target = true, preWait = true, action = true, postWait = true, notes = false;
};

struct WorkspaceSettings
{
    ListColumns columns;
    std::vector<std::string> memoColumns;   // Titel der Memo-Spalten vor der Cue-Nummer (0–6)
    std::vector<ScheduleEntry> schedule;    // Spielplan: automatische Showstarts
    int scheduleWarnMinutes = 5;            // Vorwarnung vor automatischen Starts (0 = aus)
    std::vector<Macro> macros;              // Macros: welche Cues an einem Tag gespielt/ausgelassen werden
    bool startSimple = false; // beim Öffnen die einfache Bedienoberfläche zeigen (Play/Pause/Stop für Laien)
    std::map<CueType, std::string> cueTemplates; // Vorlage je Cue-Typ (ein Cue im Format „avc-studio-cues“)
    LockSettings lock;
    std::vector<EffectSlot> masterEffects; // Effekte auf allen Geräteausgängen
    std::vector<AudioPatch> patches;
    std::vector<VideoStage> stages;
    std::string auditionPatch;      // leer = kein Vorhören
    std::string talkbackPatch;      // Ansagen (Cue → „Ansage“) über diesen Patch, sobald der Cue Standby wird; leer = aus
    double panicDuration = 1.0;     // Sekunden
    double defaultFadeDuration = 5.0;
    double minimumGoInterval = 0.0; // Schutz gegen Doppel-GO (Sekunden)
    std::string audioDeviceType;    // z. B. "ASIO", "Windows Audio"
    std::string audioDeviceName;
    double sampleRate = 48000.0;
    int bufferSize = 256;
    int deviceOutputs = 2;          // Anzahl genutzter Gerätekanäle (Anzeige, Patch-Editor)
    int deviceInputs = 0;           // Anzahl genutzter Eingänge (Mic-Cues)
    std::vector<NetworkPatch> networkPatches;
    LightSettings light;
    ControlSettings control;
};

// Probennotiz: während der Probe per Taste am laufenden Cue festgehalten, später abgearbeitet
struct RehearsalNote
{
    std::string id = makeId();
    std::string cue;          // Cue-Kennung (leer = allgemein)
    std::string cueLabel;     // Nummer und Name beim Notieren (falls der Cue später gelöscht wird)
    std::string time;         // „TT.MM.JJJJ HH:MM“
    std::string text;
    bool done = false;
};

class Workspace
{
public:
    Workspace ();
    explicit Workspace (bool withDefaults);

    std::vector<std::unique_ptr<Cue>> lists; // CueList- und CueCart-Cues
    WorkspaceSettings settings;
    std::vector<RehearsalNote> rehearsalNotes;
    std::string filePath;                    // leer = noch nicht gespeichert

    Cue* find (const CueId& id) const;
    Cue* findByNumber (const std::string& number) const;
    Cue* listOf (const Cue* c) const;        // oberste Liste, in der c liegt
    void forEach (const std::function<void (Cue&)>& fn) const;

    bool isNumberUsed (const std::string& number, const Cue* except = nullptr) const;
    std::string nextNumber (const Cue* after) const;

    const AudioPatch* findPatch (const std::string& id) const;
    const VideoStage* findStage (const std::string& id) const;
    const NetworkPatch* findNetworkPatch (const std::string& id) const;
    const Fixture* findFixture (const std::string& idOrName) const;

    Cue* addList (CueType type = CueType::CueList);

    // Cue-Vorlagen: neuer Cue mit den Werten der Vorlage (neue Kennung, ohne Nummer und Kinder)
    std::unique_ptr<Cue> makeFromTemplate (CueType type) const;
    void setTemplate (const Cue& c);
    bool hasTemplate (CueType type) const { return settings.cueTemplates.count (type) != 0; }

    // Kennwortschutz
    static std::string hashPasscode (const std::string& code);
    bool checkPasscode (const std::string& code) const;

    // JSON (UTF-8). Medienpfade werden relativ zum Workspace-Ordner gespeichert, wenn möglich.
    std::string toJson (bool pretty = true) const;
    bool fromJson (const std::string& json, std::string& error);
    bool fromJsonImpl (const std::string& json, std::string& error); // ohne Absicherung gegen Ausnahmen; nur fromJson ruft sie

    // Nur die Cue-Daten (für Rückgängig, Zwischenablage)
    std::string cuesToJson (const std::vector<const Cue*>& cues) const;
    std::vector<std::unique_ptr<Cue>> cuesFromJson (const std::string& json, bool newIds) const;

    bool save (const std::string& path, std::string& error);
    /** Schreibt fertigen Text atomar (temporäre Datei, .bak, Umbenennen) – ohne Zugriff auf den Workspace, daher auch ohne Sperre aufrufbar. */
    static bool writeFile (const std::string& path, const std::string& text, std::string& error);
    bool load (const std::string& path, std::string& error);

    std::string resolvePath (const std::string& stored) const;  // relativ → absolut
    std::string storePath (const std::string& absolute) const;  // absolut → relativ, wenn im Workspace-Ordner

    static std::string formatNumber (double v);
};
} // namespace avc
