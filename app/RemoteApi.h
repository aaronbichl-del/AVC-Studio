// AVC Studio – Zustand und Befehle für Fernsteuerung (OSC-Abfragen und Browser-Fernbedienung)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <avc/Cue.h>

#include <nlohmann/json.hpp>

#include <string>

namespace avc::app
{
class ShowController;

namespace remote
{
    // Alle Funktionen sperren das Modell selbst (ShowController::modelLock)
    std::string workspaceId (ShowController& c);
    // Cue über Nummer, Kennung (uniqueID) oder „playhead“ (Standby der Hauptliste)
    CueId findCue (ShowController& c, const std::string& designator);
    nlohmann::json cueJson (ShowController& c, const CueId& id, bool withChildren);
    nlohmann::json cueListsJson (ShowController& c);
    nlohmann::json runningJson (ShowController& c);
    // Für die Browser-Fernbedienung: Standby, Liste, laufende Cues
    nlohmann::json stateJson (ShowController& c);
    // Befehl ausführen („go“, „panic“, „stop“, „pause“, „resume“, „next“, „previous“, „start“/„stopCue“/„standby“ mit Cue)
    bool command (ShowController& c, const std::string& cmd, const std::string& cue);
}
} // namespace avc::app
