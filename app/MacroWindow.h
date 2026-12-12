// AVC Studio – Macros: welche Cues an einem Tag gespielt oder ausgelassen werden
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace avc::app { class ShowController; }

namespace avc::ui
{
class Selection;

class MacroWindow : public juce::DocumentWindow
{
public:
    MacroWindow (app::ShowController& controller, Selection& selection);
    void closeButtonPressed () override { setVisible (false); }

private:
    class Content;
};
} // namespace avc::ui
