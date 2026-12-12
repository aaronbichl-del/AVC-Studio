// SPDX-License-Identifier: AGPL-3.0-or-later
#include "TransportViews.h"

#include "ScheduleWindow.h"
#include "ShowControl.h"

namespace avc::ui
{
using icons::Icon;

// ===================================================================== GO-Knopf

void GoButton::paintButton (juce::Graphics& g, bool over, bool down)
{
    auto r = getLocalBounds().toFloat().reduced (1.0f);
    const juce::Colour top = armed ? juce::Colour (0xffff9a33) : juce::Colour (0xff3a3a3d);
    const juce::Colour bottom = armed ? juce::Colour (0xffd9620b) : juce::Colour (0xff252527);
    auto t = down ? top.brighter (0.2f) : over ? top.brighter (0.08f) : top;
    // weicher Schein
    if (armed)
    {
        juce::DropShadow (top.withAlpha (over ? 0.45f : 0.28f), 18, {}).drawForRectangle (g, r.toNearestInt().reduced (6));
    }
    g.setGradientFill (juce::ColourGradient (t, 0.0f, r.getY(), bottom, 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r, 12.0f);
    g.setColour (juce::Colours::white.withAlpha (0.22f));
    g.drawRoundedRectangle (r.reduced (1.0f), 11.0f, 1.0f);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.drawRoundedRectangle (r, 12.0f, 1.0f);

    g.setColour (juce::Colours::white.withAlpha (armed ? 1.0f : 0.5f));
    g.setFont (uiFont (r.getHeight() * 0.42f, Weight::Bold).withExtraKerningFactor (0.04f));
    g.drawText ("GO", r.withTrimmedBottom (r.getHeight() * 0.2f), juce::Justification::centred);
    g.setFont (uiFont (12.5f, Weight::Medium));
    g.setColour (juce::Colours::white.withAlpha (0.75f));
    g.drawText (armed ? tr ("LEERTASTE") : tr ("ENDE DER LISTE"), r.removeFromBottom (r.getHeight() * 0.3f), juce::Justification::centred);
}

// ===================================================================== Kopfleiste

HeaderBar::HeaderBar (app::ShowController& c, Selection& s) : controller (c), selection (s)
{
    go.onClick = [this] { if (onGo) onGo(); };
    go.setTooltip (tr ("Startet den Standby-Cue (Leertaste)"));
    panic.label = tr ("STOP");
    panic.labelSize = 18.0f;
    panic.background = juce::Colour (0xffb91c1c);
    panic.onClick = [this] { if (onPanic) onPanic(); };
    panic.setTooltip (tr ("Alles ausblenden und stoppen (Esc, zweimal = sofort)"));
    pauseAll.label = tr ("Pause");
    pauseAll.setTooltip (tr ("Alle laufenden Cues pausieren"));
    pauseAll.onClick = [this] { if (onPauseAll) onPauseAll(); };
    resumeAll.label = tr ("Weiter");
    resumeAll.setTooltip (tr ("Alle pausierten Cues fortsetzen"));
    resumeAll.onClick = [this] { if (onResumeAll) onResumeAll(); };
    for (juce::Button* b : std::initializer_list<juce::Button*> { &go, &panic, &pauseAll, &resumeAll })
    {
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (*b);
    }
    startTimerHz (10);
}

void HeaderBar::timerCallback ()
{
    juce::String num, name, notes, next;
    CueType type = CueType::Memo;
    bool has = false;
    int active = 0;
    {
        app::ShowController::Guard g (controller.modelLock());
        auto& w = controller.workspace();
        // Bei einem Cart zeigt die Kopfleiste die erste Cue-Liste (GO gilt immer einer Liste)
        CueId listId = selection.list;
        if (const Cue* l = w.find (listId); l != nullptr && l->type == CueType::CueCart)
            for (auto& other : w.lists)
                if (other->type == CueType::CueList) { listId = other->id; break; }
        if (const Cue* c = w.find (controller.engine().playhead (listId)))
        {
            has = true;
            num = juce::String::fromUTF8 (c->number.c_str());
            name = juce::String::fromUTF8 (c->displayName().c_str());
            notes = juce::String::fromUTF8 (c->notes.c_str());
            type = c->type;
            if (const Cue* n = c->nextSibling())
                next = juce::String::fromUTF8 (((n->number.empty() ? std::string() : n->number + "  ") + n->displayName()).c_str());
        }
        for (auto& r : controller.engine().running (controller.now()))
            if (r.parent == 0) ++active;
    }
    const auto clock = juce::Time::getCurrentTime().formatted ("%H:%M:%S");
    if (num != standbyNumber || name != standbyName || notes != standbyNotes || next != nextLine || has != hasStandby || clock != clockText || active != activeCount)
    {
        standbyNumber = num;
        standbyName = name;
        standbyNotes = notes;
        nextLine = next;
        standbyType = type;
        hasStandby = has;
        clockText = clock;
        activeCount = active;
        go.armed = has;
        go.repaint();
        repaint();
    }
}

void HeaderBar::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);

    // Standby-Karte
    drawCard (g, standbyArea.toFloat(), 10.0f);
    auto r = standbyArea.reduced (18, 12);
    drawCaption (g, tr ("Standby"), r.removeFromTop (16));
    r.removeFromTop (4);
    auto line = r.removeFromTop (40);
    if (hasStandby)
    {
        // Nummer als Plakette
        if (standbyNumber.isNotEmpty())
        {
            g.setFont (monoFont (22.0f, true));
            const int w = juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), standbyNumber) + 22;
            auto pill = line.removeFromLeft (w).withSizeKeepingCentre (w, 34).toFloat();
            g.setColour (colours::accent.withAlpha (0.16f));
            g.fillRoundedRectangle (pill, 7.0f);
            g.setColour (colours::accent.withAlpha (0.7f));
            g.drawRoundedRectangle (pill, 7.0f, 1.2f);
            g.setColour (colours::text);
            g.drawText (standbyNumber, pill, juce::Justification::centred);
            line.removeFromLeft (14);
        }
        icons::draw (g, icons::iconFor (standbyType), line.removeFromLeft (26).toFloat().withSizeKeepingCentre (24, 24), icons::colourFor (standbyType));
        line.removeFromLeft (10);
        g.setColour (colours::text);
        g.setFont (uiFont (30.0f, Weight::Bold));
        g.drawText (standbyName, line, juce::Justification::centredLeft, true);
    }
    else
    {
        g.setColour (colours::textDim);
        g.setFont (uiFont (26.0f, Weight::Medium));
        g.drawText (tr ("Ende der Liste"), line, juce::Justification::centredLeft, true);
    }
    r.removeFromTop (4);
    auto bottomLine = r.removeFromBottom (18);
    if (standbyNotes.isNotEmpty())
    {
        g.setColour (colours::preWait);
        g.setFont (uiFont (15.5f, Weight::Medium));
        g.drawFittedText (standbyNotes, r, juce::Justification::topLeft, 2);
    }
    if (nextLine.isNotEmpty())
    {
        g.setColour (colours::textFaint);
        g.setFont (uiFont (13.0f));
        g.drawText (tr ("Danach:  ") + nextLine, bottomLine, juce::Justification::centredLeft, true);
    }

    // Uhr-Karte
    drawCard (g, clockArea.toFloat(), 10.0f);
    auto c = clockArea.reduced (16, 12);
    drawCaption (g, tr ("Uhrzeit"), c.removeFromTop (16));
    g.setColour (colours::text);
    g.setFont (monoFont (34.0f, true));
    g.drawText (clockText, c.removeFromTop (46), juce::Justification::centredLeft);
    auto info = c.removeFromTop (20);
    g.setColour (activeCount > 0 ? colours::running : colours::textFaint);
    g.fillEllipse (info.removeFromLeft (10).toFloat().withSizeKeepingCentre (8, 8));
    info.removeFromLeft (6);
    g.setFont (uiFont (13.5f, Weight::Medium));
    g.setColour (colours::textDim);
    g.drawText (activeCount == 1 ? tr ("1 Cue läuft") : juce::String (activeCount) + tr (" Cues laufen"), info, juce::Justification::centredLeft);
    if (controller.showMode)
    {
        auto badge = c.removeFromTop (22).withWidth (110).toFloat();
        g.setColour (colours::paused.withAlpha (0.2f));
        g.fillRoundedRectangle (badge, 5.0f);
        g.setColour (colours::paused);
        g.drawRoundedRectangle (badge, 5.0f, 1.0f);
        g.setFont (uiFont (12.0f, Weight::Bold));
        g.drawText (tr ("SHOW-MODUS"), badge, juce::Justification::centred);
    }
}

void HeaderBar::resized ()
{
    auto r = getLocalBounds().reduced (10, 10);
    go.setBounds (r.removeFromLeft (184));
    r.removeFromLeft (10);
    auto transport = r.removeFromRight (220);
    r.removeFromRight (10);
    clockArea = r.removeFromRight (230);
    r.removeFromRight (10);
    standbyArea = r;
    auto t = transport;
    panic.setBounds (t.removeFromTop (t.getHeight() / 2 + 6).reduced (0, 1));
    t.removeFromTop (6);
    pauseAll.setBounds (t.removeFromLeft (t.getWidth() / 2 - 3));
    t.removeFromLeft (6);
    resumeAll.setBounds (t);
}

// ===================================================================== Laufende Cues

ActiveCuesPanel::ActiveCuesPanel (app::ShowController& c, Selection& s) : controller (c), selection (s)
{
    startTimerHz (25);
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
            e.type = c->type;
            e.number = juce::String::fromUTF8 (c->number.c_str());
            e.name = juce::String::fromUTF8 (c->displayName().c_str());
            e.info = ri;
            entries.push_back (e);
        }
    }
    const auto* dev = controller.devices().getCurrentAudioDevice();
    const int chans = dev != nullptr ? juce::jlimit (2, 16, dev->getActiveOutputChannels().countNumberOfSetBits()) : 2;
    meters.resize ((size_t) chans, 0.0f);
    peaks.resize ((size_t) chans, 0.0f);
    peakHold.resize ((size_t) chans, 0);
    for (int ch = 0; ch < chans; ++ch)
    {
        const float pk = controller.audio().takePeak (ch);
        auto& m = meters[(size_t) ch];
        m = std::max (pk, m * 0.82f);
        if (pk >= peaks[(size_t) ch]) { peaks[(size_t) ch] = pk; peakHold[(size_t) ch] = 25; }
        else if (--peakHold[(size_t) ch] <= 0) peaks[(size_t) ch] *= 0.9f;
    }
    repaint();
}

void ActiveCuesPanel::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
    auto area = getLocalBounds();
    auto meterCard = area.removeFromBottom (176);
    area.removeFromBottom (10);

    // ---- Karte: laufende Cues
    drawCard (g, area.toFloat(), 10.0f);
    auto r = area.reduced (12, 10);
    auto head = r.removeFromTop (20);
    drawCaption (g, tr ("Laufende Cues"), head);
    if (! entries.empty())
    {
        g.setColour (colours::running);
        g.setFont (uiFont (12.0f, Weight::Bold));
        g.drawText (juce::String ((int) entries.size()), head, juce::Justification::centredRight);
    }
    r.removeFromTop (8);
    if (entries.empty())
    {
        g.setColour (colours::textFaint);
        g.setFont (uiFont (14.0f));
        g.drawText (tr ("Keine Cues aktiv"), r.withHeight (60), juce::Justification::centred);
    }
    for (auto& e : entries)
    {
        if (r.getHeight() < 64) break;
        auto row = r.removeFromTop (64);
        r.removeFromTop (6);
        const auto& ri = e.info;
        juce::Colour state = ri.phase == RunPhase::Paused ? colours::paused : ri.phase == RunPhase::PreWait ? colours::preWait
                           : ri.phase == RunPhase::PostWait ? colours::textDim : colours::running;
        if (ri.panicking) state = colours::panic;

        g.setColour (colours::panelLight);
        g.fillRoundedRectangle (row.toFloat(), 7.0f);
        g.setColour (state.withAlpha (0.9f));
        g.fillRoundedRectangle (row.removeFromLeft (4).toFloat(), 2.0f);
        auto inner = row.reduced (10, 8);
        e.stopBtn = inner.removeFromRight (28).withSizeKeepingCentre (28, 28).withY (inner.getY());
        inner.removeFromRight (4);
        e.pauseBtn = inner.removeFromRight (28).withSizeKeepingCentre (28, 28).withY (inner.getY());
        inner.removeFromRight (6);
        for (auto [b, ic] : { std::pair<juce::Rectangle<int>, Icon> { e.pauseBtn, ri.phase == RunPhase::Paused ? Icon::Start : Icon::Pause },
                              std::pair<juce::Rectangle<int>, Icon> { e.stopBtn, Icon::Stop } })
        {
            g.setColour (colours::panelHover);
            g.fillRoundedRectangle (b.toFloat(), 6.0f);
            icons::draw (g, ic, b.toFloat().reduced (8.0f), colours::text);
        }

        auto top = inner.removeFromTop (20);
        icons::draw (g, icons::iconFor (e.type), top.removeFromLeft (18).toFloat().reduced (1.0f), icons::colourFor (e.type));
        top.removeFromLeft (6);
        g.setColour (colours::text);
        g.setFont (uiFont (14.5f, Weight::Bold));
        const int numW = e.number.isEmpty() ? 0 : juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), e.number) + 8;
        g.drawText (e.number, top.removeFromLeft (numW), juce::Justification::centredLeft);
        g.setFont (uiFont (14.5f));
        g.drawText (e.name, top, juce::Justification::centredLeft, true);

        // Zeiten und Fortschritt
        juce::String left, right;
        float frac = 0.0f;
        if (ri.phase == RunPhase::PreWait) { left = tr ("Pre-Wait"); right = formatTime (ri.preWaitRemaining); }
        else if (ri.phase == RunPhase::PostWait) { left = tr ("Post-Wait"); right = formatTime (ri.postWaitRemaining); }
        else
        {
            left = formatTime (ri.actionElapsed);
            if (std::isfinite (ri.actionDuration) && ri.actionDuration > 0)
            {
                frac = (float) juce::jlimit (0.0, 1.0, ri.actionElapsed / ri.actionDuration);
                right = "-" + formatTime (std::max (0.0, ri.actionDuration - ri.actionElapsed));
            }
            else right = juce::String::fromUTF8 ("∞");
        }
        auto times = inner.removeFromTop (18);
        g.setFont (monoFont (12.5f));
        g.setColour (colours::textDim);
        g.drawText (left, times, juce::Justification::centredLeft);
        g.setFont (monoFont (14.0f, true));
        g.setColour (state);
        g.drawText (right, times, juce::Justification::centredRight);
        auto bar = inner.removeFromBottom (4).toFloat();
        g.setColour (colours::field);
        g.fillRoundedRectangle (bar, 2.0f);
        g.setColour (state);
        g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * frac), 2.0f);
    }

    // ---- Karte: Pegel
    drawCard (g, meterCard.toFloat(), 10.0f);
    auto m = meterCard.reduced (12, 10);
    drawCaption (g, tr ("Ausgänge"), m.removeFromTop (20));
    m.removeFromTop (6);
    auto labels = m.removeFromBottom (16);
    auto scale = m.removeFromLeft (26);
    const int n = (int) meters.size();
    if (n == 0) return;
    const int gap = 4;
    const int w = juce::jlimit (6, 30, (m.getWidth() - gap * (n - 1)) / n);
    m = m.withSizeKeepingCentre (std::min (m.getWidth(), n * (w + gap) - gap), m.getHeight());
    scale = scale.withX (m.getX() - scale.getWidth() - 2);
    auto toY = [&] (double db) { return (float) m.getBottom() - (float) juce::jlimit (0.0, 1.0, (db + 60.0) / 60.0) * (float) m.getHeight(); };
    g.setFont (monoFont (10.0f));
    for (int db : { 0, -6, -12, -24, -48 })
    {
        const float y = toY (db);
        g.setColour (colours::textFaint);
        g.drawText (juce::String (db), scale.getX(), (int) y - 6, scale.getWidth() - 4, 12, juce::Justification::centredRight);
        g.setColour (colours::outline.withAlpha (0.6f));
        g.drawHorizontalLine ((int) y, (float) m.getX(), (float) m.getX() + (float) n * (float) (w + gap));
    }
    const int segments = 30;
    const float segH = (float) m.getHeight() / segments;
    for (int ch = 0; ch < n; ++ch)
    {
        const float x = (float) m.getX() + (float) ch * (float) (w + gap);
        const double db = gainToDb (meters[(size_t) ch]);
        const float level = (float) juce::jlimit (0.0, 1.0, (db + 60.0) / 60.0);
        for (int s = 0; s < segments; ++s)
        {
            const float segLevel = (float) (s + 1) / segments;
            const double segDb = -60.0 + 60.0 * segLevel;
            juce::Colour col = segDb > -3.0 ? colours::panic : segDb > -12.0 ? colours::preWait : juce::Colour (0xff4ade80);
            const bool lit = segLevel <= level + 1e-4f;
            g.setColour (lit ? col : col.withAlpha (0.09f));
            g.fillRect (x, (float) m.getBottom() - (float) (s + 1) * segH + 1.0f, (float) w, segH - 1.5f);
        }
        const double pdb = gainToDb (peaks[(size_t) ch]);
        if (pdb > -60.0)
        {
            g.setColour (pdb > -3.0 ? colours::panic : colours::text);
            g.fillRect (x, toY (pdb) - 1.0f, (float) w, 2.0f);
        }
        g.setColour (colours::textFaint);
        g.setFont (monoFont (10.0f));
        g.drawText (juce::String (ch + 1), (int) x - 6, labels.getY(), w + 12, labels.getHeight(), juce::Justification::centred);
    }
}

void ActiveCuesPanel::mouseDown (const juce::MouseEvent& e)
{
    for (auto& en : entries)
    {
        if (en.stopBtn.contains (e.getPosition())) { controller.stopCue (en.cue); return; }
        if (en.pauseBtn.contains (e.getPosition())) { controller.pauseOrResumeCue (en.cue); return; }
    }
    for (auto& en : entries)
        if (en.pauseBtn.getY() - 8 <= e.y && e.y <= en.pauseBtn.getY() + 56)
            selection.setSingle (en.cue);
}

juce::String ActiveCuesPanel::getTooltip ()
{
    const auto p = getMouseXYRelative();
    for (auto& en : entries)
    {
        if (en.stopBtn.contains (p)) return tr ("Diesen Cue sofort stoppen");
        if (en.pauseBtn.contains (p))
            return en.info.phase == RunPhase::Paused ? tr ("Diesen Cue fortsetzen") : tr ("Diesen Cue pausieren");
        if (en.pauseBtn.getY() - 8 <= p.y && p.y <= en.pauseBtn.getY() + 56)
            return tr ("Laufender Cue mit verstrichener und verbleibender Zeit – Klick wählt ihn aus");
    }
    if (p.y >= getHeight() - 176) return tr ("Pegel der Geräteausgänge (Spitzenwert bleibt kurz stehen)");
    return {};
}

// ===================================================================== Cue-Cart

CartView::CartView (app::ShowController& c, Selection& s) : controller (c), selection (s)
{
    startTimerHz (20);
}

juce::Rectangle<int> CartView::cellBounds (int row, int col, int rows, int cols) const
{
    auto r = getLocalBounds().reduced (10);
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
    g.fillAll (colours::panel);
    app::ShowController::Guard gl (controller.modelLock());
    const Cue* cart = controller.workspace().find (selection.list);
    if (cart == nullptr) return;
    auto running = controller.engine().running (controller.now());
    for (int rr = 0; rr < cart->cart.rows; ++rr)
        for (int cc = 0; cc < cart->cart.columns; ++cc)
        {
            auto b = cellBounds (rr, cc, cart->cart.rows, cart->cart.columns).reduced (5).toFloat();
            const Cue* c = nullptr;
            for (auto& ch : cart->children)
                if (ch->cartRow == rr && ch->cartColumn == cc) c = ch.get();
            if (c == nullptr)
            {
                g.setColour (colours::outline.withAlpha (0.7f));
                juce::Path dashed;
                dashed.addRoundedRectangle (b.reduced (1.0f), 10.0f);
                const float dashes[] = { 5.0f, 5.0f };
                juce::PathStrokeType (1.0f).createDashedStroke (dashed, dashed, dashes, 2);
                g.fillPath (dashed);
                icons::draw (g, Icon::Plus, b.withSizeKeepingCentre (22, 22), colours::textFaint.withAlpha (0.6f));
                continue;
            }
            const juce::Colour base = c->color.isSet() ? juce::Colour (c->color.r, c->color.g, c->color.b) : icons::colourFor (c->type);
            const RunInfo* ri = nullptr;
            for (auto& r : running) if (r.cue == c->id) ri = &r;
            if (ri != nullptr)
                juce::DropShadow (base.withAlpha (0.5f), 16, {}).drawForRectangle (g, b.toNearestInt().reduced (4));
            g.setGradientFill (juce::ColourGradient (base.withAlpha (ri != nullptr ? 0.55f : 0.28f).withMultipliedBrightness (0.9f), 0.0f, b.getY(),
                                                     colours::panelLight, 0.0f, b.getBottom(), false));
            g.fillRoundedRectangle (b, 10.0f);
            g.setColour (selection.contains (c->id) ? colours::accent : base.withAlpha (ri != nullptr ? 1.0f : 0.5f));
            g.drawRoundedRectangle (b.reduced (0.5f), 10.0f, selection.contains (c->id) || ri != nullptr ? 2.0f : 1.0f);

            auto inner = b.reduced (12.0f, 10.0f);
            auto top = inner.removeFromTop (20.0f);
            icons::draw (g, icons::iconFor (c->type), top.removeFromLeft (18.0f), base.brighter (0.3f));
            top.removeFromLeft (6.0f);
            g.setColour (colours::text.withAlpha (0.85f));
            g.setFont (monoFont (13.0f, true));
            g.drawText (juce::String::fromUTF8 (c->number.c_str()), top, juce::Justification::centredLeft);
            if (! c->hotkey.empty())
            {
                const auto hk = juce::String::fromUTF8 (c->hotkey.c_str()).toUpperCase();
                g.setFont (uiFont (11.5f, Weight::Bold));
                const float w = (float) juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), hk) + 12.0f;
                auto badge = top.removeFromRight (w).withSizeKeepingCentre (w, 18.0f);
                g.setColour (juce::Colours::black.withAlpha (0.35f));
                g.fillRoundedRectangle (badge, 4.0f);
                g.setColour (colours::text);
                g.drawText (hk, badge, juce::Justification::centred);
            }
            auto bottom = inner.removeFromBottom (18.0f);
            g.setColour (colours::text);
            g.setFont (uiFont (18.0f, Weight::Bold));
            g.drawFittedText (juce::String::fromUTF8 (c->displayName().c_str()), inner.toNearestInt(), juce::Justification::centred, 3);
            if (ri != nullptr && std::isfinite (ri->actionDuration) && ri->actionDuration > 0)
            {
                const float frac = (float) juce::jlimit (0.0, 1.0, ri->actionElapsed / ri->actionDuration);
                auto bar = bottom.removeFromBottom (5.0f);
                g.setColour (juce::Colours::black.withAlpha (0.35f));
                g.fillRoundedRectangle (bar, 2.5f);
                g.setColour (colours::text);
                g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * frac), 2.5f);
                g.setFont (monoFont (12.0f, true));
                g.drawText ("-" + formatTime (ri->actionDuration - ri->actionElapsed), bottom.translated (0, -2), juce::Justification::centredRight);
            }
            else
            {
                g.setColour (colours::textDim);
                g.setFont (monoFont (12.0f));
                g.drawText (formatTime (c->actionDuration()), bottom, juce::Justification::centredRight);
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
    });
}

// ===================================================================== Statuszeile

StatusBar::StatusBar (app::ShowController& c) : controller (c)
{
    startTimerHz (2);
    timerCallback();
}

void StatusBar::timerCallback ()
{
    if (auto* d = controller.devices().getCurrentAudioDevice())
        device = d->getTypeName() + ": " + d->getName() + "   " + juce::String (d->getCurrentSampleRate() / 1000.0, 1) + " kHz   "
                 + juce::String (d->getCurrentBufferSizeSamples()) + tr (" Samples   CPU ") + juce::String (juce::roundToInt (controller.cpuLoad() * 100.0)) + " %";
    else
        device = controller.lostDevice().isEmpty() ? tr ("Kein Audiogerät – interner Takt")
                                                    : tr ("AUDIOGERÄT FEHLT: ") + controller.lostDevice() + tr (" – kein Ton");
    workspace = controller.title();
    if (tick++ % 4 == 0)
    {
        int n = 0, cues = 0;
        app::ShowController::Guard g (controller.modelLock());
        auto& w = controller.workspace();
        w.forEach ([&] (Cue& c)
        {
            if (c.type != CueType::CueList && c.type != CueType::CueCart) ++cues;
            if (isMediaCue (c.type)) { if (! controller.host().brokenReason (c).empty()) ++n; }
            else if (needsCueTarget (c.type) && w.find (controller.engine().effectiveTarget (c)) == nullptr) ++n;
        });
        problems = n;
        cueCount = cues;
        listCount = (int) w.lists.size();
        const DayKey today = todayKey();
        if (auto next = nextScheduledShow (w.settings.schedule, today, secondsOfDay()))
            nextShow = nextShowText (*next, today);
        else
            nextShow.clear();
    }
    repaint();
}

void StatusBar::paint (juce::Graphics& g)
{
    g.fillAll (colours::panel);
    g.setColour (colours::outline);
    g.drawHorizontalLine (0, 0.0f, (float) getWidth());
    auto r = getLocalBounds().reduced (12, 0);
    g.setFont (uiFont (13.0f));

    auto right = r.removeFromRight (360);
    auto prob = right.removeFromRight (160);
    problemArea = prob;
    workspaceArea = right;
    backupArea = overrideArea = scheduleArea = {};
    icons::draw (g, problems > 0 ? Icon::Warning : Icon::Arm, prob.removeFromLeft (16).toFloat().withSizeKeepingCentre (14, 14),
                 problems > 0 ? colours::preWait : colours::running);
    prob.removeFromLeft (6);
    g.setColour (problems > 0 ? colours::preWait : colours::textDim);
    g.drawText (problems == 0 ? tr ("Keine Probleme") : (problems == 1 ? tr ("1 Problem") : juce::String (problems) + tr (" Probleme")), prob, juce::Justification::centredLeft);
    g.setColour (colours::textDim);
    g.drawText (workspace, right.withTrimmedRight (18), juce::Justification::centredRight, true);

    // Backup-Rolle: Bereitschaft (blau), wartet auf Hauptrechner (gelb), aktiv nach Übernahme (rot)
    using BS = app::ShowController::BackupState;
    if (const auto bs = controller.backupState(); bs != BS::Off)
    {
        auto b = r.removeFromRight (230);
        backupArea = b;
        const auto col = bs == BS::Active ? colours::panic : bs == BS::Standby ? colours::paused : colours::preWait;
        g.setColour (col.withAlpha (bs == BS::Active ? 1.0f : 0.22f));
        g.fillRoundedRectangle (b.toFloat().reduced (4.0f, 5.0f), 4.0f);
        g.setColour (bs == BS::Active ? juce::Colours::white : col);
        g.drawText (bs == BS::Active ? tr ("BACKUP AKTIV") : bs == BS::Standby ? tr ("Backup bereit (stumm)") : tr ("Wartet auf Hauptrechner (Ton an)"),
                    b, juce::Justification::centred);
        r.removeFromRight (8);
    }
    if (controller.control().overrides.any())
    {
        auto ov = r.removeFromRight (150);
        overrideArea = ov;
        g.setColour (colours::panic);
        g.fillRoundedRectangle (ov.toFloat().reduced (0.0f, 5.0f), 4.0f);
        g.setColour (juce::Colours::white);
        g.drawText (tr ("ÜBERSTEUERT"), ov, juce::Justification::centred);
    }
    if (nextShow.isNotEmpty())
    {
        auto sc = r.removeFromRight (190);
        scheduleArea = sc;
        icons::draw (g, Icon::Clock, sc.removeFromLeft (16).toFloat().withSizeKeepingCentre (14, 14), colours::accent);
        sc.removeFromLeft (6);
        g.setColour (colours::text);
        g.drawText (tr ("Spielplan: ") + nextShow, sc, juce::Justification::centredLeft, true);
        r.removeFromRight (8);
    }
    // Mitte: Anzahl Cues und Listen (wie die Fußzeile in QLab)
    g.setColour (colours::textDim);
    g.drawText (juce::String (cueCount) + (cueCount == 1 ? tr (" Cue in ") : tr (" Cues in ")) + juce::String (listCount)
                    + (listCount == 1 ? tr (" Liste") : tr (" Listen")),
                r.withSizeKeepingCentre (260, r.getHeight()), juce::Justification::centred);
    countArea = r.withSizeKeepingCentre (260, r.getHeight());
    auto dev = r.removeFromLeft (std::max (0, r.getWidth() / 2 - 140));
    deviceArea = dev;
    g.setColour (controller.devices().getCurrentAudioDevice() != nullptr ? colours::running : colours::preWait);
    g.fillEllipse (dev.removeFromLeft (8).toFloat().withSizeKeepingCentre (7, 7));
    dev.removeFromLeft (8);
    g.setColour (colours::textDim);
    g.drawText (device, dev, juce::Justification::centredLeft, true);
}

juce::String StatusBar::getTooltip ()
{
    const auto p = getMouseXYRelative();
    using BS = app::ShowController::BackupState;
    if (problemArea.contains (p))
        return problems == 0 ? tr ("Alle Mediendateien und Ziele sind vorhanden. Klick öffnet Status, Warnungen und Protokoll.")
                             : tr ("Cues mit fehlender Datei oder fehlendem Ziel. Klick öffnet Status, Warnungen und Protokoll mit den Einzelheiten.");
    if (backupArea.contains (p))
    {
        const auto bs = controller.backupState();
        return bs == BS::Active ? tr ("Der Hauptrechner ist ausgefallen; dieser Backup-Rechner spielt Ton und Licht.")
             : bs == BS::Standby ? tr ("Backup-Rechner in Bereitschaft: läuft mit, bleibt aber stumm, bis der Hauptrechner ausfällt.")
                                 : tr ("Backup-Rechner hat noch kein Lebenszeichen vom Hauptrechner empfangen und bleibt deshalb hörbar.");
    }
    if (overrideArea.contains (p))
        return tr ("Mindestens eine Ausgabeart (MIDI, Netzwerk, Timecode oder DMX) ist stummgeschaltet – Fenster → Übersteuerungen.");
    if (scheduleArea.contains (p))
        return tr ("Nächster automatischer Showstart laut Spielplan. Klick öffnet den Spielplan (Werkzeuge → Spielplan).");
    if (countArea.contains (p)) return tr ("Anzahl der Cues und Cue-Listen in diesem Workspace");
    if (deviceArea.contains (p))
        return controller.devices().getCurrentAudioDevice() != nullptr ? tr ("Aktuelles Audiogerät (grün = geöffnet). Ändern unter Einstellungen → Audiogerät.")
                                                                       : tr ("Kein Audiogerät geöffnet – der Ton bleibt stumm. Einstellungen → Audiogerät.");
    if (workspaceArea.contains (p)) return tr ("Name der geöffneten Workspace-Datei");
    return {};
}
} // namespace avc::ui
