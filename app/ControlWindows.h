// AVC Studio – Fenster „Übersteuerungen“ und „Timecode-Status“
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ShowController.h"
#include "Theme.h"

namespace avc::ui
{
class OverridesWindow : public juce::DocumentWindow
{
public:
    explicit OverridesWindow (app::ShowController& controller);
    void closeButtonPressed () override { setVisible (false); }
};

class TimecodeWindow : public juce::DocumentWindow
{
public:
    explicit TimecodeWindow (app::ShowController& controller);
    void closeButtonPressed () override { setVisible (false); }
};
} // namespace avc::ui
