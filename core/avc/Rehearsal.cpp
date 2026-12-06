// AVC Studio – Proben „ab hier“
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Rehearsal.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace avc
{
namespace
{
bool persistentMedia (const Cue& c)
{
    switch (c.type)
    {
        case CueType::Audio: case CueType::Video: case CueType::Text: case CueType::Camera: case CueType::Mic:
            return ! std::isfinite (c.actionDuration());
        default: return false;
    }
}

// alle Cues unterhalb (für Stopp-/Fade-Ziele, die Gruppen sind)
void collect (const Cue& c, std::set<CueId>& out)
{
    out.insert (c.id);
    for (auto& ch : c.children) collect (*ch, out);
}
}

std::vector<RehearsalStep> rehearsalPlan (const Workspace& w, const CueId& from)
{
    const Cue* target = w.find (from);
    if (target == nullptr) return {};
    const Cue* list = w.listOf (target);
    if (list == nullptr) return {};

    // Cues der Liste in Reihenfolge bis vor „from“
    std::vector<const Cue*> before;
    bool reached = false;
    std::function<void (const Cue&)> walk = [&] (const Cue& c)
    {
        if (reached) return;
        if (c.id == from) { reached = true; return; }
        before.push_back (&c);
        for (auto& ch : c.children) walk (*ch);
    };
    for (auto& ch : list->children) walk (*ch);

    std::vector<RehearsalStep> steps;
    std::set<CueId> alive;
    for (const Cue* c : before)
    {
        if (! c->armed) continue;
        if (c->type == CueType::Light)
        {
            steps.push_back ({ c->id, c->preWait + c->actionDuration() + 1.0 });
            continue;
        }
        if (persistentMedia (*c))
        {
            alive.insert (c->id);
            steps.push_back ({ c->id, -1.0 });
            continue;
        }
        if (c->type == CueType::Stop || (c->type == CueType::Fade && c->fade.stopTargetWhenDone))
        {
            std::set<CueId> victims;
            if (const Cue* t = w.find (c->target)) collect (*t, victims);
            for (auto& v : victims) alive.erase (v);
            continue;
        }
        if (c->type == CueType::Fade)
        {
            std::set<CueId> targets;
            if (const Cue* t = w.find (c->target)) collect (*t, targets);
            bool hits = false;
            for (auto& t : targets) hits = hits || alive.count (t) > 0;
            if (hits) steps.push_back ({ c->id, c->preWait + c->fade.duration + 1.0 });
        }
    }
    // Gestoppte Cues und ihre Fades wieder herausnehmen (Licht bleibt, das trackt)
    std::vector<RehearsalStep> out;
    for (auto& s : steps)
    {
        const Cue* c = w.find (s.cue);
        if (c == nullptr) continue;
        if (persistentMedia (*c) && ! alive.count (c->id)) continue;
        if (c->type == CueType::Fade)
        {
            std::set<CueId> targets;
            if (const Cue* t = w.find (c->target)) collect (*t, targets);
            bool hits = false;
            for (auto& t : targets) hits = hits || alive.count (t) > 0;
            if (! hits) continue;
        }
        out.push_back (s);
    }
    return out;
}
} // namespace avc
