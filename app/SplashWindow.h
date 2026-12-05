// AVC Studio – Startbildschirm (5 Sekunden, währenddessen lädt das Programm im Hintergrund)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Theme.h"

#include <functional>

namespace avc::ui
{
class SplashWindow : public juce::Component, private juce::Timer
{
public:
    static constexpr int kDurationMs = 5000;

    // onFinished wird nach Ablauf der Zeit aufgerufen (danach schließt sich der Startbildschirm selbst)
    explicit SplashWindow (std::function<void()> onFinished) : finished (std::move (onFinished))
    {
        setOpaque (false);
        setSize (640, 380);
        addToDesktop (juce::ComponentPeer::windowAppearsOnTaskbar | juce::ComponentPeer::windowIsTemporary);
        centreWithSize (getWidth(), getHeight());
        setAlwaysOnTop (true);
        setVisible (true);
        toFront (false);
        start = juce::Time::getMillisecondCounterHiRes();
        startTimerHz (60);
    }

    ~SplashWindow() override { stopTimer(); }

    // Fortschrittstext von außen (z. B. „Audio-Engine starten …“)
    void setStatus (const juce::String& s)
    {
        status = s;
        repaint();
    }

    void paint (juce::Graphics& g) override
    {
        const auto r = getLocalBounds().toFloat().reduced (1.0f);
        g.setColour (colours::panel);
        g.fillRoundedRectangle (r, 14.0f);
        g.setColour (colours::outlineLight);
        g.drawRoundedRectangle (r, 14.0f, 1.0f);

        // Akzentstreifen oben
        g.setColour (colours::accent);
        g.fillRoundedRectangle (r.withHeight (4.0f).reduced (14.0f, 0.0f), 2.0f);

        // Zeichen: Wiedergabe-Dreieck in einer abgerundeten Kachel
        auto tile = juce::Rectangle<float> (96.0f, 96.0f).withCentre ({ r.getCentreX(), 118.0f });
        g.setColour (colours::background);
        g.fillRoundedRectangle (tile, 20.0f);
        g.setColour (colours::outlineLight);
        g.drawRoundedRectangle (tile, 20.0f, 1.0f);
        juce::Path play;
        const auto c = tile.getCentre();
        play.addTriangle (c.x - 16.0f, c.y - 24.0f, c.x - 16.0f, c.y + 24.0f, c.x + 26.0f, c.y);
        g.setGradientFill (juce::ColourGradient (colours::accent, c.x, c.y - 24.0f, colours::goDark, c.x, c.y + 24.0f, false));
        g.fillPath (play, juce::AffineTransform());

        g.setColour (colours::text);
        g.setFont (uiFont (40.0f, Weight::Bold));
        g.drawText ("AVC Studio", r.withY (180.0f).withHeight (48.0f), juce::Justification::centred);
        g.setColour (colours::textDim);
        g.setFont (uiFont (15.0f));
        g.drawText (tr ("Show-Steuerung für Audio, Video und Licht"), r.withY (228.0f).withHeight (22.0f), juce::Justification::centred);

        // Fortschritt über die 5 Sekunden
        const auto bar = juce::Rectangle<float> (r.getWidth() - 160.0f, 4.0f).withCentre ({ r.getCentreX(), 296.0f });
        g.setColour (colours::panelLight);
        g.fillRoundedRectangle (bar, 2.0f);
        g.setColour (colours::accent);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * (float) progress()), 2.0f);
        g.setColour (colours::textDim);
        g.setFont (uiFont (12.0f));
        g.drawText (status, bar.translated (0.0f, 10.0f).withHeight (18.0f), juce::Justification::centredLeft);

        g.setFont (monoFont (11.0f));
        g.drawText ("Version " + juce::String (JUCE_APPLICATION_VERSION_STRING), r.withTrimmedTop (r.getHeight() - 34.0f).reduced (20.0f, 0.0f),
                    juce::Justification::centredRight);
    }

private:
    double progress () const { return juce::jlimit (0.0, 1.0, (juce::Time::getMillisecondCounterHiRes() - start) / kDurationMs); }

    void timerCallback () override
    {
        repaint();
        if (progress() < 1.0 || finished == nullptr) return;
        stopTimer();
        auto cb = std::move (finished);
        finished = nullptr;
        cb(); // darf den Startbildschirm löschen – danach nichts mehr anfassen
    }

    std::function<void()> finished;
    double start = 0.0;
    juce::String status { tr ("Wird gestartet …") };
};
} // namespace avc::ui
