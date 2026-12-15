// AVC Studio – Video-Vorschau in der Seitenleiste
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "VideoPreview.h"

#include <algorithm>

namespace avc::ui
{
namespace
{
    constexpr int kHead = 34, kPad = 10;
}

VideoPreviewPanel::VideoPreviewPanel (app::ShowController& c) : controller (c)
{
    stagePick.setTooltip (tr ("Welche Video-Stage die Vorschau zeigt"));
    stagePick.onChange = [this]
    {
        const int i = stagePick.getSelectedItemIndex();
        if (i >= 0 && i < (int) stageIds.size() && stageIds[(size_t) i] != currentId)
        {
            currentId = stageIds[(size_t) i];
            rebuild();
        }
    };
    addChildComponent (stagePick);
    startTimerHz (2);
}

VideoPreviewPanel::~VideoPreviewPanel() = default;

std::string VideoPreviewPanel::stageSignature () const
{
    // Namen, Größen und Reihenfolge der Stages: ändert sich etwas, wird der Monitor neu angelegt
    std::string s;
    app::ShowController::Guard g (controller.modelLock());
    for (auto& st : controller.workspace().settings.stages)
        s += st.id + "|" + st.name + "|" + std::to_string (st.width) + "x" + std::to_string (st.height) + ";";
    return s;
}

int VideoPreviewPanel::preferredHeight (int width) const
{
    const int imgW = width - 2 * kPad;
    return kHead + imgW * stageH / std::max (1, stageW) + kPad;
}

void VideoPreviewPanel::timerCallback ()
{
    // Vorhören: Vorschau zeigt die unsichtbare Vorhör-Stage, danach wieder die gewählte Stage
    const bool auditioning = controller.videoAuditionActive();
    if (auditioning && currentId != avc::kAuditionStageId)
    {
        savedId = currentId;
        currentId = avc::kAuditionStageId;
        rebuild();
    }
    else if (! auditioning && currentId == avc::kAuditionStageId)
    {
        currentId = savedId;
        rebuild();
    }
    const auto sig = stageSignature();
    if (sig != signature || (monitor == nullptr && ! currentId.empty() && isShowing()))
    {
        signature = sig;
        stageIds.clear();
        stagePick.clear (juce::dontSendNotification);
        {
            app::ShowController::Guard g (controller.modelLock());
            for (auto& st : controller.workspace().settings.stages)
            {
                stageIds.push_back (st.id);
                stagePick.addItem (juce::String::fromUTF8 (st.name.c_str()), (int) stageIds.size());
            }
        }
        if (currentId != avc::kAuditionStageId && std::find (stageIds.begin(), stageIds.end(), currentId) == stageIds.end())
            currentId = stageIds.empty() ? std::string() : stageIds.front();
        for (size_t i = 0; i < stageIds.size(); ++i)
            if (stageIds[i] == currentId) stagePick.setSelectedItemIndex ((int) i, juce::dontSendNotification);
        stagePick.setVisible (stageIds.size() > 1);
        rebuild();
    }
}

void VideoPreviewPanel::rebuild ()
{
    monitor.reset();
    int w = 16, h = 9;
    {
        app::ShowController::Guard g (controller.modelLock());
        for (auto& st : controller.workspace().settings.stages)
            if (st.id == currentId) { w = std::max (16, st.width); h = std::max (9, st.height); }
    }
    const bool sizeChanged = w != stageW || h != stageH;
    stageW = w;
    stageH = h;
    // Nur rendern, solange die Vorschau zu sehen ist (spart Grafikleistung)
    if (! currentId.empty() && isShowing())
    {
        monitor.reset (controller.stages().createMonitor (currentId));
        if (monitor != nullptr)
            addAndMakeVisible (*monitor);
    }
    if (sizeChanged && getParentComponent() != nullptr) getParentComponent()->resized(); // Höhe hängt vom Seitenverhältnis ab
    resized();
    repaint();
}

void VideoPreviewPanel::visibilityChanged ()
{
    if (isShowing() && monitor == nullptr) rebuild();
    else if (! isShowing()) monitor.reset();
}

void VideoPreviewPanel::resized ()
{
    auto r = getLocalBounds().reduced (kPad, 0);
    auto head = r.removeFromTop (kHead);
    stagePick.setBounds (head.removeFromRight (150).reduced (0, 6));
    r.removeFromBottom (kPad);
    // Bild im Seitenverhältnis der Stage einpassen
    const int h = std::min (r.getHeight(), r.getWidth() * stageH / std::max (1, stageW));
    const int w = std::min (r.getWidth(), h * stageW / std::max (1, stageH));
    imageArea = r.withSizeKeepingCentre (w, h).withY (r.getY());
    if (monitor != nullptr) monitor->setBounds (imageArea);
}

void VideoPreviewPanel::paint (juce::Graphics& g)
{
    drawCard (g, getLocalBounds().toFloat(), 10.0f);
    drawCaption (g, tr ("Video-Vorschau"), getLocalBounds().reduced (12, 0).removeFromTop (kHead));
    g.setColour (juce::Colours::black);
    g.fillRect (imageArea);
    if (monitor == nullptr)
    {
        g.setColour (colours::textFaint);
        g.setFont (uiFont (13.0f));
        g.drawFittedText (currentId.empty() ? tr ("Keine Video-Stage – Einstellungen → Video-Stages") : tr ("Vorschau startet …"),
                          imageArea.reduced (10), juce::Justification::centred, 2);
    }
}
} // namespace avc::ui
