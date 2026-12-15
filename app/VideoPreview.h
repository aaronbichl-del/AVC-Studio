// AVC Studio – Video-Vorschau in der Seitenleiste: zeigt, was gerade auf einer Video-Stage zu sehen ist
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ShowController.h"
#include "Theme.h"

#include <memory>
#include <string>

namespace avc::ui
{
class VideoPreviewPanel : public juce::Component, private juce::Timer
{
public:
    explicit VideoPreviewPanel (app::ShowController& controller);
    ~VideoPreviewPanel() override;

    // Höhe für eine gegebene Breite (Bild im Seitenverhältnis der Stage plus Kopfzeile)
    int preferredHeight (int width) const;
    void paint (juce::Graphics&) override;
    void resized () override;
    void visibilityChanged () override;

private:
    void timerCallback () override;
    void rebuild ();               // Monitor für die gewählte Stage neu anlegen
    std::string stageSignature () const;

    app::ShowController& controller;
    juce::ComboBox stagePick;
    std::unique_ptr<juce::Component> monitor;
    std::vector<std::string> stageIds;
    std::string currentId, signature, savedId; // savedId: Stage vor dem Vorhören
    int stageW = 16, stageH = 9;
    juce::Rectangle<int> imageArea;
};
} // namespace avc::ui
