// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Macro.h"

#include "Workspace.h"

#include <set>

namespace avc
{
int applyMacro (Workspace& w, const Macro& m)
{
    int changed = 0;
    auto set = [&] (const CueId& id, bool armed)
    {
        if (Cue* c = w.find (id))
            if (c->armed != armed) { c->armed = armed; ++changed; }
    };
    std::set<CueId> variable;
    for (auto& other : w.settings.macros)
        for (auto& s : other.steps) variable.insert (s.cue);
    for (auto& s : m.steps) variable.insert (s.cue);
    // erst alle Macro-Cues zurück auf „spielen“, dann dieses Macro (Zählung nur der tatsächlichen Änderungen)
    std::set<CueId> target;
    for (auto& s : m.steps)
        if (! s.play) target.insert (s.cue);
    for (auto& id : variable) set (id, target.count (id) == 0);
    return changed;
}

const Macro* findMacro (const Workspace& w, const std::string& id)
{
    for (auto& m : w.settings.macros)
        if (m.id == id) return &m;
    return nullptr;
}
} // namespace avc
