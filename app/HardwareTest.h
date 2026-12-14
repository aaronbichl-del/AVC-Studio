// AVC Studio – Hardware-Test: prüft Audio, MIDI, Pult, Kamera, Licht und Fernbedienung mit echten Geräten
// und schreibt einen Bericht, der alles Nicht-Funktionierende auflistet
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace avc::app { class ShowController; }

namespace avc::ui
{
class HardwareTestWindow : public juce::DocumentWindow
{
public:
    explicit HardwareTestWindow (app::ShowController& controller);
    ~HardwareTestWindow () override;
    void closeButtonPressed () override { setVisible (false); }

private:
    class Content;
    Content* content = nullptr;
};
} // namespace avc::ui
