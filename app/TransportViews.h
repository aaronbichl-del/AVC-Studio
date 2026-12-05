// AVC Studio – GO-Leiste, laufende Cues mit Pegelanzeige, Cue-Cart
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Selection.h"
#include "ShowController.h"
#include "Theme.h"

namespace avc::ui
{
// Großer GO-Knopf
class GoButton : public juce::Button
{
public:
    GoButton() : juce::Button ("GO") {}
    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (1.0f);
        auto base = colours::goDark;
        if (over) base = base.brighter (0.15f);
        if (down) base = colours::go;
        g.setColour (base);
        g.fillRoundedRectangle (r, 8.0f);
        g.setColour (colours::go);
        g.drawRoundedRectangle (r, 8.0f, 2.0f);
        g.setColour (juce::Colours::white);
        g.setFont (uiFont (r.getHeight() * 0.5f, true));
        g.drawText ("GO", r.withTrimmedBottom (r.getHeight() * 0.18f), juce::Justification::centred);
        g.setFont (uiFont (12.0f));
        g.setColour (juce::Colours::white.withAlpha (0.7f));
        g.drawText (tr ("Leertaste"), r.removeFromBottom (r.getHeight() * 0.3f), juce::Justification::centred);
    }
};

class GoBar : public juce::Component, private juce::Timer
{
public:
    GoBar (app::ShowController& controller, Selection& selection);
    void paint (juce::Graphics&) override;
    void resized () override;

    std::function<void()> onGo, onPanic, onPauseAll, onResumeAll, onToggleShowMode, onToggleOutputs, onShowStatus;

private:
    void timerCallback () override;

    app::ShowController& controller;
    Selection& selection;
    GoButton go;
    juce::TextButton panic, pauseAll, resumeAll, showMode, outputs, status;
    juce::String standbyNumber, standbyName, standbyNotes;
    int warnings = 0;
};

class ActiveCuesPanel : public juce::Component, private juce::Timer
{
public:
    ActiveCuesPanel (app::ShowController& controller, Selection& selection);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void timerCallback () override;
    struct Entry
    {
        CueId cue;
        juce::String number, name;
        RunInfo info;
        juce::Rectangle<int> pauseBtn, stopBtn;
    };
    app::ShowController& controller;
    Selection& selection;
    std::vector<Entry> entries;
    std::vector<float> meters;
};

class CartView : public juce::Component, public juce::FileDragAndDropTarget, private juce::Timer
{
public:
    CartView (app::ShowController& controller, Selection& selection);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    bool isInterestedInFileDrag (const juce::StringArray&) override { return ! controller.showMode; }
    void filesDropped (const juce::StringArray& files, int x, int y) override;
    std::function<void (const CueId& clicked, juce::Point<int> screenPos)> onContextMenu;

private:
    void timerCallback () override { repaint(); }
    juce::Rectangle<int> cellBounds (int row, int col, int rows, int cols) const;
    bool cellAt (juce::Point<int>, int& row, int& col) const;
    app::ShowController& controller;
    Selection& selection;
};
} // namespace avc::ui
