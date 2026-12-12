// AVC Studio – Macros: legen fest, welche Cues an einem Tag gespielt oder ausgelassen werden
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Types.h"

#include <string>
#include <vector>

namespace avc
{
class Workspace;

struct MacroStep
{
    CueId cue;
    bool play = false; // true = spielen (Cue scharf), false = auslassen (Cue deaktiviert, Playhead überspringt ihn)
};

struct Macro
{
    std::string id;
    std::string name;
    std::vector<MacroStep> steps;
};

// Wendet ein Macro an: Alle Cues, die in irgendeinem Macro vorkommen, werden zuerst wieder eingeschaltet,
// danach gelten die Schritte dieses Macros. So häufen sich Tagesänderungen nie an.
// Gibt die Zahl der geänderten Cues zurück. Unbekannte Cue-Kennungen werden übergangen.
int applyMacro (Workspace& w, const Macro& m);

// Macro mit dieser Kennung (nullptr, wenn es keins gibt)
const Macro* findMacro (const Workspace& w, const std::string& id);
} // namespace avc
