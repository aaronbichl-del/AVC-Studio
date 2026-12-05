// AVC Studio – Licht-Befehlszeile: „1-4 @ 50“, „front @ full“, „1 red = 100“, „alle @ 0“
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Cue.h"
#include "Workspace.h"

#include <string>
#include <vector>

namespace avc
{
struct LightCommandResult
{
    std::vector<LightLevel> levels; // Scheinwerfer als Fixture::id
    std::string error;              // leer = in Ordnung; sonst „Zeile n: …“
    bool ok () const { return error.empty(); }
};

// Übersetzt die Befehlszeile (mehrere Zeilen, je Zeile eine Zuweisung).
// Syntax je Zeile:  <Auswahl> [<Parameter>] (@ | =) <Wert>
//   Auswahl:   Namen oder Bereiche numerischer Namen („1-4“, „1 2 5“, „1,3“, „front“), „alle“/„all“
//   Parameter: optional, Standard „intensity“ (z. B. red, green, blue, pan)
//   Wert:      0–100, „full“/„voll“ (=100), „out“/„aus“ (=0)
// Leere Zeilen und Kommentare (# oder //) werden übersprungen. Spätere Zeilen überschreiben frühere.
// groups: Licht-Gruppen, deren Namen wie Scheinwerfer verwendet werden können
LightCommandResult parseLightCommand (const std::string& text, const std::vector<Fixture>& fixtures,
                                      const std::vector<LightGroup>& groups = {});

// Umgekehrt: Werte als Befehlstext (eine Zeile je Scheinwerfer/Parameter, Bereiche zusammengefasst)
std::string lightLevelsToCommand (const std::vector<LightLevel>& levels, const std::vector<Fixture>& fixtures);
} // namespace avc
