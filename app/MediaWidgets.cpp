// SPDX-License-Identifier: AGPL-3.0-or-later
#include "MediaWidgets.h"

#include <avc/ObjectAudio.h>

namespace avc::ui
{
// ===================================================================== Pegelmatrix

LevelsMatrix::LevelsMatrix (Inspector& i, bool video) : inspector (i), isVideo (video)
{
    reload();
}

void LevelsMatrix::reload ()
{
    app::ShowController::Guard g (inspector.controller.modelLock());
    const Cue* c = inspector.controller.workspace().find (inspector.cueId);
    if (c == nullptr) return;
    const auto& patchId = isVideo ? c->video.patch : c->audio.patch;
    const AudioPatch* p = inspector.controller.workspace().findPatch (patchId);
    numOut = p != nullptr ? p->cueOutputs : 2;
    outNames = p != nullptr ? p->outputNames : std::vector<std::string> {};
    numIn = isVideo ? 0 : std::clamp (c->audio.fileChannels > 0 ? c->audio.fileChannels : 2, 1, media::kMaxFileChannels);
    mainDb = isVideo ? c->video.mainDb : c->audio.mainDb;
    const auto& outs = isVideo ? c->video.outputDb : c->audio.outputDb;
    outDb.assign ((size_t) numOut, 0.0);
    for (int o = 0; o < numOut && o < (int) outs.size(); ++o) outDb[(size_t) o] = outs[(size_t) o];
    xp.assign ((size_t) numIn, std::vector<double> ((size_t) numOut, kSilentDb));
    if (! isVideo)
    {
        if (c->audio.crosspoints.empty())
        {
            if (numIn == 1) { xp[0][0] = 0.0; if (numOut > 1) xp[0][1] = 0.0; }
            else for (int k = 0; k < std::min (numIn, numOut); ++k) xp[(size_t) k][(size_t) k] = 0.0;
        }
        else
            for (auto& x : c->audio.crosspoints)
                if (x.input >= 0 && x.input < numIn && x.output >= 0 && x.output < numOut)
                    xp[(size_t) x.input][(size_t) x.output] = x.db;
    }
    setSize (getWidth(), preferredHeight());
    repaint();
}

int LevelsMatrix::preferredHeight () const { return (2 + numIn) * kCellH + 8; }

juce::Rectangle<int> LevelsMatrix::cellBounds (Cell c) const
{
    const int x = kLabelW + (c.col + 1) * kCellW;
    const int y = kCellH + (c.row + 1) * kCellH;
    return { x, y, kCellW - 2, kCellH - 2 };
}

LevelsMatrix::Cell LevelsMatrix::cellAt (juce::Point<int> p) const
{
    Cell c;
    if (p.x < kLabelW || p.y < kCellH) return c;
    c.col = (p.x - kLabelW) / kCellW - 1;
    c.row = (p.y - kCellH) / kCellH - 1;
    if (c.col >= numOut || c.row >= numIn) return {};
    return c;
}

double LevelsMatrix::valueOf (Cell c) const
{
    if (c.row == -1) return c.col < 0 ? mainDb : outDb[(size_t) c.col];
    return xp[(size_t) c.row][(size_t) c.col];
}

void LevelsMatrix::setValue (Cell cell, double db, bool merge)
{
    if (inspector.controller.showMode) return;
    db = std::isfinite (db) ? juce::jlimit (-150.0, 24.0, db) : kSilentDb;
    const bool vid = isVideo;
    const int nIn = numIn, nOut = numOut;
    auto matrix = xp;
    if (cell.row >= 0) matrix[(size_t) cell.row][(size_t) cell.col] = db;
    inspector.write (tr ("Pegel ändern"), [=] (Cue& c)
    {
        if (cell.row == -1 && cell.col == -1)
        {
            (vid ? c.video.mainDb : c.audio.mainDb) = db;
            return;
        }
        if (cell.row == -1)
        {
            auto& outs = vid ? c.video.outputDb : c.audio.outputDb;
            if ((int) outs.size() <= cell.col) outs.resize ((size_t) cell.col + 1, 0.0);
            outs[(size_t) cell.col] = db;
            return;
        }
        // Matrix: komplette Matrix ausdrücklich speichern
        c.audio.crosspoints.clear();
        for (int i = 0; i < nIn; ++i)
            for (int o = 0; o < nOut; ++o)
                if (std::isfinite (matrix[(size_t) i][(size_t) o]))
                    c.audio.crosspoints.push_back ({ i, o, matrix[(size_t) i][(size_t) o] });
    }, merge ? this : nullptr);
    reload();
}

void LevelsMatrix::paint (juce::Graphics& g)
{
    g.setFont (uiFont (12.0f));
    g.setColour (colours::textDim);
    for (int o = -1; o < numOut; ++o)
    {
        auto r = juce::Rectangle<int> (kLabelW + (o + 1) * kCellW, 0, kCellW - 2, kCellH);
        juce::String t = o < 0 ? tr ("Haupt") : (o < (int) outNames.size() && ! outNames[(size_t) o].empty()
                                                     ? juce::String::fromUTF8 (outNames[(size_t) o].c_str()) : juce::String (o + 1));
        g.drawText (t, r, juce::Justification::centred, true);
    }
    for (int i = -1; i < numIn; ++i)
    {
        auto r = juce::Rectangle<int> (0, kCellH + (i + 1) * kCellH, kLabelW - 6, kCellH);
        g.setColour (colours::textDim);
        g.drawText (i < 0 ? tr ("Pegel") : tr ("Kanal ") + juce::String (i + 1), r, juce::Justification::centredRight);
        for (int o = -1; o < numOut; ++o)
        {
            Cell c { i, o };
            if (! c.valid()) continue;
            auto b = cellBounds (c);
            const double v = valueOf (c);
            const bool on = std::isfinite (v);
            g.setColour (i < 0 ? colours::panelLight : (on ? colours::accent.withAlpha (0.35f) : colours::background));
            g.fillRoundedRectangle (b.toFloat(), 3.0f);
            g.setColour (colours::outline);
            g.drawRoundedRectangle (b.toFloat(), 3.0f, 1.0f);
            g.setColour (on ? colours::text : colours::textDim);
            g.drawText (formatDb (v), b, juce::Justification::centred);
        }
    }
}

void LevelsMatrix::mouseDown (const juce::MouseEvent& e)
{
    dragCell = cellAt (e.getPosition());
    if (! dragCell.valid()) return;
    dragStartDb = valueOf (dragCell);
    if (e.mods.isAltDown())
    {
        setValue (dragCell, std::isfinite (dragStartDb) ? kSilentDb : 0.0, false);
        dragCell = {};
    }
}

void LevelsMatrix::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragCell.valid()) return;
    const double start = std::isfinite (dragStartDb) ? dragStartDb : -60.0;
    double v = start - e.getDistanceFromDragStartY() * (e.mods.isShiftDown() ? 0.1 : 0.5);
    v = std::round (v * 10.0) / 10.0;
    if (v < -60.0) v = kSilentDb;
    if (v > 0.0 && start <= 0.0) v = 0.0; // Ziehen stoppt bei 0 dB (eintippen erlaubt mehr)
    setValue (dragCell, v, true);
}

void LevelsMatrix::mouseUp (const juce::MouseEvent&) { dragCell = {}; }

void LevelsMatrix::mouseDoubleClick (const juce::MouseEvent& e)
{
    const Cell c = cellAt (e.getPosition());
    if (! c.valid() || inspector.controller.showMode) return;
    editor = std::make_unique<juce::TextEditor>();
    editor->setBounds (cellBounds (c));
    editor->setText (formatDb (valueOf (c)), false);
    editor->selectAll();
    editor->setJustification (juce::Justification::centred);
    addAndMakeVisible (*editor);
    editor->grabKeyboardFocus();
    auto done = [this, c] (bool apply)
    {
        if (editor == nullptr) return;
        double v;
        if (apply && parseDb (editor->getText(), v))
            setValue (c, v, false);
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<LevelsMatrix> (this)] { if (safe) safe->editor.reset(); });
    };
    editor->onReturnKey = [done] { done (true); };
    editor->onFocusLost = [done] { done (true); };
    editor->onEscapeKey = [done] { done (false); };
}

// ===================================================================== Objekt-Audio (Raum)

RoomView::RoomView (Inspector& i) : inspector (i) {}

void RoomView::reload ()
{
    app::ShowController::Guard g (inspector.controller.modelLock());
    const Cue* c = inspector.controller.workspace().find (inspector.cueId);
    if (c == nullptr) return;
    const AudioPatch* p = inspector.controller.workspace().findPatch (c->audio.patch);
    speakers.clear();
    speakerNames.clear();
    const int n = p != nullptr ? p->cueOutputs : 2;
    for (int o = 0; o < n; ++o)
    {
        speakers.push_back (p != nullptr ? speakerPosition (*p, o) : defaultSpeakerPosition (o, n));
        speakerNames.push_back (p != nullptr && o < (int) p->outputNames.size() && ! p->outputNames[(size_t) o].empty()
                                    ? p->outputNames[(size_t) o] : std::to_string (o + 1));
    }
    objects = c->audio.objects.empty() ? defaultObjects (std::max (1, c->audio.fileChannels)) : c->audio.objects;
    spread = c->audio.objectSpread;
    repaint();
}

juce::Rectangle<float> RoomView::room () const
{
    const float side = (float) std::min (getWidth(), getHeight()) - 24.0f;
    return getLocalBounds().toFloat().withSizeKeepingCentre (side, side);
}

juce::Point<float> RoomView::toScreen (double x, double y) const
{
    const auto r = room();
    return { r.getCentreX() + (float) x * r.getWidth() * 0.5f, r.getCentreY() - (float) y * r.getHeight() * 0.5f };
}

void RoomView::paint (juce::Graphics& g)
{
    const auto r = room();
    g.setColour (colours::panelLight);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
    g.drawLine (r.getCentreX(), r.getY(), r.getCentreX(), r.getBottom(), 0.5f);
    g.drawLine (r.getX(), r.getCentreY(), r.getRight(), r.getCentreY(), 0.5f);
    g.setColour (colours::textDim);
    g.setFont (uiFont (11.0f));
    g.drawText (tr ("Vorn / Bühne"), r.withHeight (16.0f).translated (0, 2), juce::Justification::centred);

    for (size_t k = 0; k < speakers.size(); ++k)
    {
        const auto p = toScreen (speakers[k].x, speakers[k].y);
        g.setColour (colours::textDim);
        g.fillRect (juce::Rectangle<float> (14.0f, 14.0f).withCentre (p));
        g.setColour (colours::background);
        g.setFont (monoFont (10.0f));
        g.drawText (juce::String::fromUTF8 (speakerNames[k].c_str()).substring (0, 2), juce::Rectangle<float> (14.0f, 14.0f).withCentre (p), juce::Justification::centred);
    }
    for (size_t k = 0; k < objects.size(); ++k)
    {
        const auto p = toScreen (objects[k].x, objects[k].y);
        const float halo = 10.0f + (float) spread * r.getWidth() * 0.25f;
        g.setColour (colours::accent.withAlpha (0.18f));
        g.fillEllipse (juce::Rectangle<float> (halo * 2.0f, halo * 2.0f).withCentre (p));
        g.setColour ((int) k == dragging ? colours::running : colours::accent);
        g.fillEllipse (juce::Rectangle<float> (16.0f, 16.0f).withCentre (p));
        g.setColour (colours::text);
        g.setFont (uiFont (12.0f));
        const auto name = objects[k].name.empty() ? tr ("Objekt ") + juce::String ((int) k + 1) : juce::String::fromUTF8 (objects[k].name.c_str());
        g.drawText (name, juce::Rectangle<float> (120.0f, 16.0f).withPosition (p.x + 11.0f, p.y - 8.0f), juce::Justification::centredLeft);
    }
}

void RoomView::mouseDown (const juce::MouseEvent& e)
{
    dragging = -1;
    float best = 14.0f;
    for (size_t k = 0; k < objects.size(); ++k)
    {
        const float d = toScreen (objects[k].x, objects[k].y).getDistanceFrom (e.position);
        if (d < best) { best = d; dragging = (int) k; }
    }
    repaint();
}

void RoomView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging >= 0 && ! inspector.controller.showMode)
        moveObject (dragging, e.position);
}

void RoomView::mouseUp (const juce::MouseEvent&)
{
    dragging = -1;
    repaint();
}

void RoomView::moveObject (int index, juce::Point<float> pos)
{
    const auto r = room();
    const double x = juce::jlimit (-1.0, 1.0, (double) ((pos.x - r.getCentreX()) / (r.getWidth() * 0.5f)));
    const double y = juce::jlimit (-1.0, 1.0, (double) ((r.getCentreY() - pos.y) / (r.getHeight() * 0.5f)));
    objects[(size_t) index].x = x;
    objects[(size_t) index].y = y;
    repaint();
    const auto all = objects;
    // Während des Ziehens ein Rückgängig-Schritt (gleicher Merge-Schlüssel)
    inspector.write (tr ("Objekt verschieben"), [all] (Cue& c) { c.audio.objects = all; }, this, false);
}

// ===================================================================== 2D-Pfad (Fade-Cue)

PathEditor::PathEditor (Inspector& i) : inspector (i)
{
    for (auto* b : { &circle, &clear, &reverse }) addAndMakeVisible (*b);
    circle.onClick = [this]
    {
        points.clear();
        for (int k = 0; k <= 32; ++k)
        {
            const double a = juce::MathConstants<double>::twoPi * k / 32.0;
            points.push_back ({ std::sin (a) * rangeX * 0.6, std::cos (a) * rangeY * 0.6 });
        }
        commit (tr ("Kreis als Pfad"), false);
    };
    clear.onClick = [this] { points.clear(); commit (tr ("Pfad löschen"), false); };
    reverse.onClick = [this] { std::reverse (points.begin(), points.end()); commit (tr ("Pfad umkehren"), false); };
}

void PathEditor::reload ()
{
    {
        app::ShowController::Guard g (inspector.controller.modelLock());
        auto& w = inspector.controller.workspace();
        const Cue* c = w.find (inspector.cueId);
        if (c == nullptr) return;
        points = c->fade.path;
        objects = c->fade.pathX.kind == ParamId::Kind::ObjectX;
        rangeX = 960.0;
        rangeY = 540.0;
        if (objects) rangeX = rangeY = 1.0;
        else if (const Cue* t = w.find (inspector.controller.engine().effectiveTarget (*c)))
        {
            // halbe Stage-Größe des Ziels
            const std::string& st = t->type == CueType::Text ? t->text.stage : t->video.stage;
            for (auto& s : w.settings.stages)
                if (s.id == st) { rangeX = s.width * 0.5; rangeY = s.height * 0.5; }
        }
    }
    repaint();
}

void PathEditor::resized ()
{
    auto r = getLocalBounds().removeFromBottom (28);
    const int w = (r.getWidth() - 12) / 3;
    circle.setBounds (r.removeFromLeft (w)); r.removeFromLeft (6);
    reverse.setBounds (r.removeFromLeft (w)); r.removeFromLeft (6);
    clear.setBounds (r);
}

juce::Rectangle<float> PathEditor::area () const
{
    auto r = getLocalBounds().withTrimmedBottom (36).toFloat().reduced (6.0f);
    // Seitenverhältnis des Wertebereichs
    const float aspect = (float) (rangeX / rangeY);
    return r.getAspectRatio() > aspect ? r.withSizeKeepingCentre (r.getHeight() * aspect, r.getHeight())
                                       : r.withSizeKeepingCentre (r.getWidth(), r.getWidth() / aspect);
}

juce::Point<float> PathEditor::toScreen (std::array<double, 2> p) const
{
    const auto r = area();
    // Video: y nach unten (Pixel), Objekt-Audio: y = 1 vorn (oben)
    const double ny = objects ? -p[1] / rangeY : p[1] / rangeY;
    return { r.getCentreX() + (float) (p[0] / rangeX) * r.getWidth() * 0.5f, r.getCentreY() + (float) ny * r.getHeight() * 0.5f };
}

std::array<double, 2> PathEditor::toValue (juce::Point<float> s) const
{
    const auto r = area();
    const double x = juce::jlimit (-1.0, 1.0, (double) ((s.x - r.getCentreX()) / (r.getWidth() * 0.5f)));
    double y = juce::jlimit (-1.0, 1.0, (double) ((s.y - r.getCentreY()) / (r.getHeight() * 0.5f)));
    if (objects) y = -y;
    return { x * rangeX, y * rangeY };
}

int PathEditor::hit (juce::Point<float> s) const
{
    for (int k = (int) points.size() - 1; k >= 0; --k)
        if (toScreen (points[(size_t) k]).getDistanceFrom (s) < 9.0f) return k;
    return -1;
}

void PathEditor::paint (juce::Graphics& g)
{
    const auto r = area();
    g.setColour (colours::panelLight);
    g.fillRoundedRectangle (r, 4.0f);
    g.setColour (colours::outline);
    g.drawRoundedRectangle (r, 4.0f, 1.0f);
    g.drawLine (r.getCentreX(), r.getY(), r.getCentreX(), r.getBottom(), 0.5f);
    g.drawLine (r.getX(), r.getCentreY(), r.getRight(), r.getCentreY(), 0.5f);
    g.setColour (colours::textDim);
    g.setFont (uiFont (11.0f));
    g.drawText (objects ? tr ("Raum (vorn oben)") : tr ("Stage"), r.reduced (6.0f, 4.0f), juce::Justification::topLeft);
    if (points.empty())
    {
        g.drawText (tr ("Klicken, um Punkte zu setzen"), r, juce::Justification::centred);
        return;
    }
    juce::Path path;
    path.startNewSubPath (toScreen (points[0]));
    for (size_t k = 1; k < points.size(); ++k) path.lineTo (toScreen (points[k]));
    g.setColour (colours::accent);
    g.strokePath (path, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    for (size_t k = 0; k < points.size(); ++k)
    {
        const auto p = toScreen (points[k]);
        g.setColour (k == 0 ? colours::running : (int) k == dragging ? colours::text : colours::accent);
        g.fillEllipse (juce::Rectangle<float> (k == 0 ? 12.0f : 8.0f, k == 0 ? 12.0f : 8.0f).withCentre (p));
    }
}

void PathEditor::mouseDown (const juce::MouseEvent& e)
{
    if (inspector.controller.showMode || ! area().contains (e.position)) return;
    dragging = hit (e.position);
    if (dragging < 0 && e.getNumberOfClicks() == 1)
    {
        if (points.size() >= 256) return;
        points.push_back (toValue (e.position));
        dragging = (int) points.size() - 1;
        commit (tr ("Pfadpunkt setzen"), false);
    }
    repaint();
}

void PathEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0 || dragging >= (int) points.size()) return;
    points[(size_t) dragging] = toValue (e.position);
    repaint();
    commit (tr ("Pfadpunkt verschieben"), true);
}

void PathEditor::mouseUp (const juce::MouseEvent&) { dragging = -1; repaint(); }

void PathEditor::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int k = hit (e.position);
    if (k < 0 || inspector.controller.showMode) return;
    points.erase (points.begin() + k);
    commit (tr ("Pfadpunkt löschen"), false);
}

void PathEditor::commit (const juce::String& label, bool merge)
{
    const auto pts = points;
    inspector.write (label, [pts] (Cue& c) { c.fade.path = pts; if (pts.size() >= 2) c.fade.usePath = true; }, merge ? this : nullptr, false);
}

// ===================================================================== Eigene Fade-Kurve

CurveEditor::CurveEditor (Inspector& i) : inspector (i)
{
    setTooltip (tr ("Kurve mit der Maus zeichnen; Doppelklick setzt sie auf linear zurück"));
    reload();
}

void CurveEditor::reload ()
{
    FadeParams f;
    {
        app::ShowController::Guard g (inspector.controller.modelLock());
        const Cue* c = inspector.controller.workspace().find (inspector.cueId);
        if (c == nullptr) return;
        f = c->fade;
    }
    active = f.curve == FadeCurve::Custom;
    // Anzeige: die gerade wirksame Kurve (auch vordefinierte), damit man von ihr aus weiterzeichnen kann
    ParamRamp r;
    if (! active) { f.customCurve.clear(); }
    if (active) f.applyCurve (r);
    values.assign ((size_t) kCurveSamples, 0.0);
    for (int k = 0; k < kCurveSamples; ++k)
    {
        const double t = (double) k / (kCurveSamples - 1);
        values[(size_t) k] = active ? r.curveTable[(size_t) k] : shapeCurve (f.curve, t, f.curveShape);
    }
    repaint();
}

void CurveEditor::paint (juce::Graphics& g)
{
    const auto a = area();
    g.setColour (colours::field);
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 4.0f);
    g.setColour (colours::outline);
    for (int k = 1; k < 4; ++k)
    {
        g.drawHorizontalLine ((int) (a.getY() + a.getHeight() * k / 4.0f), a.getX(), a.getRight());
        g.drawVerticalLine ((int) (a.getX() + a.getWidth() * k / 4.0f), a.getY(), a.getBottom());
    }
    juce::Path p;
    for (size_t k = 0; k < values.size(); ++k)
    {
        const float x = a.getX() + a.getWidth() * (float) k / (float) (values.size() - 1);
        const float y = a.getBottom() - a.getHeight() * (float) values[k];
        if (k == 0) p.startNewSubPath (x, y); else p.lineTo (x, y);
    }
    g.setColour (active ? colours::accent : colours::textDim);
    g.strokePath (p, juce::PathStrokeType (2.0f));
    if (! active)
    {
        g.setColour (colours::textDim);
        g.setFont (uiFont (12.0f));
        g.drawText (tr ("zum Zeichnen hineinziehen"), getLocalBounds().reduced (8, 4), juce::Justification::bottomRight);
    }
}

void CurveEditor::drawTo (juce::Point<float> p)
{
    const auto a = area();
    auto toIndex = [&] (float x) { return juce::jlimit (0.0f, (float) (kCurveSamples - 1), (x - a.getX()) / a.getWidth() * (kCurveSamples - 1)); };
    auto toValue = [&] (float y) { return juce::jlimit (0.0, 1.0, (double) ((a.getBottom() - y) / a.getHeight())); };
    const auto from = last.value_or (p);
    const float i0 = toIndex (from.x), i1 = toIndex (p.x);
    const double v0 = toValue (from.y), v1 = toValue (p.y);
    // alle Stützstellen zwischen letzter und aktueller Mausposition setzen (keine Lücken bei schnellen Bewegungen)
    const int lo = (int) std::ceil (std::min (i0, i1)), hi = (int) std::floor (std::max (i0, i1));
    for (int k = lo; k <= hi; ++k)
    {
        const double t = i1 == i0 ? 1.0 : ((double) k - i0) / (double) (i1 - i0);
        values[(size_t) k] = v0 + (v1 - v0) * juce::jlimit (0.0, 1.0, t);
    }
    if (lo > hi) values[(size_t) juce::roundToInt (i1)] = v1;
    last = p;
    active = true;
    repaint();
}

void CurveEditor::commit (bool merge)
{
    const auto v = values;
    inspector.write (tr ("Fade-Kurve zeichnen"), [v] (Cue& c) { c.fade.customCurve = v; c.fade.curve = FadeCurve::Custom; }, merge ? this : nullptr, false);
}

void CurveEditor::mouseDown (const juce::MouseEvent& e)
{
    if (inspector.controller.showMode) return;
    last.reset();
    drawTo (e.position);
}

void CurveEditor::mouseDrag (const juce::MouseEvent& e)
{
    if (inspector.controller.showMode) return;
    drawTo (e.position);
}

void CurveEditor::mouseUp (const juce::MouseEvent&)
{
    if (inspector.controller.showMode || ! last) return;
    last.reset();
    commit (false);
}

void CurveEditor::mouseDoubleClick (const juce::MouseEvent&)
{
    if (inspector.controller.showMode) return;
    for (int k = 0; k < kCurveSamples; ++k) values[(size_t) k] = (double) k / (kCurveSamples - 1);
    commit (false);
}

// ===================================================================== Wellenform

WaveformView::WaveformView (Inspector& i) : inspector (i)
{
    reload();
    startTimerHz (25);
}

void WaveformView::reload ()
{
    {
        app::ShowController::Guard g (inspector.controller.modelLock());
        const Cue* c = inspector.controller.workspace().find (inspector.cueId);
        if (c == nullptr) return;
        file = c->type == CueType::Video ? c->video.file : c->audio.file;
        timing = c->type == CueType::Video ? c->video.timing : c->audio.timing;
        markers.clear();
        for (auto& m : c->markers)
        {
            const Cue* t = inspector.controller.workspace().find (m.target);
            markers.emplace_back (m.time, t == nullptr ? juce::String ("?")
                                                       : juce::String::fromUTF8 (t->number.empty() ? t->displayName().c_str() : t->number.c_str()));
        }
    }
    repaint();
}

void WaveformView::computePeaks ()
{
    peaks.clear();
    peaksFor = data;
    peaksWidth = getWidth();
    if (data == nullptr || getWidth() <= 0) return;
    const int w = getWidth();
    const juce::int64 n = data->numFrames();
    peaks.resize ((size_t) w);
    for (int x = 0; x < w; ++x)
    {
        const juce::int64 a = n * x / w, b = std::max (a + 1, n * (x + 1) / w);
        float lo = 0, hi = 0;
        if (data->isStreamed())
        {
            juce::Range<float> levels[2];
            data->stream->readMaxLevels (a, (juce::int64) (b - a), levels, 2);
            lo = std::min (levels[0].getStart(), levels[1].getStart());
            hi = std::max (levels[0].getEnd(), levels[1].getEnd());
            peaks[(size_t) x] = { lo, hi };
            continue;
        }
        const juce::int64 step = std::max<juce::int64> (1, (b - a) / 256); // grob abtasten, reicht für die Anzeige
        for (int ch = 0; ch < data->numChannels(); ++ch)
        {
            const float* s = data->samples.getReadPointer (ch);
            for (juce::int64 k = a; k < b; k += step)
            {
                lo = std::min (lo, s[k]);
                hi = std::max (hi, s[k]);
            }
        }
        peaks[(size_t) x] = { lo, hi };
    }
}

double WaveformView::xToTime (float x) const
{
    const double d = timing.fileDuration > 0 ? timing.fileDuration : 1.0;
    return juce::jlimit (0.0, d, x / (double) std::max (1, getWidth()) * d);
}

float WaveformView::timeToX (double t) const
{
    const double d = timing.fileDuration > 0 ? timing.fileDuration : 1.0;
    return (float) (t / d * getWidth());
}

void WaveformView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (colours::background);
    g.fillRoundedRectangle (r, 4.0f);
    if (data == nullptr)
    {
        g.setColour (colours::textDim);
        g.setFont (uiFont (13.0f));
        g.drawText (file.empty() ? tr ("Keine Datei") : tr ("Wellenform wird geladen …"), getLocalBounds(), juce::Justification::centred);
        return;
    }
    if (peaksFor != data || peaksWidth != getWidth())
        computePeaks();

    const float mid = r.getCentreY(), half = r.getHeight() * 0.45f;
    const double end = timing.effectiveEnd();
    const float xs = timeToX (timing.startTime), xe = timeToX (end);
    g.setColour (colours::accent.withAlpha (0.7f));
    for (int x = 0; x < (int) peaks.size(); ++x)
    {
        const bool inside = x >= xs && x <= xe;
        g.setColour (inside ? colours::go.withAlpha (0.8f) : colours::textDim.withAlpha (0.35f));
        g.drawVerticalLine (x, mid - peaks[(size_t) x].second * half, mid - peaks[(size_t) x].first * half + 1.0f);
    }
    // ausgeblendete Bereiche
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillRect (0.0f, 0.0f, xs, r.getHeight());
    g.fillRect (xe, 0.0f, r.getWidth() - xe, r.getHeight());
    // Start/Ende
    g.setColour (colours::go);
    g.fillRect (xs - 1.0f, 0.0f, 2.0f, r.getHeight());
    g.setColour (colours::panic);
    g.fillRect (xe - 1.0f, 0.0f, 2.0f, r.getHeight());
    // Taktraster
    if (const double bar = timing.barLength(); bar > 0.0 && timeToX (bar) - timeToX (0.0) >= 5.0f)
    {
        g.setColour (colours::text.withAlpha (0.18f));
        double t = std::fmod (timing.firstBar, bar);
        for (; t < timing.fileDuration; t += bar)
            g.fillRect (timeToX (t), 0.0f, 1.0f, r.getHeight());
    }
    // Cue-Marker (unten, mit Nummer des Ziels)
    g.setFont (uiFont (11.0f, true));
    for (auto& [time, label] : markers)
    {
        const float x = timeToX (time);
        g.setColour (colours::running);
        g.fillRect (x - 0.5f, 0.0f, 1.0f, r.getHeight());
        juce::Path flag;
        flag.addTriangle (x, r.getHeight() - 14.0f, x + 9.0f, r.getHeight() - 9.0f, x, r.getHeight() - 4.0f);
        g.fillPath (flag);
        g.drawText (label, juce::Rectangle<float> (x + 11.0f, r.getHeight() - 16.0f, 60.0f, 14.0f), juce::Justification::centredLeft);
    }
    // Slices
    double prev = timing.startTime;
    for (size_t i = 0; i <= timing.sliceMarkers.size(); ++i)
    {
        const double m = i < timing.sliceMarkers.size() ? timing.sliceMarkers[i] : end;
        const int cnt = i < timing.sliceCounts.size() ? timing.sliceCounts[i] : 1;
        if (i < timing.sliceMarkers.size())
        {
            g.setColour (colours::preWait);
            g.fillRect (timeToX (m) - 1.0f, 0.0f, 2.0f, r.getHeight());
        }
        if (! timing.sliceMarkers.empty())
        {
            g.setColour (colours::preWait);
            g.drawText (cnt < 0 ? juce::String::fromUTF8 ("∞") : juce::String (cnt) + "x",
                        juce::Rectangle<float> (timeToX (prev), 2.0f, timeToX (m) - timeToX (prev), 14.0f), juce::Justification::centred);
        }
        prev = m;
    }
    if (playPos >= 0.0)
    {
        g.setColour (juce::Colours::white);
        g.fillRect (timeToX (playPos) - 1.0f, 0.0f, 2.0f, r.getHeight());
    }
}

void WaveformView::timerCallback ()
{
    if (data == nullptr && ! file.empty())
    {
        data = inspector.controller.files().get (file);
        if (data != nullptr) repaint();
    }
    else if (data != nullptr && data->path != file)
    {
        data = nullptr;
        repaint();
    }
    // Abspielposition des laufenden Cues
    double pos = -1.0;
    {
        app::ShowController::Guard g (inspector.controller.modelLock());
        for (auto& ri : inspector.controller.engine().running (inspector.controller.now()))
            if (ri.cue == inspector.cueId && ri.phase == RunPhase::Action)
            {
                PlaybackProgram p;
                p.setup (timing);
                p.seek (ri.actionElapsed * timing.rate);
                pos = p.position();
            }
    }
    if (pos != playPos)
    {
        playPos = pos;
        repaint();
    }
}

void WaveformView::mouseDown (const juce::MouseEvent& e)
{
    dragging = 0;
    if (inspector.controller.showMode) return;
    const float x = (float) e.x;
    auto near = [&] (double t) { return std::abs (timeToX (t) - x) < 6.0f; };
    if (e.mods.isPopupMenu())
    {
        for (size_t i = 0; i < markers.size(); ++i)
            if (near (markers[i].first))
            {
                inspector.write (tr ("Cue-Marker entfernen"), [i] (Cue& c)
                {
                    if (i < c.markers.size()) c.markers.erase (c.markers.begin() + (long) i);
                }, nullptr, false);
                reload();
                return;
            }
        for (size_t i = 0; i < timing.sliceMarkers.size(); ++i)
            if (near (timing.sliceMarkers[i]))
            {
                inspector.write (tr ("Slice entfernen"), [i] (Cue& c)
                {
                    auto& t = c.type == CueType::Video ? c.video.timing : c.audio.timing;
                    if (i < t.sliceMarkers.size()) t.sliceMarkers.erase (t.sliceMarkers.begin() + (long) i);
                    if (i + 1 < t.sliceCounts.size()) t.sliceCounts.erase (t.sliceCounts.begin() + (long) i + 1);
                }, nullptr, false);
                return;
            }
        const double free = xToTime (x), bar = snapped (free, e.mods);
        askMarker (bar >= timing.startTime && bar < timing.effectiveEnd() ? bar : free);
        return;
    }
    if (near (timing.startTime)) dragging = 1;
    else if (near (timing.effectiveEnd())) dragging = 2;
    else
        for (size_t i = 0; i < timing.sliceMarkers.size(); ++i)
            if (near (timing.sliceMarkers[i])) dragging = 3 + (int) i;
}

// Mit Taktraster auf den nächsten Taktanfang; Alt hält die freie Position
double WaveformView::snapped (double t, const juce::ModifierKeys& mods) const
{
    return mods.isAltDown() ? t : std::min (timing.snapToBar (t), timing.fileDuration);
}

// Rechtsklick in die Wellenform: Marker, der an dieser Stelle einen Cue startet
void WaveformView::askMarker (double time)
{
    auto* w = new juce::AlertWindow (tr ("Cue-Marker bei ") + formatTime (time),
                                     tr ("Welcher Cue soll an dieser Stelle starten? (Cue-Nummer)"), juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("cue", "", tr ("Cue"));
    w->addButton (tr ("Setzen"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (tr ("Abbrechen"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<WaveformView> safe (this);
    w->enterModalState (true, juce::ModalCallbackFunction::create ([safe, w, time, id = inspector.cueId] (int result)
    {
        if (result != 1 || safe == nullptr || safe->inspector.cueId != id) return;
        CueId target;
        {
            app::ShowController::Guard g (safe->inspector.controller.modelLock());
            if (const Cue* t = safe->inspector.controller.workspace().findByNumber (w->getTextEditorContents ("cue").trim().toStdString()))
                target = t->id;
        }
        if (target.empty() || target == id)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("Cue-Marker"), tr ("Diesen Cue gibt es nicht."));
            return;
        }
        safe->inspector.write (tr ("Cue-Marker setzen"), [time, target] (Cue& c) { c.markers.push_back ({ time, target }); }, nullptr, false);
        safe->reload();
    }), true);
}

void WaveformView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging == 0) return;
    const double t = snapped (xToTime ((float) e.x), e.mods);
    const int which = dragging;
    inspector.write (tr ("Zeitmarke verschieben"), [which, t] (Cue& c)
    {
        auto& tm = c.type == CueType::Video ? c.video.timing : c.audio.timing;
        if (which == 1) tm.startTime = std::min (t, tm.effectiveEnd() - 0.01);
        else if (which == 2) tm.endTime = std::max (t, tm.startTime + 0.01);
        else if ((size_t) (which - 3) < tm.sliceMarkers.size())
        {
            tm.sliceMarkers[(size_t) (which - 3)] = t;
            std::sort (tm.sliceMarkers.begin(), tm.sliceMarkers.end());
        }
    }, this, false);
    reload();
}

void WaveformView::mouseUp (const juce::MouseEvent&) { dragging = 0; }

void WaveformView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (inspector.controller.showMode) return;
    const double t = snapped (xToTime ((float) e.x), e.mods);
    inspector.write (tr ("Slice hinzufügen"), [t] (Cue& c)
    {
        auto& tm = c.type == CueType::Video ? c.video.timing : c.audio.timing;
        if (t <= tm.startTime || t >= tm.effectiveEnd()) return;
        for (double m : tm.sliceMarkers)
            if (std::abs (m - t) < 0.05) return;
        // Wiederholungen: bestehende Zuordnung beibehalten, neuer Abschnitt erbt die Zahl des geteilten Abschnitts
        std::vector<int> counts = tm.sliceCounts;
        counts.resize (tm.sliceMarkers.size() + 1, 1);
        size_t idx = 0;
        while (idx < tm.sliceMarkers.size() && tm.sliceMarkers[idx] < t) ++idx;
        tm.sliceMarkers.insert (tm.sliceMarkers.begin() + (long) idx, t);
        counts.insert (counts.begin() + (long) idx, counts[idx]);
        tm.sliceCounts = counts;
    }, nullptr, false);
    reload();
}
} // namespace avc::ui
