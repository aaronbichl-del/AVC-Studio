// SPDX-License-Identifier: AGPL-3.0-or-later
#include "SimpleView.h"

namespace avc::ui
{
SimpleView::SimpleView (app::ShowController& c) : controller (c)
{
    play.onClick = [this] { controller.go (listId()); };
    pause.onClick = [this] { controller.pauseAll(); };
    resume.onClick = [this] { controller.resumeAll(); };
    stop.onClick = [this] { controller.panic(); };
    prev.onClick = [this] { app::ShowController::Guard g (controller.modelLock()); controller.engine().playheadPrevious (listId()); };
    next.onClick = [this] { app::ShowController::Guard g (controller.modelLock()); controller.engine().playheadNext (listId()); };
    leave.onClick = [this] { if (onLeave) onLeave(); };
    play.setTooltip (tr ("Startet den nächsten Cue (wie GO)"));
    pause.setTooltip (tr ("Hält alles an, was gerade läuft"));
    resume.setTooltip (tr ("Lässt alles Angehaltene weiterlaufen"));
    stop.setTooltip (tr ("Blendet alles aus und stoppt"));
    prev.setTooltip (tr ("Einen Cue zurück, ohne etwas zu starten"));
    next.setTooltip (tr ("Einen Cue weiter, ohne etwas zu starten"));
    leave.setTooltip (tr ("Zur vollständigen Oberfläche wechseln"));
    for (juce::Component* b : std::initializer_list<juce::Component*> { &play, &pause, &resume, &stop, &prev, &next, &leave })
    {
        b->setWantsKeyboardFocus (false); // Leertaste bleibt GO
        addAndMakeVisible (*b);
    }
    setOpaque (true);
    startTimerHz (10);
    timerCallback();
}

CueId SimpleView::listId () const
{
    app::ShowController::Guard g (controller.modelLock());
    for (auto& l : controller.workspace().lists)
        if (l->type == CueType::CueList) return l->id;
    return {};
}

void SimpleView::timerCallback ()
{
    juce::String sb, run;
    int count = 0;
    double prog = -1.0;
    {
        app::ShowController::Guard g (controller.modelLock());
        auto& w = controller.workspace();
        if (const Cue* c = w.find (controller.engine().playhead (listId())))
            sb = juce::String::fromUTF8 (c->displayName().c_str());
        for (auto& r : controller.engine().running (controller.now()))
        {
            if (r.parent != 0) continue;
            if (const Cue* c = w.find (r.cue))
            {
                if (count == 0)
                {
                    run = juce::String::fromUTF8 (c->displayName().c_str());
                    if (std::isfinite (r.actionDuration) && r.actionDuration > 0.0)
                        prog = juce::jlimit (0.0, 1.0, r.actionElapsed / r.actionDuration);
                }
                ++count;
            }
        }
    }
    const auto clk = juce::Time::getCurrentTime().formatted ("%H:%M");
    if (sb != standby || run != running || count != runningCount || std::abs (prog - progress) > 0.002 || clk != clock)
    {
        standby = sb;
        running = run;
        runningCount = count;
        progress = prog;
        clock = clk;
        repaint();
    }
}

void SimpleView::BigButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (4.0f);
    auto c = colour;
    if (over) c = c.brighter (0.12f);
    if (down) c = c.darker (0.2f);
    g.setColour (c);
    g.fillRoundedRectangle (r, 18.0f);
    g.setColour (juce::Colours::white);
    g.setFont (uiFont (std::min (48.0f, r.getHeight() * 0.32f), Weight::Bold));
    g.drawText (getButtonText(), r, juce::Justification::centred);
}

void SimpleView::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
    auto r = getLocalBounds().reduced (40, 30);
    auto top = r.removeFromTop (60);
    g.setColour (colours::textDim);
    g.setFont (uiFont (22.0f, Weight::Medium));
    g.drawText (controller.title(), top, juce::Justification::centredLeft, true);
    g.setFont (monoFont (34.0f, true));
    g.setColour (colours::text);
    g.drawText (clock, top, juce::Justification::centredRight);

    auto info = r.removeFromTop (220);
    g.setColour (colours::textDim);
    g.setFont (uiFont (20.0f, Weight::Medium));
    g.drawText (tr ("ALS NÄCHSTES"), info.removeFromTop (30), juce::Justification::centredLeft);
    g.setColour (colours::text);
    g.setFont (uiFont (52.0f, Weight::Bold));
    g.drawFittedText (standby.isEmpty() ? tr ("Ende der Liste") : standby, info.removeFromTop (80), juce::Justification::centredLeft, 1);
    info.removeFromTop (14);
    g.setColour (colours::textDim);
    g.setFont (uiFont (20.0f, Weight::Medium));
    g.drawText (runningCount == 0 ? tr ("Nichts läuft") : (runningCount == 1 ? tr ("LÄUFT") : tr ("LÄUFT (") + juce::String (runningCount) + ")"),
                info.removeFromTop (30), juce::Justification::centredLeft);
    if (running.isNotEmpty())
    {
        g.setColour (colours::running);
        g.setFont (uiFont (32.0f, Weight::Medium));
        g.drawFittedText (running, info.removeFromTop (44), juce::Justification::centredLeft, 1);
        if (progress >= 0.0)
        {
            auto bar = info.removeFromTop (12).toFloat();
            g.setColour (colours::panel.brighter (0.15f));
            g.fillRoundedRectangle (bar, 6.0f);
            g.setColour (colours::running);
            g.fillRoundedRectangle (bar.withWidth ((float) (bar.getWidth() * progress)), 6.0f);
        }
    }
}

void SimpleView::resized ()
{
    auto r = getLocalBounds().reduced (40, 30);
    r.removeFromTop (60 + 220 + 20);
    auto bottom = r.removeFromBottom (44);
    leave.setBounds (bottom.removeFromRight (160));
    prev.setBounds (bottom.removeFromLeft (140));
    bottom.removeFromLeft (10);
    next.setBounds (bottom.removeFromLeft (140));
    r.removeFromBottom (20);
    auto row1 = r.removeFromTop (r.getHeight() / 2);
    play.setBounds (row1.removeFromLeft (row1.getWidth() * 2 / 3).reduced (6));
    stop.setBounds (row1.reduced (6));
    pause.setBounds (r.removeFromLeft (r.getWidth() / 2).reduced (6));
    resume.setBounds (r.reduced (6));
}
} // namespace avc::ui
