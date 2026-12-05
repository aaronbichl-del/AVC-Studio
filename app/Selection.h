// AVC Studio – Auswahl in der Oberfläche (gespeichert als Cue-Kennungen, nie als Zeiger)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <avc/Types.h>

#include <juce_events/juce_events.h>

#include <algorithm>
#include <vector>

namespace avc::ui
{
class Selection : public juce::ChangeBroadcaster
{
public:
    const std::vector<CueId>& cues () const { return ids; }
    CueId primary () const { return ids.empty() ? CueId {} : ids.back(); }
    bool contains (const CueId& id) const { return std::find (ids.begin(), ids.end(), id) != ids.end(); }
    bool empty () const { return ids.empty(); }

    void set (std::vector<CueId> v)
    {
        if (v == ids) return;
        ids = std::move (v);
        sendSynchronousChangeMessage();
    }
    void setSingle (const CueId& id) { set (id.empty() ? std::vector<CueId> {} : std::vector<CueId> { id }); }

    CueId list;          // angezeigte Liste bzw. Cart
    bool followPlayhead = true;
    bool highlightRelated = false; // Cues hervorheben, die auf die Auswahl zielen bzw. deren Ziel sie ist

private:
    std::vector<CueId> ids;
};
} // namespace avc::ui
