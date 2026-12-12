// AVC Studio – Kopfleiste (GO, Standby, Uhr, Panik), laufende Cues, Pegel, Cue-Cart, Statuszeile
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Icons.h"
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
    std::function<juce::String()> tooltipText;
    juce::String getTooltip () override { return tooltipText ? tooltipText() : juce::Button::getTooltip(); }
    void paintButton (juce::Graphics& g, bool over, bool down) override;
    bool armed = true; // false: Ende der Liste
};

class HeaderBar : public juce::Component, private juce::Timer
{
public:
    HeaderBar (app::ShowController& controller, Selection& selection);
    void paint (juce::Graphics&) override;
    void resized () override;

    std::function<void()> onGo, onPanic, onPauseAll, onResumeAll;
    // Erklärtexte der Knöpfe (MainComponent kennt die Tastenbelegung)
    void setTooltips (std::function<juce::String()> goTip, std::function<juce::String()> panicTip,
                      std::function<juce::String()> pauseTip, std::function<juce::String()> resumeTip)
    {
        go.tooltipText = std::move (goTip);
        panic.tooltipText = std::move (panicTip);
        pauseAll.tooltipText = std::move (pauseTip);
        resumeAll.tooltipText = std::move (resumeTip);
    }

private:
    void timerCallback () override;

    app::ShowController& controller;
    Selection& selection;
    GoButton go;
    icons::IconButton panic { "Stop", icons::Icon::Stop, juce::Colours::white },
                      pauseAll { "Pause", icons::Icon::Pause },
                      resumeAll { "Weiter", icons::Icon::Start };
    juce::String standbyNumber, standbyName, standbyNotes, nextLine;
    CueType standbyType = CueType::Memo;
    bool hasStandby = false;
    juce::Rectangle<int> standbyArea, clockArea;
    juce::String clockText;
    int activeCount = 0;
};

class ActiveCuesPanel : public juce::Component, public juce::TooltipClient, private juce::Timer
{
public:
    ActiveCuesPanel (app::ShowController& controller, Selection& selection);
    void paint (juce::Graphics&) override;
    juce::String getTooltip () override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    void timerCallback () override;
    struct Entry
    {
        CueId cue;
        CueType type = CueType::Memo;
        juce::String number, name;
        RunInfo info;
        juce::Rectangle<int> pauseBtn, stopBtn;
    };
    app::ShowController& controller;
    Selection& selection;
    std::vector<Entry> entries;
    std::vector<float> meters, peaks;
    std::vector<int> peakHold;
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

class StatusBar : public juce::Component, public juce::TooltipClient, private juce::Timer
{
public:
    explicit StatusBar (app::ShowController& controller);
    void paint (juce::Graphics&) override;
    juce::String getTooltip () override; // Erklärung zum Bereich unter der Maus
    void mouseUp (const juce::MouseEvent& e) override
    {
        if (scheduleArea.contains (e.getPosition()) && onScheduleClick) onScheduleClick();
        else if (onClick) onClick();
    }
    std::function<void()> onClick, onScheduleClick;

private:
    void timerCallback () override;
    app::ShowController& controller;
    juce::String device, workspace;
    int problems = 0, cueCount = 0, listCount = 0;
    juce::String nextShow; // nächster Start laut Spielplan (leer = keiner)
    juce::Rectangle<int> deviceArea, countArea, overrideArea, backupArea, problemArea, workspaceArea, scheduleArea; // aus paint()
    int tick = 0;
};
} // namespace avc::ui
