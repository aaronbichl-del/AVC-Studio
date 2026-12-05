// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ControlWindows.h"

#include "ShowControl.h"

namespace avc::ui
{
namespace
{
    class OverridesContent : public juce::Component, private juce::Timer
    {
    public:
        explicit OverridesContent (app::ShowController& c) : controller (c)
        {
            auto& o = controller.control().overrides;
            const std::pair<const char*, std::atomic<bool>*> rows[] = {
                { "Musikalische MIDI-Nachrichten (Noten, CC, Programm)", &o.midiVoice },
                { "MIDI Show Control (MSC)", &o.msc },
                { "MIDI SysEx", &o.sysex },
                { "Netzwerk zu und von anderen Geräten (OSC, UDP, Fernbedienung)", &o.networkExternal },
                { "Netzwerk auf diesem Rechner", &o.networkLocal },
                { "Timecode (MTC und LTC, Ein- und Ausgang)", &o.timecode },
                { "Art-Net und sACN (Licht-Ausgang)", &o.dmx },
            };
            for (auto& [label, flag] : rows)
            {
                auto b = std::make_unique<juce::ToggleButton> (tr (label));
                auto* f = flag;
                b->onClick = [this, f, raw = b.get()]
                {
                    f->store (raw->getToggleState());
                    controller.log ((raw->getToggleState() ? tr ("Übersteuert: ") : tr ("Wieder aktiv: ")) + raw->getButtonText());
                    controller.sendChangeMessage();
                };
                addAndMakeVisible (*b);
                toggles.push_back ({ std::move (b), flag });
            }
            allOn.onClick = [this] { setAll (false); };
            addAndMakeVisible (allOn);
            hint.setText (tr ("Eingeschaltet = ausgesetzt. Gilt für Ein- und Ausgang, sofort und bis zum Ausschalten."), juce::dontSendNotification);
            hint.setColour (juce::Label::textColourId, colours::textDim);
            addAndMakeVisible (hint);
            setSize (480, 60 + 30 * (int) toggles.size() + 50);
            startTimerHz (4);
            timerCallback();
        }

        void resized () override
        {
            auto r = getLocalBounds().reduced (14);
            hint.setBounds (r.removeFromTop (36));
            for (auto& t : toggles) t.first->setBounds (r.removeFromTop (30));
            allOn.setBounds (r.removeFromBottom (32).removeFromRight (200));
        }
        void paint (juce::Graphics& g) override { g.fillAll (colours::background); }

    private:
        void setAll (bool v)
        {
            for (auto& t : toggles) t.second->store (v);
            controller.log (tr ("Alle Übersteuerungen aufgehoben"));
            timerCallback();
        }
        void timerCallback () override
        {
            for (auto& t : toggles) t.first->setToggleState (t.second->load(), juce::dontSendNotification);
        }

        app::ShowController& controller;
        std::vector<std::pair<std::unique_ptr<juce::ToggleButton>, std::atomic<bool>*>> toggles;
        juce::TextButton allOn { tr ("Alles wieder aktivieren") };
        juce::Label hint;
    };

    class TimecodeContent : public juce::Component, private juce::Timer
    {
    public:
        explicit TimecodeContent (app::ShowController& c) : controller (c)
        {
            setSize (460, 200);
            startTimerHz (15);
        }
        void paint (juce::Graphics& g) override
        {
            g.fillAll (colours::background);
            const auto st = controller.control().timecodeStatus();
            const bool live = st.secondsSinceLast >= 0.0 && st.secondsSinceLast < 0.5;
            auto r = getLocalBounds().reduced (16);
            drawCaption (g, tr ("EMPFANGENER TIMECODE"), r.removeFromTop (18));
            g.setColour (live ? colours::running : colours::textDim);
            g.setFont (monoFont (48.0f, true));
            g.drawText (st.value, r.removeFromTop (70), juce::Justification::centred);
            g.setFont (uiFont (14.0f));
            g.setColour (colours::textDim);
            juce::String line;
            if (! st.enabled) line = tr ("Timecode-Empfang ist aus (Einstellungen → Show Control)");
            else if (st.secondsSinceLast < 0.0) line = tr ("Noch kein Timecode empfangen");
            else line = st.source + " · " + st.format + " · " + (live ? tr ("läuft") : tr ("steht seit ") + juce::String (st.secondsSinceLast, 1) + " s");
            if (controller.control().overrides.timecode.load()) line = tr ("Timecode ist übersteuert (ausgesetzt)");
            g.drawText (line, r.removeFromTop (24), juce::Justification::centred);
            g.drawText (tr ("Letzte Nachricht: ") + controller.control().lastIncoming(), r.removeFromTop (24), juce::Justification::centred, true);
        }

    private:
        void timerCallback () override { repaint(); }
        app::ShowController& controller;
    };
}

OverridesWindow::OverridesWindow (app::ShowController& c)
    : juce::DocumentWindow (tr ("Übersteuerungen"), colours::background, juce::DocumentWindow::closeButton)
{
    setUsingNativeTitleBar (true);
    setContentOwned (new OverridesContent (c), true);
    centreWithSize (getWidth(), getHeight());
}

TimecodeWindow::TimecodeWindow (app::ShowController& c)
    : juce::DocumentWindow (tr ("Timecode-Status"), colours::background, juce::DocumentWindow::closeButton)
{
    setUsingNativeTitleBar (true);
    setContentOwned (new TimecodeContent (c), true);
    setResizable (true, false);
    centreWithSize (getWidth(), getHeight());
}
} // namespace avc::ui
