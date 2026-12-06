// AVC Studio – Startbildschirm (5 Sekunden Animation; geladen wird nach der Einblendung, die Uhr hält dabei an)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Logo.h"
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

    // Länge der Einblend-Animation (Bögen rasten ein, Name gleitet herein): bis dahin wird nichts geladen
    static constexpr int kIntroMs = 1600;

    // Blockierende Arbeit auf dem Nachrichten-Thread (Laden): erst den Status zeichnen lassen, dann ausführen;
    // die Animationsuhr wird um die Ladezeit angehalten, damit danach nichts springt
    void runBlocking (const juce::String& statusText, std::function<void()> work, const juce::String& doneText)
    {
        setStatus (statusText);
        juce::Component::SafePointer<SplashWindow> safe (this);
        juce::Timer::callAfterDelay (40, [safe, work = std::move (work), doneText]
        {
            if (safe == nullptr) return;
            const double before = juce::Time::getMillisecondCounterHiRes();
            work();
            if (safe == nullptr) return;
            safe->start += juce::Time::getMillisecondCounterHiRes() - before;
            safe->setStatus (doneText);
        });
    }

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

        // Animiertes Logo, danach der Name (gleitet ein)
        const float t = (float) ((juce::Time::getMillisecondCounterHiRes() - start) / 1000.0);
        logo::draw (g, juce::Rectangle<float> (170.0f, 170.0f).withCentre ({ r.getCentreX(), 130.0f }), t);
        const float textIn = juce::jlimit (0.0f, 1.0f, (t - 0.9f) / 0.6f);
        const float ease = 1.0f - std::pow (1.0f - textIn, 3.0f);
        g.setColour (colours::text.withAlpha (ease));
        g.setFont (uiFont (40.0f, Weight::Bold));
        g.drawText ("AVC Studio", r.withY (228.0f + (1.0f - ease) * 14.0f).withHeight (48.0f), juce::Justification::centred);

        // Fortschritt über die 5 Sekunden
        const auto bar = juce::Rectangle<float> (r.getWidth() - 160.0f, 4.0f).withCentre ({ r.getCentreX(), 306.0f });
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
