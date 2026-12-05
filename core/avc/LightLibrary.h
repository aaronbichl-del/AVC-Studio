// AVC Studio – Licht-Bibliothek (Gerätetypen) und Auto-Patch
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Workspace.h"

#include <string>
#include <vector>

namespace avc
{
// Eingebaute Gerätetypen (Dimmer, RGB-Varianten, CMY, Moving Heads, …)
const std::vector<LightDefinition>& builtinLightDefinitions ();

// Gerätetyp nach Name suchen (Groß-/Kleinschreibung egal); eigene Typen haben Vorrang
const LightDefinition* findLightDefinition (const std::string& name, const std::vector<LightDefinition>& custom);

// Mehrere gleiche Scheinwerfer patchen: Namen fortlaufend („11“ → 11, 12, …; „Wash“ → Wash 1, Wash 2, …),
// Adressen hintereinander; reicht ein Universum nicht, geht es im nächsten bei Adresse 1 weiter.
std::vector<Fixture> autoPatch (const std::string& name, int universe, int address, const std::vector<std::string>& channels,
                                const std::string& type, int count, std::string& error);
} // namespace avc
