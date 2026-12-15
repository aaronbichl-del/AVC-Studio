// AVC Studio – Cue-Datenmodell
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Timing.h"
#include "Types.h"

#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace avc
{
struct Color
{
    std::uint8_t r = 0, g = 0, b = 0, a = 0; // a = 0: keine Farbe
    bool isSet () const { return a != 0; }
    bool operator== (const Color& o) const { return r == o.r && g == o.g && b == o.b && a == o.a; }
};

// Matrixpunkt: Dateikanal → Cue-Ausgang
struct Crosspoint
{
    int input = 0;
    int output = 0;
    double db = 0.0;
};

// Objekt-Audio: eine Klangquelle im Raum (x, y in −1 … 1; y = 1 vorn), gespeist aus Dateikanälen
struct AudioObject
{
    std::string name;
    double x = 0.0, y = 0.0;
    std::vector<int> channels; // Dateikanäle (0-basiert)
};

// Ein Effekt-Plugin (VST3) mit gespeichertem Zustand
struct EffectSlot
{
    std::string plugin;   // Kennung des Plugins (JUCE PluginDescription::createIdentifierString)
    std::string name;
    std::string state;    // Base64
    bool bypass = false;
    bool operator== (const EffectSlot& o) const { return plugin == o.plugin && state == o.state && bypass == o.bypass && name == o.name; }
};

struct AudioParams
{
    std::string file;          // Pfad (absolut im Speicher, relativ in der Datei)
    std::string patch;         // Kennung des Audio-Output-Patches
    MediaTiming timing;
    double mainDb = 0.0;
    std::vector<double> outputDb;       // Pegel je Cue-Ausgang (fehlend = 0 dB)
    std::vector<Crosspoint> crosspoints; // leer = Standardrouting (Kanal n → Ausgang n, Mono auf 1+2)
    double trimDb = 0.0;
    bool preservePitch = false;
    // Objekt-Audio statt Matrix: Pegel je Ausgang aus Objekt- und Lautsprecherpositionen
    bool objectAudio = false;
    std::vector<AudioObject> objects;
    double objectSpread = 0.0;  // 0 = punktförmig … 1 = breit
    std::vector<EffectSlot> effects; // Cue-Effekte auf den Cue-Ausgängen
    int fileChannels = 0;      // vom Host eingetragen, nur Anzeige
    double fileSampleRate = 0.0;

    double outputLevel (int out) const { return out < (int) outputDb.size() ? outputDb[(size_t) out] : 0.0; }
};

struct Geometry
{
    FillMode fill = FillMode::Fit;
    double translateX = 0.0, translateY = 0.0; // Pixel relativ zur Stage-Mitte
    double scaleX = 1.0, scaleY = 1.0;
    bool lockAspect = true;
    double rotateX = 0.0, rotateY = 0.0, rotateZ = 0.0; // Grad
    double anchorX = 0.0, anchorY = 0.0; // Pixel relativ zur Bildmitte
    double cropLeft = 0.0, cropRight = 0.0, cropTop = 0.0, cropBottom = 0.0;
};

// Farbkorrektur und Effekte für Video-Cues
struct VideoEffects
{
    double brightness = 0.0; // −1 … 1
    double contrast = 1.0;   // 0 … 2
    double saturation = 1.0; // 0 … 2 (0 = schwarzweiß)
    double gamma = 1.0;      // 0,2 … 5
    bool invert = false;
    Color tint { 255, 255, 255, 255 }; // Farbe multiplizieren
    // Weitere Effekte (wirken zusammen, Reihenfolge fest: Mosaik → Weichzeichner → Chroma-Key → Farbkorrektur → Vignette)
    double blur = 0.0;       // 0 … 1 (Anteil der Bildgröße)
    double mosaic = 0.0;     // 0 … 1 (0 = aus)
    double vignette = 0.0;   // 0 … 1
    bool chromaKey = false;
    Color keyColor { 0, 255, 0, 255 };
    double keyTolerance = 0.3; // 0 … 1
    double keySoftness = 0.1;  // 0 … 1
    bool isNeutral () const { return brightness == 0.0 && contrast == 1.0 && saturation == 1.0 && gamma == 1.0 && ! invert && tint == Color { 255, 255, 255, 255 }
                                     && blur == 0.0 && mosaic == 0.0 && vignette == 0.0 && ! chromaKey; }
};

struct VideoParams
{
    std::string file;
    std::string stage;      // Kennung der Stage
    std::string patch;      // Audio-Patch für den Ton der Videodatei
    MediaTiming timing;
    Geometry geometry;
    double opacity = 1.0;
    int layer = 500;        // 0 = unten … 1000 = oben
    BlendMode blend = BlendMode::Normal;
    VideoEffects effects;
    bool holdAtEnd = false;
    bool smooth = true;
    double imageDuration = kInfinite; // nur für Standbilder
    double mainDb = 0.0;    // Ton der Videodatei
    std::vector<double> outputDb;
    int videoWidth = 0, videoHeight = 0; // vom Host eingetragen
    bool isStill = false;                // vom Host eingetragen
};

struct TextParams
{
    std::string text = "Text";
    std::string stage;
    std::string fontName = "Arial";
    double fontSize = 72.0;
    bool bold = false, italic = false;
    Color color { 255, 255, 255, 255 };
    Color background { 0, 0, 0, 0 };
    TextAlign align = TextAlign::Center;
    double lineSpacing = 1.0;
    Geometry geometry;
    double opacity = 1.0;
    int layer = 600;
    BlendMode blend = BlendMode::Normal;
    double duration = kInfinite;
};

struct FadeTarget
{
    ParamId param;
    double value = 0.0;
};

struct FadeParams
{
    double duration = 5.0;
    FadeCurve curve = FadeCurve::SCurve;
    bool relative = false;
    bool stopTargetWhenDone = false;
    std::vector<FadeTarget> targets; // nur diese Parameter werden überblendet
    double curveShape = 0.0;         // Kurve „Parametrisch“: −1 … 1
    // 2D-Pfad: zwei Parameter (z. B. Position X/Y oder Objekt X/Y) folgen gemeinsam einem Pfad
    bool usePath = false;
    ParamId pathX { ParamId::Kind::TranslateX }, pathY { ParamId::Kind::TranslateY };
    std::vector<std::array<double, 2>> path; // Punkte in Parameterwerten
    std::vector<double> customCurve;  // Kurve „Eigene“: kCurveSamples Werte 0 … 1 bei gleichmäßigem Fortschritt
    void applyCurve (ParamRamp& r) const; // Kurve (auch eigene) in eine Rampe übernehmen
};

// Pfad gleichmäßig nach Weglänge abtasten (für 2D-Pfad-Fades)
void samplePath (const std::vector<std::array<double, 2>>& points, ParamRamp& rx, ParamRamp& ry);

struct GroupParams
{
    GroupMode mode = GroupMode::StartFirstAndEnter;
    bool shuffle = false;           // Playlist
    bool loop = false;              // Playlist
    double crossfade = 0.0;         // Playlist, Sekunden
    FadeCurve crossfadeCurve = FadeCurve::SCurve;
    bool keepPlayhead = false;      // Playlist: Playhead bleibt in der Gruppe (nach GO auf ein Kind: nächstes Kind)
};

struct ControlParams
{
    double loadTime = 0.0;          // Load-Cue: Position in Sekunden
    DevampMode devamp = DevampMode::NextSlice;
    std::string newTarget;          // Target-Cue: neues Ziel (Cue-Kennung oder Datei bei Medien-Ziel)
    double waitDuration = 5.0;      // Wait-Cue
    double stopFade = 0.0;          // Stop-Cue: optionales Ausblenden (0 = sofort)
};

// Mic-Cue: Live-Eingänge des Audiogeräts über Matrix und Patch ausgeben
struct MicParams
{
    std::string patch;
    std::vector<int> inputs { 0 };      // Eingangskanäle des Geräts (0-basiert), je ein Matrix-Eingang
    double mainDb = 0.0;
    std::vector<double> outputDb;
    std::vector<Crosspoint> crosspoints; // leer = Eingang n → Ausgang n (Mono auf 1+2)
    double duration = kInfinite;
};

// Licht: Zielwerte für Parameter von Scheinwerfern (0–100 %)
struct LightLevel
{
    std::string fixture;        // Kennung des Scheinwerfers im Licht-Patch
    std::string param = "intensity";
    double value = 0.0;
};

struct LightParams
{
    std::vector<LightLevel> levels;
    double fadeTime = 3.0;
    FadeCurve curve = FadeCurve::Linear;
    std::string command;        // Licht-Befehlszeile (z. B. „1-4 @ 50“), wird in levels übersetzt
};

// Netzwerk-Cue: OSC- oder UDP-Nachricht senden
// Zahlwert-Fade für Netzwerk- und MIDI-Cues (OSC-Fader, MIDI-Controller, Pitch-Bend)
struct ValueFade
{
    bool enabled = false;
    double from = 0.0, to = 1.0;
    double duration = 5.0;
    FadeCurve curve = FadeCurve::Linear;
    double curveShape = 0.0;
    double rate = 30.0;         // Nachrichten pro Sekunde
    double valueAt (double t) const;
    bool operator== (const ValueFade&) const = default;
};

struct NetworkParams
{
    std::string patch;          // Kennung des Netzwerk-Patches (Ziel)
    std::string message = "/cue/1/start"; // OSC: Adresse und Argumente; Text: Klartext. Beim Fade steht #v für den Wert
    ValueFade fade;
};

struct MidiParams
{
    MidiKind kind = MidiKind::NoteOn;
    int channel = 1;            // 1–16
    int data1 = 60;             // Note, Controller, Programm
    int data2 = 127;            // Velocity, Wert
    // MIDI Show Control
    int mscDevice = 0;          // 0–127 (127 = alle)
    int mscCommandFormat = 1;   // 1 = Licht, 0x10 = Ton …
    int mscCommand = 1;         // 1 = GO, 2 = STOP, 3 = RESUME, 0x0A = RESET …
    std::string mscCue, mscList;
    std::string sysex;          // Hex-Bytes ohne F0/F7
    ValueFade fade;             // Controller-Wert (statt data2) bzw. Pitch-Bend (statt data1) über Zeit
};

struct TimecodeParams
{
    TimecodeFormat format = TimecodeFormat::Fps25;
    double startTime = 3600.0;  // 01:00:00:00
    double duration = kInfinite;
    TimecodeOutput output = TimecodeOutput::Mtc;
    // LTC: Audio-Patch, Cue-Ausgang (0-basiert) und Pegel
    std::string patch;
    int channel = 0;
    double levelDb = -10.0;
};

// Live-Kamera; Stage, Geometrie, Deckkraft, Ebene, Blend und Effekte kommen aus VideoParams
struct CameraParams
{
    std::string device; // Gerätename (Windows: DirectShow-Anzeigename), „lavfi:…“ = Testbild
};

// MIDI-Datei (Standard-MIDI-File) über den MIDI-Ausgang abspielen
struct MidiFileParams
{
    std::string file;
    double rate = 1.0;          // Tempo-Faktor
    int playCount = 1;          // −1 = endlos
    double fileDuration = 0.0;  // aus der Datei
};

struct ScriptParams
{
    std::string code = "// avc.go(); avc.start(\"5\");";
};

struct CartParams
{
    int columns = 4, rows = 3;
};

// Marker in der Mediendatei, der beim Abspielen einen anderen Cue startet
struct CueMarker
{
    double time = 0.0; // Dateisekunden
    CueId target;
    bool operator== (const CueMarker&) const = default;
};

struct Cue
{
    CueId id = makeId();
    CueType type = CueType::Memo;
    std::string number;
    std::string name;
    std::string notes;
    std::vector<std::string> memos; // Text je Memo-Spalte der Liste (Index = Spalte)
    std::string announce;     // Ansage im Talkback, sobald der Cue Standby wird (leer = keine)
    Color color;
    bool flagged = false;
    bool armed = true;
    double preWait = 0.0;
    double postWait = 0.0;
    ContinueMode continueMode = ContinueMode::None;
    SecondTrigger secondTrigger = SecondTrigger::DoNothing;
    std::string hotkey;       // z. B. "F5" oder "Ctrl+1"
    std::string oscTrigger;   // OSC-Adresse, die diesen Cue startet, z. B. "/licht/an" (leer = keiner)
    std::string midiTrigger;  // z. B. "note 1 60", "cc 1 20 127", "pc 1 5" (leer = keiner)
    double timecodeTrigger = -1.0; // Sekunden; < 0 = kein Auslöser
    double wallClockTrigger = -1.0; // Uhrzeit in Sekunden seit Mitternacht; < 0 = kein Auslöser
    int wallClockDays = 0x7F;       // Bit 0 = Montag … Bit 6 = Sonntag
    double fadeInTime = 0.0;  // integrierte Ein-/Ausblendung (Audio, Video)
    double fadeOutTime = 0.0;
    CueId target;             // Ziel-Cue für Steuer- und Fade-Cues
    std::vector<CueMarker> markers; // nur Audio und Video
    int cartRow = 0, cartColumn = 0; // Position in einem Cue-Cart

    AudioParams audio;
    VideoParams video;
    TextParams text;
    FadeParams fade;
    GroupParams group;
    ControlParams control;
    CartParams cart;
    MicParams mic;
    LightParams light;
    NetworkParams network;
    MidiParams midi;
    TimecodeParams timecode;
    ScriptParams script;
    CameraParams camera;
    MidiFileParams midiFile;

    std::vector<std::unique_ptr<Cue>> children; // Group, CueList, CueCart
    Cue* parent = nullptr;                      // nicht besitzend

    // Dauer der Aktion (ohne Pre-/Post-Wait); kInfinite bei Endlos-Cues; 0 bei Sofort-Aktionen.
    // Gruppen werden aus ihren Kindern berechnet, soweit möglich.
    double actionDuration () const;
    // Host spielt den Cue über eine Dauer ab (Medien-Cues, Netzwerk-/MIDI-Cues mit Fade)
    bool playsInHost () const;

    // Anzeigename: Name, sonst automatisch aus Typ und Ziel/Datei
    std::string displayName () const;

    Cue* addChild (std::unique_ptr<Cue> c, int index = -1);
    std::unique_ptr<Cue> removeChild (Cue* c);
    int indexInParent () const;
    Cue* nextSibling () const;
    Cue* previousSibling () const;
    bool isAncestorOf (const Cue* other) const;

    std::unique_ptr<Cue> clone (bool newIds) const;
};

std::unique_ptr<Cue> makeCue (CueType type);
} // namespace avc
