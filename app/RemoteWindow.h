// AVC Studio – Fernbedienung auf einen Klick: Schalter, Adresse und QR-Code für Handy und Tablet
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace avc::app { class ShowController; }

namespace avc::ui
{
class RemoteWindow : public juce::DocumentWindow
{
public:
    explicit RemoteWindow (app::ShowController& controller);
    void closeButtonPressed () override { setVisible (false); }

private:
    class Content;
};
} // namespace avc::ui
