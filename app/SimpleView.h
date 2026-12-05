// AVC Studio – einfache Bedienoberfläche für Laien (z. B. Museumsführung): Play, Pause, Weiter, Stop
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ShowController.h"
#include "Theme.h"

#include <functional>

namespace avc::ui
{
class SimpleView : public juce::Component, private juce::Timer
{
public:
    explicit SimpleView (app::ShowController& controller);
    std::function<void()> onLeave; // „Vollansicht“ (fragt bei Kennwortschutz nach dem Kennwort)

    void paint (juce::Graphics&) override;
    void resized () override;

private:
    void timerCallback () override;
    CueId listId () const;

    struct BigButton : juce::Button
    {
        BigButton (const juce::String& text, juce::Colour c) : juce::Button (text), colour (c) {}
        void paintButton (juce::Graphics&, bool over, bool down) override;
        juce::Colour colour;
    };

    app::ShowController& controller;
    BigButton play { juce::String::fromUTF8 ("▶  Play"), colours::accent };
    BigButton pause { juce::String::fromUTF8 ("❚❚  Pause"), colours::panel.brighter (0.25f) };
    BigButton resume { juce::String::fromUTF8 ("▶  Weiter"), colours::panel.brighter (0.25f) };
    BigButton stop { juce::String::fromUTF8 ("■  Stop"), colours::panic };
    juce::TextButton prev { juce::String::fromUTF8 ("◀ zurück") }, next { juce::String::fromUTF8 ("vor ▶") };
    juce::TextButton leave { juce::String::fromUTF8 ("Vollansicht …") };
    juce::String standby, running, clock;
    int runningCount = 0;
    double progress = -1.0; // Fortschritt des ersten laufenden Cues (0 … 1), −1 = keiner
};
} // namespace avc::ui
