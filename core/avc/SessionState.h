// AVC Studio – Sitzungszustand: wird laufend gesichert, damit nach einem Absturz die Show an der letzten Stelle weitergehen kann
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

namespace avc
{
struct SessionState
{
    std::string workspace;                          // Pfad der Workspace-Datei (leer = unbenannt)
    std::string workspaceName;                      // Anzeigename
    long long savedAt = 0;                          // Unixzeit der letzten Sicherung (Sekunden)
    std::map<std::string, std::string> playheads;   // Cue-Liste → Cue am Playhead
    std::vector<std::string> running;               // Beschriftungen der laufenden Cues („12 Name“)
    std::vector<std::pair<std::string, int>> skippedStarts; // „Heute nicht starten“: Spielplan-Eintrag, Tag (JJJJMMTT)

    std::string toJson () const;
    static bool fromJson (const std::string& text, SessionState& out);
    bool operator== (const SessionState& o) const;
};
} // namespace avc
