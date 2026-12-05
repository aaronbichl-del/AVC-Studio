// SPDX-License-Identifier: AGPL-3.0-or-later
#include "TransportViews.h"

namespace avc::ui
{
// ===================================================================== GO-Leiste

GoBar::GoBar (app::ShowController& c, Selection& s) : controller (c), selection (s)
{
    go.onClick = [this] { if (onGo) onGo(); };
    go.setTooltip (tr ("Startet den Standby-Cue (Leertaste)"));
    go.setWantsKeyboardFocus (false);
    panic.setButtonText (tr ("Panik"));
    panic.setColour (juce::TextButton::buttonColourId, colours::panic.darker (0.3f));
    panic.setTooltip (tr ("Alles ausblenden und stoppen (Esc, zweimal = sofort)"));
    panic.onClick = [this] { if (onPanic) onPanic(); };
    pauseAll.setButtonText (tr ("Alle pausieren"));
    pauseAll.onClick = [this] { if (onPauseAll) onPauseAll(); };
    resumeAll.setButtonText (tr ("Fortsetzen"));
    resumeAll.onClick = [this] { if (onResumeAll) onResumeAll(); };
    showMode.setButtonText (tr ("Show-Modus"));
    showMode.setClickingTogglesState (false);
    showMode.setTooltip (tr ("Sperrt das Bearbeiten während der Vorstellung"));
    showMode.onClick = [this] { if (onToggleShowMode) onToggleShowMode(); };
    outputs.setButtonText (tr ("Video-Ausgabe"));
    outputs.setTooltip (tr ("Ausgabefenster der Stages zeigen/verbergen"));
    outputs.onClick = [this] { if (onToggleOutputs) onToggleOutputs(); };
    status.onClick = [this] { if (onShowStatus) onShowStatus(); };
    for (juce::Button* b : std::initializer_list<juce::Button*> { &go, &panic, &pauseAll, &resumeAll, &showMode, &outputs, &status })
    {
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (*b);
    }
    startTimerHz (10);
}

void GoBar::timerCallback ()
{
    juce::String num, name, notes;
    {
        app::ShowController::Guard g (controller.modelLock());
        auto& w = controller.workspace();
        if (const Cue* c = w.find (controller.engine().playhead (selection.list)))
        {
            num = juce::String::fromUTF8 (c->number.c_str());
            name = juce::String::fromUTF8 (c->displayName().c_str());
            notes = juce::String::fromUTF8 (c->notes.c_str());
        }
    }
    if (num != standbyNumber || name != standbyName || notes != standbyNotes)
    {
        standbyNumber = num;
        standbyName = name;
        standbyNotes = notes;
        repaint();
    }
    showMode.setToggleState (controller.showMode, juce::dontSendNotification);
    showMode.setColour (juce::TextButton::buttonOnColourId, colours::paused);
    outputs.setToggleState (controller.stages().areOutputsVisible(), juce::dontSendNotification);
    status.setButtonText (tr ("Status / Protokoll"));
}

void GoBar::paint (juce::Graphics& g)
{
    g.fillAll (colours::panel);
    g.setColour (colours::outline);
    g.drawHorizontalLine (getHeight() - 1, 0.0f, (float) getWidth());
    auto r = getLocalBounds().reduced (8);
    r.removeFromLeft (go.getRight());
    r.removeFromRight (getWidth() - panic.getX() + 8);
    auto top = r.removeFromTop (r.getHeight() / 2 + 6);
    g.setColour (colours::textDim);
    g.setFont (uiFont (12.0f));
    g.drawText (tr ("STANDBY"), top.removeFromTop (16).withTrimmedLeft (12), juce::Justification::centredLeft);
    g.setColour (colours::text);
    g.setFont (uiFont (26.0f, true));
    juce::String line = standbyNumber.isEmpty() && standbyName.isEmpty() ? tr ("– Ende der Liste –") : standbyNumber + "   " + standbyName;
    g.drawText (line, top.withTrimmedLeft (12), juce::Justification::centredLeft, true);
    g.setColour (colours::preWait);
    g.setFont (uiFont (15.0f));
    g.drawFittedText (standbyNotes, r.withTrimmedLeft (12), juce::Justification::topLeft, 2);
}

void GoBar::resized ()
{
    auto r = getLocalBounds().reduced (8);
    go.setBounds (r.removeFromLeft (150));
    auto right = r.removeFromRight (330);
    auto row1 = right.removeFromTop (right.getHeight() / 2).reduced (0, 2);
    auto row2 = right.reduced (0, 2);
    panic.setBounds (row1.removeFromLeft (110));
    row1.removeFromLeft (6);
    pauseAll.setBounds (row1.removeFromLeft (110));
    row1.removeFromLeft (6);
    resumeAll.setBounds (row1);
    showMode.setBounds (row2.removeFromLeft (110));
    row2.removeFromLeft (6);
    outputs.setBounds (row2.removeFromLeft (110));
    row2.removeFromLeft (6);
    status.setBounds (row2);
}

// ===================================================================== Laufende Cues

ActiveCuesPanel::ActiveCuesPanel (app::ShowController& c, Selection& s) : controller (c), selection (s)
{
    startTimerHz (20);
}

void ActiveCuesPanel::timerCallback ()
{
    entries.clear();
    {
        app::ShowController::Guard g (controller.modelLock());
        auto& w = controller.workspace();
        for (auto& ri : controller.engine().running (controller.now()))
        {
            const Cue* c = w.find (ri.cue);
            if (c == nullptr || c->type == CueType::Memo) continue;
            Entry e;
            e.cue = ri.cue;
            e.number = juce::String::fromUTF8 (c->number.c_str());
            e.name = juce::String::fromUTF8 (c->displayName().c_str());
            e.info = ri;
            entries.push_back (e);
        }
    }
    const auto* dev = controller.devices().getCurrentAudioDevice();
    const int chans = dev != nullptr ? juce::jmin (16, dev->getActiveOutputChannels().countNumberOfSetBits()) : 2;
    meters.resize ((size_t) chans, 0.0f);
    for (int ch = 0; ch < chans; ++ch)
    {
        const float pk = controller.audio().takePeak (ch);
        meters[(size_t) ch] = std::max (pk, meters[(size_t) ch] * 0.85f);
    }
    repaint();
}

void ActiveCuesPanel::paint (juce::Graphics& g)
{
    g.fillAll (colours::panel);
    auto r = getLocalBounds().reduced (6);
    g.setColour (colours::textDim);
    g.setFont (uiFont (12.0f, true));
    g.drawText (tr ("LAUFENDE CUES"), r.removeFromTop (18), juce::Justification::centredLeft);

    auto meterArea = r.removeFromBottom (90);
    for (auto& e : entries)
    {
        if (r.getHeight() < 44) break;
        auto row = r.removeFromTop (44);
        r.removeFromTop (4);
        g.setColour (colours::panelLight);
        g.fillRoundedRectangle (row.toFloat(), 4.0f);
        auto inner = row.reduced (6, 4);
        e.stopBtn = inner.removeFromRight (26).withSizeKeepingCentre (24, 24);
        inner.removeFromRight (4);
        e.pauseBtn = inner.removeFromRight (26).withSizeKeepingCentre (24, 24);
        g.setColour (colours::outline);
        g.fillRoundedRectangle (e.pauseBtn.toFloat(), 3.0f);
        g.fillRoundedRectangle (e.stopBtn.toFloat(), 3.0f);
        g.setColour (colours::text);
        if (e.info.phase == RunPhase::Paused)
        {
            juce::Path p;
            auto b = e.pauseBtn.toFloat().reduced (7);
            p.addTriangle (b.getX(), b.getY(), b.getX(), b.getBottom(), b.getRight(), b.getCentreY());
            g.fillPath (p);
        }
        else
        {
            auto b = e.pauseBtn.toFloat().reduced (7);
            g.fillRect (b.withWidth (3.5f));
            g.fillRect (b.withTrimmedLeft (b.getWidth() - 3.5f));
        }
        g.fillRect (e.stopBtn.toFloat().reduced (7));

        auto top = inner.removeFromTop (18);
        g.setFont (uiFont (13.0f, true));
        g.setColour (e.info.panicking ? colours::panic : colours::text);
        g.drawText (e.number + "  " + e.name, top, juce::Justification::centredLeft, true);
        const auto& ri = e.info;
        juce::String t;
        juce::Colour col = colours::running;
        float frac = 0.0f;
        if (ri.phase == RunPhase::PreWait) { t = tr ("Pre-Wait ") + formatTime (ri.preWaitRemaining); col = colours::preWait; }
        else if (ri.phase == RunPhase::PostWait) { t = tr ("Post-Wait ") + formatTime (ri.postWaitRemaining); col = colours::textDim; }
        else
        {
            if (std::isfinite (ri.actionDuration) && ri.actionDuration > 0)
            {
                frac = (float) juce::jlimit (0.0, 1.0, ri.actionElapsed / ri.actionDuration);
                t = formatTime (ri.actionElapsed) + "  /  -" + formatTime (std::max (0.0, ri.actionDuration - ri.actionElapsed));
            }
            else
                t = formatTime (ri.actionElapsed);
            if (ri.phase == RunPhase::Paused) col = colours::paused;
        }
        auto bar = inner.reduced (0, 3);
        g.setColour (colours::background);
        g.fillRoundedRectangle (bar.toFloat(), 2.0f);
        g.setColour (col.withAlpha (0.35f));
        g.fillRoundedRectangle (bar.toFloat().withWidth (bar.getWidth() * frac), 2.0f);
        g.setColour (col);
        g.setFont (monoFont (12.0f));
        g.drawText (t, bar.reduced (4, 0), juce::Justification::centredLeft);
    }

    // Pegelanzeige der Geräteausgänge
    g.setColour (colours::textDim);
    g.setFont (uiFont (11.0f, true));
    g.drawText (tr ("AUSGÄNGE"), meterArea.removeFromTop (14), juce::Justification::centredLeft);
    const int n = (int) meters.size();
    if (n == 0) return;
    const int w = std::max (6, std::min (18, (meterArea.getWidth() - 4 * n) / n));
    for (int ch = 0; ch < n; ++ch)
    {
        auto m = juce::Rectangle<int> (meterArea.getX() + ch * (w + 4), meterArea.getY(), w, meterArea.getHeight() - 14);
        g.setColour (colours::background);
        g.fillRect (m);
        const double db = gainToDb (meters[(size_t) ch]);
        const float level = (float) juce::jlimit (0.0, 1.0, (db + 60.0) / 60.0);
        auto fill = m.toFloat().withTrimmedTop (m.getHeight() * (1.0f - level));
        g.setColour (db > -0.5 ? colours::panic : db > -12.0 ? colours::preWait : colours::running);
        g.fillRect (fill);
        g.setColour (colours::textDim);
        g.drawText (juce::String (ch + 1), m.getX() - 4, m.getBottom(), w + 8, 14, juce::Justification::centred);
    }
}

void ActiveCuesPanel::mouseDown (const juce::MouseEvent& e)
{
    for (auto& en : entries)
    {
        if (en.stopBtn.contains (e.getPosition())) { controller.stopCue (en.cue); return; }
        if (en.pauseBtn.contains (e.getPosition())) { controller.pauseOrResumeCue (en.cue); return; }
    }
}

// ===================================================================== Cue-Cart

CartView::CartView (app::ShowController& c, Selection& s) : controller (c), selection (s)
{
    startTimerHz (15);
}

juce::Rectangle<int> CartView::cellBounds (int row, int col, int rows, int cols) const
{
    auto r = getLocalBounds().reduced (8);
    const int w = r.getWidth() / std::max (1, cols), h = r.getHeight() / std::max (1, rows);
    return { r.getX() + col * w, r.getY() + row * h, w, h };
}

bool CartView::cellAt (juce::Point<int> p, int& row, int& col) const
{
    app::ShowController::Guard g (controller.modelLock());
    const Cue* cart = controller.workspace().find (selection.list);
    if (cart == nullptr) return false;
    for (int rr = 0; rr < cart->cart.rows; ++rr)
        for (int cc = 0; cc < cart->cart.columns; ++cc)
            if (cellBounds (rr, cc, cart->cart.rows, cart->cart.columns).contains (p)) { row = rr; col = cc; return true; }
    return false;
}

void CartView::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
    app::ShowController::Guard gl (controller.modelLock());
    const Cue* cart = controller.workspace().find (selection.list);
    if (cart == nullptr) return;
    auto running = controller.engine().running (controller.now());
    for (int rr = 0; rr < cart->cart.rows; ++rr)
        for (int cc = 0; cc < cart->cart.columns; ++cc)
        {
            auto b = cellBounds (rr, cc, cart->cart.rows, cart->cart.columns).reduced (4).toFloat();
            const Cue* c = nullptr;
            for (auto& ch : cart->children)
                if (ch->cartRow == rr && ch->cartColumn == cc) c = ch.get();
            if (c == nullptr)
            {
                g.setColour (colours::outline.withAlpha (0.4f));
                g.drawRoundedRectangle (b, 6.0f, 1.0f);
                continue;
            }
            juce::Colour base = c->color.isSet() ? juce::Colour (c->color.r, c->color.g, c->color.b) : colours::panelLight;
            const RunInfo* ri = nullptr;
            for (auto& r : running) if (r.cue == c->id) ri = &r;
            g.setColour (base.withAlpha (ri != nullptr ? 0.9f : 0.55f));
            g.fillRoundedRectangle (b, 6.0f);
            if (selection.contains (c->id))
            {
                g.setColour (colours::accent);
                g.drawRoundedRectangle (b, 6.0f, 3.0f);
            }
            if (ri != nullptr && std::isfinite (ri->actionDuration) && ri->actionDuration > 0)
            {
                const float frac = (float) juce::jlimit (0.0, 1.0, ri->actionElapsed / ri->actionDuration);
                g.setColour (juce::Colours::white.withAlpha (0.25f));
                g.fillRoundedRectangle (b.withHeight (8.0f).withY (b.getBottom() - 10.0f).withWidth (b.getWidth() * frac), 3.0f);
            }
            g.setColour (juce::Colours::white);
            g.setFont (uiFont (13.0f, true));
            g.drawText (juce::String::fromUTF8 (c->number.c_str()), b.reduced (8).removeFromTop (16), juce::Justification::topLeft);
            g.setFont (uiFont (16.0f, true));
            g.drawFittedText (juce::String::fromUTF8 (c->displayName().c_str()), b.reduced (8).toNearestInt(), juce::Justification::centred, 3);
            if (! c->hotkey.empty())
            {
                g.setFont (uiFont (11.0f));
                g.drawText (juce::String::fromUTF8 (c->hotkey.c_str()), b.reduced (8), juce::Justification::topRight);
            }
        }
}

void CartView::mouseDown (const juce::MouseEvent& e)
{
    int rr, cc;
    if (! cellAt (e.getPosition(), rr, cc)) return;
    CueId hit;
    bool active = false;
    {
        app::ShowController::Guard g (controller.modelLock());
        if (const Cue* cart = controller.workspace().find (selection.list))
            for (auto& ch : cart->children)
                if (ch->cartRow == rr && ch->cartColumn == cc)
                {
                    hit = ch->id;
                    active = controller.engine().isActive (*ch);
                }
    }
    if (e.mods.isPopupMenu())
    {
        if (onContextMenu) onContextMenu (hit, e.getScreenPosition());
        return;
    }
    if (hit.empty()) return;
    selection.setSingle (hit);
    if (! e.mods.isCommandDown() && ! e.mods.isShiftDown())
    {
        if (active) controller.stopCue (hit);
        else controller.startCue (hit);
    }
}

void CartView::filesDropped (const juce::StringArray& files, int x, int y)
{
    int rr, cc;
    if (! cellAt ({ x, y }, rr, cc)) return;
    Cue* cart = nullptr;
    size_t before = 0;
    {
        app::ShowController::Guard g (controller.modelLock());
        cart = controller.workspace().find (selection.list);
        if (cart == nullptr) return;
        before = cart->children.size();
    }
    controller.addMediaFiles (juce::StringArray (files[0]), nullptr, cart);
    const CueId cartId = selection.list;
    controller.edit (tr ("Cart-Platz zuweisen"), [cartId, before, rr, cc] (Workspace& w)
    {
        Cue* ct = w.find (cartId);
        if (ct == nullptr || ct->children.size() <= before) return;
        for (auto& ch : ct->children)
            if (ch->cartRow == rr && ch->cartColumn == cc) { ch->cartRow = -1; ch->cartColumn = -1; }
        ct->children.back()->cartRow = rr;
        ct->children.back()->cartColumn = cc;
    }, &cartId);
}
} // namespace avc::ui
