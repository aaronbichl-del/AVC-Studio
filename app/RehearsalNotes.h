// AVC Studio – Probennotizen: per Taste am laufenden Cue festhalten, im Fenster abhaken, als PDF weitergeben
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <avc/Workspace.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>

namespace avc::app { class ShowController; }

namespace avc::ui
{
// Cue für eine neue Notiz: zuletzt gestarteter laufender Cue, sonst der Standby-Cue der Liste
CueId cueForRehearsalNote (app::ShowController& controller, const CueId& list);
// Fragt den Text ab und legt die Notiz an (markiert den Cue)
void askRehearsalNote (app::ShowController& controller, const CueId& list);

class RehearsalNotesWindow : public juce::DocumentWindow
{
public:
    // onShowCue: Cue in der Liste auswählen
    RehearsalNotesWindow (app::ShowController& controller, std::function<void (const CueId&)> onShowCue);
    void closeButtonPressed () override { setVisible (false); }

private:
    class Content;
};
} // namespace avc::ui
