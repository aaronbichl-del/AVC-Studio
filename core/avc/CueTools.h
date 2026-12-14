// SPDX-License-Identifier: AGPL-3.0-or-later
// AVC Studio – Werkzeuge rund um Cues: Eigenschaften übertragen, Parameterwerte, Suchen, Uhrzeit-Auslöser
#pragma once

#include "Cue.h"

#include <string>
#include <vector>

namespace avc
{
// Gruppen für „Cue-Eigenschaften einfügen“
enum PropertyGroup : unsigned
{
    PropBasics = 1u << 0,   // Pre-/Post-Wait, Continue, Farbe, zweiter Auslöser
    PropTriggers = 1u << 1, // Tastenkürzel, MIDI-, Timecode- und Uhrzeit-Auslöser
    PropLevels = 1u << 2,   // Haupt-/Ausgangspegel, Matrix, Trim, Objekt-Audio
    PropTiming = 1u << 3,   // Start/Ende, Schleifen, Slices, Rate
    PropFades = 1u << 4,    // integrierte Ein-/Ausblendung
    PropGeometry = 1u << 5, // Stage, Geometrie, Deckkraft, Ebene, Blend-Modus
    PropVideoFx = 1u << 6,  // Video-Effekte
    PropFadeShape = 1u << 7,// Fade-Cue: Dauer, Kurve, relativ, Stop-Ziel
    PropAll = 0xFFFFu
};

// Überträgt die gewählten Eigenschaften (nur solche, die der Zieltyp kennt). Gibt zurück, ob sich etwas geändert hat.
bool pasteCueProperties (const Cue& src, Cue& dst, unsigned groups);

// Pegel von Audio-, Video- und Mikrofon-Cues ändern (Gruppen samt Kindern, jeder Cue einmal).
// relative: db addieren (stumme Cues bleiben stumm), sonst db setzen. Begrenzt auf +12 dB.
// Gibt die Zahl der geänderten Cues zurück.
int adjustLevels (const std::vector<Cue*>& cues, double db, bool relative);

// Aktueller (eigener) Wert eines Parameters – Grundlage für „Fade-Aktion zurücknehmen“ und „vom Ziel übernehmen“
double cueParamValue (const Cue& c, const ParamId& p);

// Timecode-Nachlauf: Ein Cue mit Auslöser `trigger` läuft bei der Zeit `now` mit, wenn sein Auslöser höchstens `window` Sekunden zurückliegt
inline bool timecodeChaseDue (double trigger, double now, double window = 600.0) { return trigger >= 0.0 && trigger <= now && now - trigger <= window; }

// Fade-Ziele aus den Werten des Ziel-Cues (Pegel bzw. Geometrie)
std::vector<FadeTarget> fadeTargetsFromCue (const Cue& target, bool levels, bool geometry, int cueOutputs);

// Suchen: Treffer (ohne Groß-/Kleinschreibung) in Nummer, Name, Notizen oder Dateiname
enum SearchField : unsigned { SearchNumber = 1, SearchName = 2, SearchNotes = 4, SearchFile = 8, SearchAll = 15 };
// Aktionsdauer direkt setzen (Taste D wie in QLab): Fade, Wait, Text, Mikrofon, Licht, Timecode, Netzwerk-/MIDI-Fade.
// false, wenn sich die Dauer des Cue-Typs nicht direkt einstellen lässt (z. B. Audio: folgt der Datei).
bool canSetActionDuration (const Cue& c);
bool setActionDuration (Cue& c, double seconds);

bool cueMatches (const Cue& c, const std::string& needle, unsigned fields);
// Ersetzt in Name und/oder Notizen; gibt die Anzahl der Ersetzungen zurück
int replaceInCue (Cue& c, const std::string& find, const std::string& with, unsigned fields);

// Uhrzeit-Auslöser: fällig zwischen prev (ausschließlich) und now (einschließlich), Sekunden seit Mitternacht, Wochentag 0 = Montag
bool wallClockDue (const Cue& c, double prevSeconds, double nowSeconds, int weekday);
} // namespace avc
