// AVC Studio – Vorwarnleiste: zeigt vor einem automatischen Spielplan-Start den Countdown und „Heute nicht starten“
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ShowController.h"
#include "Theme.h"

namespace avc::ui
{
class ScheduleBanner : public juce::Component
{
public:
    static constexpr int kHeight = 44;

    ScheduleBanner()
    {
        button.setButtonText (tr ("Heute nicht starten"));
        button.onClick = [this] { if (onToggle) onToggle(); };
        addAndMakeVisible (button);
        setInterceptsMouseClicks (false, true);
    }

    std::function<void()> onToggle;

    // true, wenn sich Sichtbarkeit oder Höhe ändern (Layout neu berechnen)
    bool update (const std::optional<app::ShowController::UpcomingShow>& up)
    {
        const bool wasShown = shown;
        shown = up.has_value();
        if (up)
        {
            skipped = up->skipped;
            urgent = up->secondsLeft < 60.0 && ! skipped;
            const int total = (int) std::ceil (up->secondsLeft);
            const auto count = total >= 3600 ? juce::String::formatted ("%d:%02d:%02d", total / 3600, (total / 60) % 60, total % 60)
                                             : juce::String::formatted ("%d:%02d", total / 60, total % 60);
            const auto clock = juce::String::formatted ("%02d:%02d", (int) (up->time / 3600.0) % 24, (int) (up->time / 60.0) % 60);
            const auto name = up->name.empty() ? tr ("Showstart") : juce::String::fromUTF8 (up->name.c_str());
            juce::String t;
            if (skipped)
                t = tr ("Spielplan: „") + name + tr ("“ um ") + clock + tr (" ist für heute abgesagt");
            else
            {
                t = tr ("Spielplan: „") + name + tr ("“ startet um ") + clock + tr (" – in ") + count;
                if (up->macroName.size() > 0) t += tr ("  ·  Macro „") + juce::String::fromUTF8 (up->macroName.c_str()) + tr ("“");
            }
            button.setButtonText (skipped ? tr ("Wieder einschalten") : tr ("Heute nicht starten"));
            if (t != text) { text = t; repaint(); }
        }
        return wasShown != shown;
    }

    bool isShown () const { return shown; }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (0.5f);
        const auto fill = skipped ? colours::panelLight : urgent ? colours::panic.withAlpha (0.28f) : colours::standbyRow;
        const auto edge = skipped ? colours::outlineLight : urgent ? colours::panic : colours::accent;
        g.setColour (fill);
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (edge);
        g.drawRoundedRectangle (r, 8.0f, 1.5f);
        g.setColour (skipped ? colours::textDim : colours::text);
        g.setFont (uiFont (16.0f, Weight::Bold));
        g.drawText (text, getLocalBounds().withTrimmedLeft (16).withTrimmedRight (button.getWidth() + 24), juce::Justification::centredLeft, true);
    }

    void resized () override
    {
        button.setBounds (getLocalBounds().removeFromRight (190).reduced (8, 7));
    }

private:
    juce::TextButton button;
    juce::String text;
    bool shown = false, skipped = false, urgent = false;
};
} // namespace avc::ui
