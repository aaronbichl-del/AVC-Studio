// SPDX-License-Identifier: AGPL-3.0-or-later
#include "CueListView.h"

#include "Theme.h"

namespace avc::ui
{
namespace
{
    constexpr int kRowHeight = 30;
    constexpr int kHeaderHeight = 24;

    juce::Colour typeColour (CueType t)
    {
        switch (t)
        {
            case CueType::Audio: return juce::Colour (0xff27ae60);
            case CueType::Video: return juce::Colour (0xff2980b9);
            case CueType::Text:  return juce::Colour (0xff16a085);
            case CueType::Fade:  return juce::Colour (0xff8e44ad);
            case CueType::Group: return juce::Colour (0xff7f8c8d);
            case CueType::Memo:  return juce::Colour (0xff95a5a6);
            case CueType::Wait:  return juce::Colour (0xffb7950b);
            default:             return juce::Colour (0xffc0392b);
        }
    }

    const char* typeBadge (CueType t)
    {
        switch (t)
        {
            case CueType::Audio: return "A";  case CueType::Video: return "V";  case CueType::Text: return "T";
            case CueType::Fade: return "F";   case CueType::Group: return "G";  case CueType::Start: return "St";
            case CueType::Stop: return "Sp"; case CueType::Pause: return "P";  case CueType::Load: return "L";
            case CueType::Reset: return "R"; case CueType::GoTo: return "Go"; case CueType::Target: return "Tg";
            case CueType::Arm: return "+";   case CueType::Disarm: return "-"; case CueType::Devamp: return "D";
            case CueType::Wait: return "W";  case CueType::Memo: return "M";
            default: return "?";
        }
    }

    juce::String groupModeShort (GroupMode m)
    {
        switch (m)
        {
            case GroupMode::StartFirstAndEnter: return tr ("Betreten");
            case GroupMode::StartFirst: return tr ("Erstes Kind");
            case GroupMode::StartRandom: return tr ("Zufall");
            case GroupMode::Playlist: return tr ("Playlist");
            case GroupMode::Timeline: return tr ("Timeline");
        }
        return {};
    }

    void drawArrow (juce::Graphics& g, juce::Rectangle<float> r, bool follow)
    {
        juce::Path p;
        const float cx = r.getCentreX(), top = r.getY() + 5, bottom = r.getBottom() - 6;
        p.startNewSubPath (cx, top);
        p.lineTo (cx, bottom);
        g.strokePath (p, juce::PathStrokeType (1.6f));
        juce::Path head;
        head.addTriangle (cx - 4.0f, bottom - 4.0f, cx + 4.0f, bottom - 4.0f, cx, bottom + 2.0f);
        g.fillPath (head);
        if (follow)
            g.drawLine (cx - 5.0f, top, cx + 5.0f, top, 1.6f);
    }
} // namespace

CueListView::CueListView (app::ShowController& c, Selection& s) : controller (c), selection (s)
{
    list.setModel (this);
    list.setRowHeight (kRowHeight);
    list.setMultipleSelectionEnabled (true);
    list.setColour (juce::ListBox::backgroundColourId, colours::background);
    list.setOutlineThickness (0);
    list.setWantsKeyboardFocus (false);
    addAndMakeVisible (list);
    controller.addChangeListener (this);
    selection.addChangeListener (this);
    refresh();
    startTimerHz (20);
}

CueListView::~CueListView()
{
    controller.removeChangeListener (this);
    selection.removeChangeListener (this);
    list.setModel (nullptr);
}

void CueListView::changeListenerCallback (juce::ChangeBroadcaster* src)
{
    if (src == &controller)
        refresh();
    else if (! updatingSelection)
        syncSelectionToList();
}

void CueListView::addRows (Cue& parent, int depth)
{
    for (auto& ch : parent.children)
    {
        rows.push_back ({ ch.get(), depth });
        if (ch->type == CueType::Group && ! collapsed.count (ch->id))
            addRows (*ch, depth + 1);
    }
}

void CueListView::refresh ()
{
    renameEditor.reset();
    {
        app::ShowController::Guard g (controller.modelLock());
        rows.clear();
        Cue* l = controller.workspace().find (selection.list);
        if (l == nullptr && ! controller.workspace().lists.empty())
        {
            l = controller.workspace().lists.front().get();
            selection.list = l->id;
        }
        if (l != nullptr)
            addRows (*l, 0);
    }
    list.updateContent();
    refreshBrokenCache();
    syncSelectionToList();
    repaint();
}

void CueListView::refreshBrokenCache ()
{
    app::ShowController::Guard g (controller.modelLock());
    broken.clear();
    for (auto& r : rows)
    {
        std::string why;
        if (isMediaCue (r.cue->type))
            why = controller.host().brokenReason (*r.cue);
        else if (needsCueTarget (r.cue->type) && controller.workspace().find (controller.engine().effectiveTarget (*r.cue)) == nullptr)
            why = "Kein Ziel";
        if (! why.empty())
            broken[r.cue->id] = juce::String::fromUTF8 (why.c_str());
    }
}

void CueListView::syncSelectionToList ()
{
    updatingSelection = true;
    juce::SparseSet<int> set;
    for (int i = 0; i < (int) rows.size(); ++i)
        if (selection.contains (rows[(size_t) i].cue->id))
            set.addRange ({ i, i + 1 });
    list.setSelectedRows (set, juce::dontSendNotification);
    updatingSelection = false;
}

void CueListView::selectedRowsChanged (int lastRow)
{
    if (updatingSelection)
        return;
    std::vector<CueId> ids;
    const auto sel = list.getSelectedRows();
    for (int i = 0; i < sel.size(); ++i)
    {
        const int r = sel[i];
        if (r >= 0 && r < (int) rows.size() && r != lastRow)
            ids.push_back (rows[(size_t) r].cue->id);
    }
    if (lastRow >= 0 && lastRow < (int) rows.size() && list.isRowSelected (lastRow))
        ids.push_back (rows[(size_t) lastRow].cue->id); // zuletzt angeklickt = primär
    updatingSelection = true;
    selection.set (ids);
    updatingSelection = false;
    if (selection.followPlayhead && ! ids.empty())
    {
        app::ShowController::Guard g (controller.modelLock());
        controller.engine().setPlayhead (selection.list, ids.back());
        if (Cue* c = controller.workspace().find (ids.back()))
            if (isMediaCue (c->type))
                controller.host().prepare (*c, 0.0);
    }
}

void CueListView::selectAll ()
{
    list.selectRangeOfRows (0, (int) rows.size() - 1, true);
}

void CueListView::scrollToCue (const CueId& id)
{
    for (int i = 0; i < (int) rows.size(); ++i)
        if (rows[(size_t) i].cue->id == id)
        {
            list.scrollToEnsureRowIsOnscreen (i);
            return;
        }
}

void CueListView::listBoxItemClicked (int row, const juce::MouseEvent& e)
{
    if (row < 0 || row >= (int) rows.size()) return;
    Cue* c = rows[(size_t) row].cue;
    const auto cols = columns (list.getVisibleRowWidth(), kRowHeight);
    // Klick auf das Dreieck einer Gruppe klappt sie auf/zu
    const int indent = rows[(size_t) row].depth * 16;
    if (c->type == CueType::Group && e.x >= cols.name.getX() + indent && e.x < cols.name.getX() + indent + 16)
    {
        if (collapsed.count (c->id)) collapsed.erase (c->id);
        else collapsed.insert (c->id);
        refresh();
        return;
    }
    if (e.mods.isPopupMenu() && onContextMenu)
        onContextMenu (c->id, e.getScreenPosition());
}

void CueListView::backgroundClicked (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu() && onContextMenu)
        onContextMenu ({}, e.getScreenPosition());
    else
    {
        list.deselectAllRows();
        selection.set ({});
    }
}

void CueListView::listBoxItemDoubleClicked (int row, const juce::MouseEvent& e)
{
    if (row < 0 || row >= (int) rows.size() || controller.showMode) return;
    const auto cols = columns (list.getVisibleRowWidth(), kRowHeight);
    startRename (rows[(size_t) row].cue->id, e.x < cols.name.getX());
}

void CueListView::startRename (const CueId& id, bool number)
{
    int row = -1;
    for (int i = 0; i < (int) rows.size(); ++i)
        if (rows[(size_t) i].cue->id == id) row = i;
    if (row < 0 || controller.showMode) return;
    list.scrollToEnsureRowIsOnscreen (row);
    const auto cols = columns (list.getVisibleRowWidth(), kRowHeight);
    auto rowBounds = list.getRowPosition (row, true);
    auto cell = (number ? cols.number : cols.name).withY (0).translated (0, rowBounds.getY() + list.getY());
    Cue* c = rows[(size_t) row].cue;
    renameEditor = std::make_unique<juce::TextEditor>();
    renameEditor->setFont (uiFont (14.0f));
    renameEditor->setText (juce::String::fromUTF8 ((number ? c->number : c->name).c_str()), false);
    renameEditor->selectAll();
    renameEditor->setBounds (cell.withHeight (kRowHeight).reduced (1));
    addAndMakeVisible (*renameEditor);
    renameEditor->grabKeyboardFocus();
    const CueId cueId = id;
    auto commit = [this, cueId, number]
    {
        if (renameEditor == nullptr) return;
        const auto text = renameEditor->getText().trim().toStdString();
        juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<CueListView> (this)] { if (safe) safe->renameEditor.reset(); });
        if (number)
        {
            app::ShowController::Guard g (controller.modelLock());
            Cue* cur = controller.workspace().find (cueId);
            if (cur == nullptr || cur->number == text) return;
            if (controller.workspace().isNumberUsed (text, cur))
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("Nummer vergeben"),
                                                        tr ("Die Cue-Nummer ") + juce::String::fromUTF8 (text.c_str()) + tr (" ist schon vergeben."));
                return;
            }
        }
        controller.edit (number ? tr ("Nummer ändern") : tr ("Name ändern"), [cueId, number, text] (Workspace& w)
        {
            if (Cue* cur = w.find (cueId))
                (number ? cur->number : cur->name) = text;
        });
    };
    renameEditor->onReturnKey = commit;
    renameEditor->onFocusLost = commit;
    renameEditor->onEscapeKey = [this] { juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<CueListView> (this)] { if (safe) safe->renameEditor.reset(); }); };
}

juce::var CueListView::getDragSourceDescription (const juce::SparseSet<int>&)
{
    if (controller.showMode) return {};
    return "avc-cues";
}

CueListView::Columns CueListView::columns (int width, int height) const
{
    Columns c;
    juce::Rectangle<int> r (0, 0, width, height);
    c.status = r.removeFromLeft (34);
    c.number = r.removeFromLeft (64);
    c.cont = r.removeFromRight (26);
    c.postWait = r.removeFromRight (84);
    c.action = r.removeFromRight (112);
    c.preWait = r.removeFromRight (84);
    c.target = r.removeFromRight (juce::jlimit (90, 260, r.getWidth() / 3));
    c.name = r;
    return c;
}

void CueListView::resized ()
{
    list.setBounds (getLocalBounds().withTrimmedTop (kHeaderHeight));
}

void CueListView::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
    auto header = getLocalBounds().removeFromTop (kHeaderHeight);
    g.setColour (colours::panel);
    g.fillRect (header);
    g.setColour (colours::outline);
    g.drawHorizontalLine (kHeaderHeight - 1, 0.0f, (float) getWidth());
    const auto c = columns (list.getVisibleRowWidth(), kHeaderHeight);
    g.setColour (colours::textDim);
    g.setFont (uiFont (12.0f, true));
    auto label = [&] (juce::Rectangle<int> r, const char* t, juce::Justification j = juce::Justification::centredLeft)
    { g.drawText (tr (t), r.reduced (6, 0), j); };
    label (c.number, "Nr.");
    label (c.name, "Name");
    label (c.target, "Ziel / Datei");
    label (c.preWait, "Pre-Wait", juce::Justification::centredRight);
    label (c.action, "Aktion", juce::Justification::centredRight);
    label (c.postWait, "Post-Wait", juce::Justification::centredRight);

    // Laufzeitzustand einmal je Bild abfragen
    runInfo.clear();
    app::ShowController::Guard gl (controller.modelLock());
    for (auto& r : controller.engine().running (controller.now()))
        runInfo[r.cue] = r;
}

void CueListView::paintListBoxItem (int rowIndex, juce::Graphics& g, int width, int height, bool selected)
{
    if (rowIndex < 0 || rowIndex >= (int) rows.size()) return;
    app::ShowController::Guard gl (controller.modelLock());
    const Row& row = rows[(size_t) rowIndex];
    const Cue& c = *row.cue;
    auto& eng = controller.engine();
    const bool standby = eng.playhead (selection.list) == c.id;
    const auto cols = columns (width, height);

    // Hintergrund
    juce::Colour bg = (rowIndex % 2 == 0) ? colours::background : colours::background.brighter (0.03f);
    if (standby) bg = colours::standbyRow;
    if (selected) bg = colours::accent.withAlpha (0.45f);
    g.fillAll (bg);
    if (c.color.isSet())
    {
        g.setColour (juce::Colour (c.color.r, c.color.g, c.color.b).withAlpha (0.85f));
        g.fillRect (cols.number.getX(), 0, 4, height);
        g.setColour (juce::Colour (c.color.r, c.color.g, c.color.b).withAlpha (0.12f));
        g.fillRect (cols.number.getX(), 0, width - cols.number.getX(), height);
    }
    g.setColour (colours::outline.withAlpha (0.5f));
    g.drawHorizontalLine (height - 1, 0.0f, (float) width);

    // Status
    auto st = cols.status.toFloat();
    if (standby)
    {
        juce::Path p;
        p.addTriangle (st.getX() + 4, st.getCentreY() - 7, st.getX() + 4, st.getCentreY() + 7, st.getX() + 15, st.getCentreY());
        g.setColour (colours::playhead);
        g.fillPath (p);
    }
    const auto dot = juce::Rectangle<float> (st.getRight() - 15, st.getCentreY() - 5, 10, 10);
    auto it = runInfo.find (c.id);
    const bool active = it != runInfo.end() || (c.type == CueType::Group && eng.isActive (c));
    if (it != runInfo.end())
    {
        const auto ph = it->second.phase;
        g.setColour (ph == RunPhase::Paused ? colours::paused : ph == RunPhase::PreWait ? colours::preWait : colours::running);
        if (ph == RunPhase::Paused)
        {
            g.fillRect (dot.withWidth (3.5f));
            g.fillRect (dot.withTrimmedLeft (6.5f));
        }
        else
            g.fillEllipse (dot);
    }
    else if (active)
    {
        g.setColour (colours::running);
        g.drawEllipse (dot.reduced (1), 2.0f);
    }
    else if (broken.count (c.id))
    {
        g.setColour (colours::broken);
        g.drawLine (dot.getX(), dot.getY(), dot.getRight(), dot.getBottom(), 2.2f);
        g.drawLine (dot.getRight(), dot.getY(), dot.getX(), dot.getBottom(), 2.2f);
    }
    else if (eng.loadedOffset (c.id))
    {
        g.setColour (colours::loaded);
        g.fillEllipse (dot.reduced (1.5f));
    }

    const juce::Colour textCol = c.armed ? colours::text : colours::textDim;

    // Nummer
    g.setColour (textCol);
    g.setFont (uiFont (14.0f, true));
    g.drawText (juce::String::fromUTF8 (c.number.c_str()), cols.number.reduced (8, 0), juce::Justification::centredLeft);

    // Name mit Einrückung, Typ-Abzeichen und Gruppen-Dreieck
    auto name = cols.name;
    name.removeFromLeft (row.depth * 16);
    if (c.type == CueType::Group)
    {
        auto tri = name.removeFromLeft (16).toFloat();
        juce::Path p;
        if (collapsed.count (c.id))
            p.addTriangle (tri.getX() + 4, tri.getCentreY() - 5, tri.getX() + 4, tri.getCentreY() + 5, tri.getX() + 12, tri.getCentreY());
        else
            p.addTriangle (tri.getX() + 2, tri.getCentreY() - 3, tri.getX() + 12, tri.getCentreY() - 3, tri.getX() + 7, tri.getCentreY() + 4);
        g.setColour (colours::textDim);
        g.fillPath (p);
    }
    else
        name.removeFromLeft (row.depth > 0 ? 4 : 0);
    auto badge = name.removeFromLeft (26).reduced (2, 6).toFloat();
    g.setColour (typeColour (c.type).withAlpha (c.armed ? 1.0f : 0.4f));
    g.fillRoundedRectangle (badge, 3.0f);
    g.setColour (juce::Colours::white);
    g.setFont (uiFont (11.0f, true));
    g.drawText (typeBadge (c.type), badge, juce::Justification::centred);
    name.removeFromLeft (6);
    if (c.flagged)
    {
        g.setColour (colours::preWait);
        g.fillRect (name.removeFromLeft (4).reduced (0, 6));
        name.removeFromLeft (4);
    }
    juce::String title = juce::String::fromUTF8 (c.displayName().c_str());
    if (c.type == CueType::Group)
        title << "  [" << groupModeShort (c.group.mode) << "]";
    if (c.type == CueType::Memo || ! c.notes.empty())
    {
        // erste Notizzeile als Hinweis
        juce::String note = juce::String::fromUTF8 (c.notes.c_str()).upToFirstOccurrenceOf ("\n", false, false);
        if (note.isNotEmpty() && c.type == CueType::Memo && c.name.empty()) title = note;
    }
    g.setColour (textCol);
    g.setFont (juce::FontOptions (14.0f, c.armed ? juce::Font::plain : juce::Font::italic));
    g.drawText (title, name.withTrimmedRight (4), juce::Justification::centredLeft, true);

    // Ziel / Datei
    juce::String target;
    if (needsCueTarget (c.type))
    {
        if (const Cue* t = controller.workspace().find (eng.effectiveTarget (c)))
            target = juce::String::fromUTF8 ((t->number.empty() ? t->displayName() : t->number + "  " + t->displayName()).c_str());
        else
            target = tr ("– kein Ziel –");
    }
    else if (c.type == CueType::Audio || c.type == CueType::Video)
    {
        const auto& f = c.type == CueType::Audio ? c.audio.file : c.video.file;
        target = juce::File (juce::String::fromUTF8 (f.c_str())).getFileName();
    }
    if (auto b = broken.find (c.id); b != broken.end())
    {
        g.setColour (colours::broken);
        target = b->second;
    }
    else
        g.setColour (colours::textDim);
    g.setFont (uiFont (12.5f));
    g.drawText (target, cols.target.reduced (6, 0), juce::Justification::centredLeft, true);

    // Zeiten
    g.setFont (monoFont (13.0f));
    auto timeText = [&] (juce::Rectangle<int> r, const juce::String& t, juce::Colour col)
    {
        g.setColour (col);
        g.drawText (t, r.reduced (6, 0), juce::Justification::centredRight);
    };

    const double dur = c.actionDuration();
    if (it != runInfo.end())
    {
        const auto& ri = it->second;
        if (c.preWait > 0.0)
            timeText (cols.preWait, ri.preWaitRemaining > 0.0 ? formatTime (ri.preWaitRemaining) : formatTime (c.preWait),
                      ri.phase == RunPhase::PreWait ? colours::preWait : colours::textDim);
        // Fortschrittsbalken für die Aktion
        const double total = ri.actionDuration;
        if (std::isfinite (total) && total > 0.0)
        {
            const float frac = (float) juce::jlimit (0.0, 1.0, ri.actionElapsed / total);
            g.setColour (colours::running.withAlpha (0.25f));
            g.fillRect (cols.action.reduced (2, 5).withWidth ((int) (cols.action.reduced (2, 5).getWidth() * frac)));
            timeText (cols.action, formatTime (std::max (0.0, total - ri.actionElapsed)), colours::running);
        }
        else
            timeText (cols.action, formatTime (ri.actionElapsed), colours::running);
        if (c.continueMode == ContinueMode::AutoContinue && c.postWait > 0.0)
            timeText (cols.postWait, formatTime (ri.postWaitRemaining), colours::text);
    }
    else
    {
        if (c.preWait > 0.0) timeText (cols.preWait, formatTime (c.preWait), textCol);
        if (dur > 0.0 || c.type == CueType::Audio || c.type == CueType::Video) timeText (cols.action, formatTime (dur), textCol);
        if (c.continueMode == ContinueMode::AutoContinue && c.postWait > 0.0) timeText (cols.postWait, formatTime (c.postWait), textCol);
    }

    if (c.continueMode != ContinueMode::None)
    {
        g.setColour (colours::text);
        drawArrow (g, cols.cont.toFloat(), c.continueMode == ContinueMode::AutoFollow);
    }
}

void CueListView::paintOverChildren (juce::Graphics& g)
{
    if (dropRow < 0) return;
    g.setColour (colours::accent);
    if (dropInto && dropRow < (int) rows.size())
    {
        auto r = list.getRowPosition (dropRow, true).translated (list.getX(), list.getY());
        g.drawRect (r, 2);
        return;
    }
    int y;
    if (dropRow < (int) rows.size())
        y = list.getRowPosition (dropRow, true).getY() + list.getY();
    else if (! rows.empty())
        y = list.getRowPosition ((int) rows.size() - 1, true).getBottom() + list.getY();
    else
        y = list.getY();
    g.fillRect (0, y - 1, getWidth(), 3);
}

void CueListView::timerCallback ()
{
    if (++tick % 20 == 0)
        refreshBrokenCache();
    list.repaint();
    repaint (0, 0, getWidth(), kHeaderHeight); // Laufzeitzustand für den nächsten Durchgang
}

// ----------------------------------------------------------------- Drag & Drop

void CueListView::updateDropTarget (int x, int y)
{
    const auto p = list.getLocalPoint (this, juce::Point<int> (x, y));
    const int row = list.getRowContainingPosition (p.x, p.y);
    dropInto = false;
    if (row < 0)
        dropRow = (int) rows.size();
    else
    {
        const auto r = list.getRowPosition (row, true);
        const int rel = p.y - r.getY();
        if (rows[(size_t) row].cue->type == CueType::Group && rel > r.getHeight() / 4 && rel < r.getHeight() * 3 / 4)
        {
            dropRow = row;
            dropInto = true;
        }
        else
            dropRow = rel < r.getHeight() / 2 ? row : row + 1;
    }
    repaint();
}

bool CueListView::isInterestedInDragSource (const SourceDetails& d)
{
    return d.description == juce::var ("avc-cues") && ! controller.showMode;
}

void CueListView::itemDragMove (const SourceDetails& d) { updateDropTarget (d.localPosition.x, d.localPosition.y); }
void CueListView::itemDragExit (const SourceDetails&) { dropRow = -1; repaint(); }
void CueListView::fileDragMove (const juce::StringArray&, int x, int y) { updateDropTarget (x, y); }
void CueListView::fileDragExit (const juce::StringArray&) { dropRow = -1; repaint(); }

void CueListView::itemDropped (const SourceDetails& d)
{
    updateDropTarget (d.localPosition.x, d.localPosition.y);
    CueId parentId, beforeId;
    {
        app::ShowController::Guard g (controller.modelLock());
        if (dropInto && dropRow < (int) rows.size())
            parentId = rows[(size_t) dropRow].cue->id;
        else if (dropRow < (int) rows.size())
        {
            Cue* before = rows[(size_t) dropRow].cue;
            parentId = before->parent->id;
            beforeId = before->id;
        }
        else
            parentId = selection.list;
    }
    dropRow = -1;
    dropInto = false;
    repaint();
    moveSelectedTo (parentId, beforeId);
}

void CueListView::moveSelectedTo (const CueId& parentId, const CueId& beforeId)
{
    const auto ids = selection.cues();
    if (ids.empty()) return;
    controller.edit (tr ("Cues verschieben"), [&] (Workspace& w)
    {
        Cue* parent = w.find (parentId);
        if (parent == nullptr) return;
        // Ausgewählte Cues in Anzeigereihenfolge, ohne Kinder bereits ausgewählter Gruppen
        std::vector<Cue*> moving;
        w.forEach ([&] (Cue& c)
        {
            if (std::find (ids.begin(), ids.end(), c.id) == ids.end()) return;
            for (Cue* m : moving)
                if (m->isAncestorOf (&c)) return;
            moving.push_back (&c);
        });
        for (Cue* m : moving)
            if (m == parent || m->isAncestorOf (parent)) return; // Gruppe nicht in sich selbst
        Cue* before = w.find (beforeId);
        while (before != nullptr && std::find (moving.begin(), moving.end(), before) != moving.end())
            before = before->nextSibling();
        std::vector<std::unique_ptr<Cue>> owned;
        for (Cue* m : moving)
            owned.push_back (m->parent->removeChild (m));
        int index = before != nullptr && before->parent == parent ? before->indexInParent() : -1;
        for (auto& o : owned)
        {
            parent->addChild (std::move (o), index);
            if (index >= 0) ++index;
        }
    });
}

void CueListView::filesDropped (const juce::StringArray& files, int x, int y)
{
    updateDropTarget (x, y);
    Cue* after = nullptr;
    Cue* listCue = nullptr;
    {
        app::ShowController::Guard g (controller.modelLock());
        listCue = controller.workspace().find (selection.list);
        if (dropRow > 0 && dropRow <= (int) rows.size())
            after = rows[(size_t) dropRow - 1].cue;
    }
    dropRow = -1;
    repaint();
    controller.addMediaFiles (files, after, listCue);
}
} // namespace avc::ui
