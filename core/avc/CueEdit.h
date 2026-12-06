// AVC Studio – Cue-Eigenschaften als JSON lesen und ändern (Browser-Fernbedienung)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Workspace.h"

#include <nlohmann/json.hpp>

#include <string>

namespace avc
{
// Bearbeitbare Felder eines Cues: number, name, notes, preWait, postWait, continue („none“, „autoContinue“,
// „autoFollow“), armed, flagged, color („none“ oder „#rrggbb“), duration (nur wenn änderbar, sonst fehlt das Feld),
// level (Hauptpegel in dB, null = −∞; nur Audio/Video/Mic), opacity, translationX, translationY, scale, rotation (nur Bild-Cues)
nlohmann::json editableCueFields (const Cue& c);

// Felder übernehmen (nur die übergebenen). Bei einem Fehler wird nichts geändert; error nennt das Feld.
bool applyCueEdit (Workspace& w, Cue& c, const nlohmann::json& fields, std::string& error);
} // namespace avc
