// SPDX-License-Identifier: AGPL-3.0-or-later
#include "CueListView.h"

#include "Icons.h"
#include "Theme.h"

#include <avc/CueTools.h>

namespace avc::ui
{
namespace
{
    constexpr int kRowHeight = 34;
    constexpr int kHeaderHeight = 30;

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
    list.setColour (juce::ListBox::backgroundColourId, colours::panel);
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

// Eingabefeld der Zellbearbeitung beenden. Nicht sofort löschen: Oft läuft gerade sein eigener Rückruf
// (Return, Fokusverlust), und dessen Bearbeitung baut die Liste synchron neu auf – sofortiges Löschen
// führte zum Absturz. Erst die nächste Runde der Ereignisschleife gibt es frei.
void CueListView::retireEditor ()
{
    if (renameEditor == nullptr) return;
    renameEditor->setVisible (false);
    retiredEditors.push_back (std::move (renameEditor));
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<CueListView> (this)] { if (safe) safe->retiredEditors.clear(); });
}

void CueListView::refresh ()
{
    retireEditor();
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
    // Doppelklick bearbeitet die Zelle darunter (wie QLab)
    EditField f = EditField::Name;
    for (int i = 0; i < (int) cols.memos.size(); ++i)
        if (cols.memos[(size_t) i].getHorizontalRange().contains (e.x))
        {
            startEdit (rows[(size_t) row].cue->id, EditField::Memo, i);
            return;
        }
    if (e.x < cols.name.getX()) f = EditField::Number;
    else if (cols.target.getHorizontalRange().contains (e.x)) f = EditField::Target;
    else if (cols.preWait.getHorizontalRange().contains (e.x)) f = EditField::PreWait;
    else if (cols.action.getHorizontalRange().contains (e.x)) f = EditField::Action;
    else if (cols.postWait.getHorizontalRange().contains (e.x)) f = EditField::PostWait;
    const CueId id = rows[(size_t) row].cue->id;
    startEdit (id, f);
    if (renameEditor == nullptr && f != EditField::Name) startEdit (id, EditField::Name); // Zelle nicht bearbeitbar
}

void CueListView::startEdit (const CueId& id, EditField field, int memo)
{
    int row = -1;
    for (int i = 0; i < (int) rows.size(); ++i)
        if (rows[(size_t) i].cue->id == id) row = i;
    if (row < 0 || controller.showMode) return;
    Cue* c = rows[(size_t) row].cue;
    juce::String text;
    juce::Rectangle<int> col;
    const auto cols = columns (list.getVisibleRowWidth(), kRowHeight);
    {
        app::ShowController::Guard g (controller.modelLock());
        switch (field)
        {
            case EditField::Number: text = juce::String::fromUTF8 (c->number.c_str()); col = cols.number; break;
            case EditField::Name: text = juce::String::fromUTF8 (c->name.c_str()); col = cols.name; break;
            case EditField::Target:
                if (! needsCueTarget (c->type)) return;
                if (const Cue* t = controller.workspace().find (c->target)) text = juce::String::fromUTF8 (t->number.c_str());
                col = cols.target;
                break;
            case EditField::PreWait: text = formatTime (c->preWait); col = cols.preWait; break;
            case EditField::PostWait:
                if (c->continueMode == ContinueMode::AutoFollow) return; // Auto-Follow: Post-Wait folgt der Aktion
                text = formatTime (c->postWait); col = cols.postWait; break;
            case EditField::Action:
                if (! canSetActionDuration (*c)) return;
                text = formatTime (c->actionDuration()); col = cols.action; break;
            case EditField::Memo:
                if (memo < 0 || memo >= (int) cols.memos.size()) return;
                if (memo < (int) c->memos.size()) text = juce::String::fromUTF8 (c->memos[(size_t) memo].c_str());
                col = cols.memos[(size_t) memo];
                break;
        }
    }
    list.scrollToEnsureRowIsOnscreen (row);
    auto rowBounds = list.getRowPosition (row, true);
    auto cell = col.withY (0).translated (0, rowBounds.getY() + list.getY());
    retireEditor();
    renameEditor = std::make_unique<juce::TextEditor>();
    juce::TextEditor* const editor = renameEditor.get();
    renameEditor->setFont (uiFont (14.0f));
    renameEditor->setText (text, false);
    renameEditor->selectAll();
    renameEditor->setBounds (cell.withHeight (kRowHeight).reduced (1).withWidth (std::max (cell.getWidth(), 90)));
    addAndMakeVisible (*renameEditor);
    renameEditor->grabKeyboardFocus();
    const CueId cueId = id;
    auto commit = [this, cueId, field, memo, editor]
    {
        if (renameEditor.get() != editor) return; // schon übernommen oder abgebrochen
        const auto raw = editor->getText().trim();
        const auto text = raw.toStdString();
        retireEditor();
        auto warn = [] (const juce::String& title, const juce::String& msg)
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, title, msg);
        };
        double seconds = 0.0;
        CueId target;
        {
            app::ShowController::Guard g (controller.modelLock());
            Cue* cur = controller.workspace().find (cueId);
            if (cur == nullptr) return;
            switch (field)
            {
                case EditField::Number:
                    if (cur->number == text) return;
                    if (controller.workspace().isNumberUsed (text, cur))
                    {
                        warn (tr ("Nummer vergeben"), tr ("Die Cue-Nummer ") + raw + tr (" ist schon vergeben."));
                        return;
                    }
                    break;
                case EditField::Name: if (cur->name == text) return; break;
                case EditField::Memo:
                    if ((memo < (int) cur->memos.size() ? cur->memos[(size_t) memo] : std::string()) == text) return;
                    break;
                case EditField::Target:
                    if (! text.empty())
                    {
                        const Cue* t = controller.workspace().findByNumber (text);
                        if (t == nullptr || t == cur)
                        {
                            warn (tr ("Ziel"), tr ("Kein Cue mit der Nummer ") + raw + tr (" gefunden."));
                            return;
                        }
                        target = t->id;
                    }
                    if (cur->target == target) return;
                    break;
                case EditField::PreWait: case EditField::PostWait: case EditField::Action:
                    if (! parseTime (raw, seconds) || ! std::isfinite (seconds) || seconds < 0.0)
                    {
                        warn (tr ("Zeit"), tr ("Bitte eine Zeit eingeben, z. B. 5, 1:30 oder 0:02.5"));
                        return;
                    }
                    break;
            }
        }
        static const char* labels[] = { "Nummer ändern", "Name ändern", "Ziel ändern", "Pre-Wait ändern", "Dauer ändern", "Post-Wait ändern", "Memo ändern" };
        controller.edit (tr (labels[(int) field]), [cueId, field, text, target, seconds, memo] (Workspace& w)
        {
            Cue* cur = w.find (cueId);
            if (cur == nullptr) return;
            switch (field)
            {
                case EditField::Number: cur->number = text; break;
                case EditField::Name: cur->name = text; break;
                case EditField::Target: cur->target = target; break;
                case EditField::PreWait: cur->preWait = seconds; break;
                case EditField::PostWait: cur->postWait = seconds; break;
                case EditField::Action: setActionDuration (*cur, seconds); break;
                case EditField::Memo:
                    if ((int) cur->memos.size() <= memo) cur->memos.resize ((size_t) memo + 1);
                    cur->memos[(size_t) memo] = text;
                    while (! cur->memos.empty() && cur->memos.back().empty()) cur->memos.pop_back();
                    break;
            }
        });
    };
    // Return/Esc: danach steuern Pfeiltasten und Leertaste wieder die Liste
    auto backToList = [safe = juce::Component::SafePointer<CueListView> (this)]
    {
        juce::MessageManager::callAsync ([safe] { if (safe) returnFocusToMain (*safe); });
    };
    renameEditor->onReturnKey = [commit, backToList] { commit(); backToList(); };
    renameEditor->onFocusLost = commit;
    renameEditor->onEscapeKey = [this, backToList, editor]
    {
        if (renameEditor.get() == editor) retireEditor();
        backToList();
    };
}

juce::var CueListView::getDragSourceDescription (const juce::SparseSet<int>&)
{
    if (controller.showMode) return {};
    return "avc-cues";
}

CueListView::Columns CueListView::columns (int width, int height) const
{
    Columns c;
    ListColumns show;
    std::vector<std::string> memoTitles;
    {
        app::ShowController::Guard g (controller.modelLock());
        show = controller.workspace().settings.columns;
        memoTitles = controller.workspace().settings.memoColumns;
    }
    juce::Rectangle<int> r (0, 0, width, height);
    c.status = r.removeFromLeft (34);
    // Memo-Spalten vor der Nummer (Breite passt sich an, damit der Name lesbar bleibt)
    const int memoW = memoTitles.empty() ? 0 : juce::jlimit (60, 110, (width - 760) / (int) memoTitles.size());
    for (size_t i = 0; i < memoTitles.size(); ++i)
    {
        c.memos.push_back (r.removeFromLeft (memoW));
        c.memoTitles.add (memoTitles[i].empty() ? tr ("Memo ") + juce::String ((int) i + 1) : juce::String::fromUTF8 (memoTitles[i].c_str()));
    }
    c.number = r.removeFromLeft (64);
    c.cont = r.removeFromRight (26);
    // ausgeblendete Spalten bekommen die Breite 0 (an ihrer Stelle, damit nichts verrutscht)
    c.postWait = r.removeFromRight (show.postWait ? 84 : 0);
    c.action = r.removeFromRight (show.action ? 112 : 0);
    c.preWait = r.removeFromRight (show.preWait ? 84 : 0);
    c.target = r.removeFromRight (show.target ? juce::jlimit (90, 260, r.getWidth() / 3) : 0);
    c.notes = r.removeFromRight (show.notes ? juce::jlimit (90, 320, r.getWidth() / 2) : 0);
    c.name = r;
    return c;
}

void CueListView::mouseDown (const juce::MouseEvent& e)
{
    if (e.y < kHeaderHeight && e.mods.isPopupMenu()) showColumnMenu();
}

juce::String CueListView::getTooltip ()
{
    const auto p = getMouseXYRelative();
    if (p.y >= kHeaderHeight) return {};
    const auto c = columns (list.getVisibleRowWidth(), kHeaderHeight);
    const juce::String more = tr ("\nRechtsklick: Spalten ein- oder ausblenden, Memo-Spalten einstellen");
    if (c.status.contains (p)) return tr ("Zustand: ▶ Standby (nächster Cue für GO), grüner Punkt läuft, gelb Pre-Wait, ❚❚ pausiert, ⚠ defekt") + more;
    for (size_t i = 0; i < c.memos.size(); ++i)
        if (c.memos[i].contains (p))
            return tr ("Memo-Spalte „") + c.memoTitles[(int) i] + tr ("“: freier Text je Cue – Doppelklick in die Zelle bearbeitet ihn") + more;
    if (c.number.contains (p)) return tr ("Cue-Nummer – Taste N bearbeitet sie") + more;
    if (c.name.contains (p)) return tr ("Name mit Cue-Typ – Taste Q bearbeitet ihn") + more;
    if (c.target.contains (p)) return tr ("Datei eines Medien-Cues oder Ziel eines Steuer-Cues – Taste T") + more;
    if (c.preWait.contains (p)) return tr ("Wartezeit vor dem Start der Aktion – Taste E") + more;
    if (c.action.contains (p)) return tr ("Dauer der Aktion; während des Laufens die verbleibende Zeit – Taste D") + more;
    if (c.postWait.contains (p)) return tr ("Wartezeit bis zum nächsten Cue bei Auto-Continue – Taste W") + more;
    if (c.notes.contains (p)) return tr ("Erste Zeile der Notizen – Taste O") + more;
    if (c.cont.contains (p)) return tr ("Fortsetzung: Pfeil = Auto-Continue, Pfeil mit Strich = Auto-Follow – Taste C") + more;
    return {};
}

juce::String CueListView::getTooltipForRow (int rowIndex)
{
    if (rowIndex < 0 || rowIndex >= (int) rows.size()) return {};
    // Mausposition in Zeilenkoordinaten (die Liste beginnt unter der Kopfzeile)
    const auto p = list.getMouseXYRelative();
    const int rowY = list.getRowPosition (rowIndex, true).getY();
    const auto cols = columns (list.getVisibleRowWidth(), list.getRowHeight());
    const juce::Point<int> rp (p.x, p.y - rowY);

    app::ShowController::Guard gl (controller.modelLock());
    const Row& row = rows[(size_t) rowIndex];
    const Cue& c = *row.cue;
    auto& eng = controller.engine();

    if (cols.status.contains (rp))
    {
        juce::StringArray lines;
        if (eng.playhead (selection.list) == c.id) lines.add (tr ("Standby: startet beim nächsten GO"));
        bool found = false;
        for (auto& r : eng.running (controller.now()))
            if (r.cue == c.id)
            {
                found = true;
                lines.add (r.phase == RunPhase::Paused ? tr ("Pausiert") : r.phase == RunPhase::PreWait ? tr ("Wartet (Pre-Wait)")
                         : r.phase == RunPhase::PostWait ? tr ("Post-Wait läuft") : tr ("Läuft"));
            }
        if (! found && c.type == CueType::Group && eng.isActive (c)) lines.add (tr ("Gruppe aktiv"));
        if (auto b = broken.find (c.id); b != broken.end()) lines.add (tr ("Defekt: ") + b->second);
        else if (! found && eng.loadedOffset (c.id)) lines.add (tr ("Geladen – startet ohne Verzögerung"));
        if (! c.armed) lines.add (tr ("Deaktiviert – wird beim GO übersprungen"));
        return lines.joinIntoString ("\n");
    }
    if (cols.cont.contains (rp))
    {
        if (c.continueMode == ContinueMode::AutoContinue) return tr ("Auto-Continue: der nächste Cue startet nach dem Post-Wait");
        if (c.continueMode == ContinueMode::AutoFollow) return tr ("Auto-Follow: der nächste Cue startet, wenn dieser endet");
        return {};
    }
    if (cols.name.contains (rp))
    {
        // Gruppen-Dreieck, Typ-Abzeichen und Markierung liegen links im Namensfeld
        int x = cols.name.getX() + row.depth * 16;
        if (c.type == CueType::Group)
        {
            if (rp.x < x + 16) return collapsed.count (c.id) ? tr ("Gruppe aufklappen") : tr ("Gruppe zuklappen");
            x += 16;
        }
        else if (row.depth > 0)
            x += 4;
        if (rp.x >= x && rp.x < x + 26)
        {
            juce::String t = juce::String::fromUTF8 (displayName (c.type)) + tr ("-Cue");
            if (c.type == CueType::Group) t << "  [" << groupModeShort (c.group.mode) << "]";
            return t;
        }
        x += 34;
        if (c.flagged && rp.x >= x && rp.x < x + 8) return tr ("Markiert (Taste F oder Probennotiz)");
    }
    return {};
}

void CueListView::showColumnMenu ()
{
    ListColumns cur;
    std::vector<std::string> memos;
    {
        app::ShowController::Guard g (controller.modelLock());
        cur = controller.workspace().settings.columns;
        memos = controller.workspace().settings.memoColumns;
    }
    juce::PopupMenu m;
    m.addSectionHeader (tr ("Spalten"));
    m.addItem (1, tr ("Ziel / Datei"), true, cur.target);
    m.addItem (2, tr ("Pre-Wait"), true, cur.preWait);
    m.addItem (3, tr ("Aktion"), true, cur.action);
    m.addItem (4, tr ("Post-Wait"), true, cur.postWait);
    m.addItem (5, tr ("Notizen"), true, cur.notes);
    m.addSeparator();
    juce::PopupMenu count;
    for (int n = 0; n <= (int) kMaxMemoColumns; ++n)
        count.addItem (100 + n, n == 0 ? tr ("Keine") : juce::String (n), true, (int) memos.size() == n);
    m.addSubMenu (tr ("Memo-Spalten vor der Nummer"), count);
    m.addItem (200, tr ("Memo-Spalten benennen …"), ! memos.empty());
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this).withMousePosition(), [this, safe = juce::Component::SafePointer<CueListView> (this)] (int id)
    {
        if (safe == nullptr || id <= 0 || controller.showMode) return;
        if (id >= 100 && id <= 100 + (int) kMaxMemoColumns)
            setMemoColumnCount (id - 100);
        else if (id == 200)
            renameMemoColumns();
        else
            controller.edit (tr ("Spalten ändern"), [id] (Workspace& w)
            {
                auto& c = w.settings.columns;
                bool* flags[] = { &c.target, &c.preWait, &c.action, &c.postWait, &c.notes };
                *flags[id - 1] = ! *flags[id - 1];
            });
        list.updateContent();
        repaint();
    });
}

void CueListView::setMemoColumnCount (int n)
{
    n = juce::jlimit (0, (int) kMaxMemoColumns, n);
    controller.edit (tr ("Memo-Spalten ändern"), [n] (Workspace& w)
    {
        auto& m = w.settings.memoColumns;
        static const char* defaults[] = { "Licht", "Ton", "Video", "Bühne", "Inspizienz", "Memo" };
        while ((int) m.size() < n) m.push_back (defaults[m.size()]);
        m.resize ((size_t) n); // Texte in den Cues bleiben erhalten und erscheinen wieder, wenn die Spalte zurückkommt
    });
    list.updateContent();
    repaint();
}

void CueListView::renameMemoColumns ()
{
    std::vector<std::string> titles;
    {
        app::ShowController::Guard g (controller.modelLock());
        titles = controller.workspace().settings.memoColumns;
    }
    if (titles.empty()) return;
    auto* w = new juce::AlertWindow (tr ("Memo-Spalten benennen"), tr ("Überschriften der Memo-Spalten vor der Cue-Nummer"), juce::MessageBoxIconType::NoIcon);
    for (size_t i = 0; i < titles.size(); ++i)
        w->addTextEditor ("m" + juce::String ((int) i), juce::String::fromUTF8 (titles[i].c_str()), tr ("Spalte ") + juce::String ((int) i + 1));
    w->addButton (tr ("Übernehmen"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (tr ("Abbrechen"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, n = titles.size(), safe = juce::Component::SafePointer<CueListView> (this)] (int r)
    {
        if (safe == nullptr || r != 1) return;
        std::vector<std::string> out;
        for (size_t i = 0; i < n; ++i)
            out.push_back (w->getTextEditorContents ("m" + juce::String ((int) i)).trim().toStdString());
        controller.edit (tr ("Memo-Spalten benennen"), [out] (Workspace& ws) { if (ws.settings.memoColumns.size() == out.size()) ws.settings.memoColumns = out; });
        repaint();
    }), true);
}

void CueListView::resized ()
{
    list.setBounds (getLocalBounds().withTrimmedTop (kHeaderHeight));
}

void CueListView::paint (juce::Graphics& g)
{
    g.fillAll (colours::panel);
    g.setColour (colours::outline);
    g.drawHorizontalLine (kHeaderHeight - 1, 0.0f, (float) getWidth());
    const auto c = columns (list.getVisibleRowWidth(), kHeaderHeight);
    auto label = [&] (juce::Rectangle<int> r, const char* t, juce::Justification j = juce::Justification::centredLeft)
    { drawCaption (g, tr (t), r.reduced (8, 0), j); };
    for (size_t i = 0; i < c.memos.size(); ++i)
    {
        drawCaption (g, c.memoTitles[(int) i], c.memos[i].reduced (8, 0));
        g.setColour (colours::outline);
        g.drawVerticalLine (c.memos[i].getRight() - 1, 8.0f, (float) kHeaderHeight - 8.0f);
    }
    label (c.number, "Nr.");
    label (c.name, "Name");
    label (c.target, "Ziel / Datei");
    label (c.preWait, "Pre-Wait", juce::Justification::centredRight);
    label (c.action, "Aktion", juce::Justification::centredRight);
    label (c.postWait, "Post-Wait", juce::Justification::centredRight);
    label (c.notes, "Notizen");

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
    g.fillAll (colours::panel);
    if (rowIndex % 2 == 1)
    {
        g.setColour (juce::Colours::white.withAlpha (0.012f));
        g.fillAll();
    }
    auto it = runInfo.find (c.id);
    const bool active = it != runInfo.end() || (c.type == CueType::Group && eng.isActive (c));
    if (active)
    {
        g.setColour (juce::Colours::white.withAlpha (0.035f));
        g.fillAll();
    }
    if (c.color.isSet())
    {
        const juce::Colour cc (c.color.r, c.color.g, c.color.b);
        g.setColour (cc.withAlpha (0.10f));
        g.fillRect (cols.number.getX(), 0, width - cols.number.getX(), height);
        g.setColour (cc);
        g.fillRoundedRectangle ((float) cols.number.getX() + 2.0f, 5.0f, 3.0f, (float) height - 10.0f, 1.5f);
    }
    if (standby)
    {
        g.setColour (colours::accent.withAlpha (0.13f));
        g.fillAll();
    }
    if (selection.highlightRelated && ! selected && ! selection.empty())
    {
        // verwandt: zielt auf einen ausgewählten Cue oder ist dessen Ziel
        bool related = false;
        for (auto& id : selection.cues())
        {
            if (eng.effectiveTarget (c) == id) related = true;
            if (const Cue* sc = controller.workspace().find (id); sc != nullptr && eng.effectiveTarget (*sc) == c.id) related = true;
        }
        if (related)
        {
            g.setColour (juce::Colours::white.withAlpha (0.09f));
            g.fillAll();
        }
    }
    if (selected)
    {
        g.setColour (colours::accent.withAlpha (0.28f));
        g.fillRoundedRectangle (juce::Rectangle<float> (2.0f, 1.0f, (float) width - 4.0f, (float) height - 2.0f), 5.0f);
        g.setColour (colours::accent.withAlpha (0.8f));
        g.drawRoundedRectangle (juce::Rectangle<float> (2.5f, 1.5f, (float) width - 5.0f, (float) height - 3.0f), 5.0f, 1.0f);
    }
    g.setColour (colours::outline.withAlpha (0.45f));
    g.drawHorizontalLine (height - 1, 8.0f, (float) width - 8.0f);

    // Status
    auto st = cols.status.toFloat();
    if (standby)
    {
        juce::Path p;
        p.addTriangle (st.getX() + 6, st.getCentreY() - 8, st.getX() + 6, st.getCentreY() + 8, st.getX() + 18, st.getCentreY());
        g.setColour (colours::playhead);
        g.fillPath (p);
    }
    const auto dot = juce::Rectangle<float> (st.getRight() - 14, st.getCentreY() - 5, 10, 10);
    if (it != runInfo.end())
    {
        const auto ph = it->second.phase;
        const auto col = ph == RunPhase::Paused ? colours::paused : ph == RunPhase::PreWait ? colours::preWait : colours::running;
        if (ph == RunPhase::Paused)
            icons::draw (g, icons::Icon::Pause, dot.expanded (2.0f), col);
        else
        {
            g.setColour (col.withAlpha (0.25f));
            g.fillEllipse (dot.expanded (3.0f));
            g.setColour (col);
            g.fillEllipse (dot);
        }
    }
    else if (active)
    {
        g.setColour (colours::running);
        g.drawEllipse (dot.reduced (1), 2.0f);
    }
    else if (broken.count (c.id))
        icons::draw (g, icons::Icon::Warning, dot.expanded (3.0f), colours::broken);
    else if (eng.loadedOffset (c.id))
    {
        g.setColour (colours::loaded);
        g.fillEllipse (dot.reduced (1.5f));
    }

    const juce::Colour textCol = c.armed ? colours::text : colours::textDim;

    // Memo-Spalten
    g.setFont (uiFont (13.5f));
    for (size_t i = 0; i < cols.memos.size(); ++i)
    {
        g.setColour (colours::outline.withAlpha (0.6f));
        g.drawVerticalLine (cols.memos[i].getRight() - 1, 6.0f, (float) height - 6.0f);
        if (i < c.memos.size() && ! c.memos[i].empty())
        {
            g.setColour (c.armed ? colours::text : colours::textDim);
            g.drawText (juce::String::fromUTF8 (c.memos[i].c_str()), cols.memos[i].reduced (8, 0), juce::Justification::centredLeft, true);
        }
    }

    // Nummer
    g.setColour (textCol);
    g.setFont (monoFont (14.0f, true));
    g.drawText (juce::String::fromUTF8 (c.number.c_str()), cols.number.reduced (12, 0), juce::Justification::centredLeft);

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
    auto badge = name.removeFromLeft (26).toFloat().withSizeKeepingCentre (24.0f, 24.0f);
    const auto tc = icons::colourFor (c.type).withAlpha (c.armed ? 1.0f : 0.4f);
    g.setColour (tc.withAlpha (0.14f));
    g.fillRoundedRectangle (badge, 6.0f);
    icons::draw (g, icons::iconFor (c.type), badge.reduced (4.5f), tc);
    name.removeFromLeft (8);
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
        if (note.isNotEmpty() && c.type == CueType::Memo && c.name.empty() && cols.notes.isEmpty()) title = note;
        if (! cols.notes.isEmpty() && note.isNotEmpty())
        {
            g.setColour (colours::textDim);
            g.setFont (uiFont (13.5f));
            g.drawText (note, cols.notes.reduced (6, 0), juce::Justification::centredLeft, true);
        }
    }
    g.setColour (textCol);
    g.setFont (c.armed ? uiFont (15.0f, c.type == CueType::Group ? Weight::Bold : Weight::Regular) : uiFont (15.0f).italicised());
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
    g.setFont (uiFont (13.5f));
    g.drawText (target, cols.target.reduced (6, 0), juce::Justification::centredLeft, true);

    // Zeiten
    g.setFont (monoFont (13.5f));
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
            auto bar = cols.action.reduced (8, 0).removeFromBottom (7).withTrimmedBottom (3).toFloat();
            g.setColour (colours::field);
            g.fillRoundedRectangle (bar, 2.0f);
            g.setColour (colours::running);
            g.fillRoundedRectangle (bar.withWidth (bar.getWidth() * frac), 2.0f);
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

CueId CueListView::neighbour (const CueId& id, int delta) const
{
    if (rows.empty()) return {};
    int row = -1;
    for (int i = 0; i < (int) rows.size(); ++i)
        if (rows[(size_t) i].cue->id == id) row = i;
    const int next = row < 0 ? (delta > 0 ? 0 : (int) rows.size() - 1) : row + delta;
    if (next < 0 || next >= (int) rows.size()) return {};
    return rows[(size_t) next].cue->id;
}

void CueListView::moveSelection (int delta)
{
    if (controller.showMode || selection.cues().empty()) return;
    CueId parentId, beforeId;
    {
        app::ShowController::Guard g (controller.modelLock());
        auto& w = controller.workspace();
        Cue* first = nullptr;
        Cue* last = nullptr;
        for (auto& id : selection.cues())
        {
            Cue* c = w.find (id);
            if (c == nullptr || c->parent == nullptr) return;
            if (first != nullptr && c->parent != first->parent) return; // nur innerhalb einer Ebene
            if (first == nullptr || c->indexInParent() < first->indexInParent()) first = c;
            if (last == nullptr || c->indexInParent() > last->indexInParent()) last = c;
        }
        parentId = first->parent->id;
        if (delta < 0)
        {
            Cue* prev = first->indexInParent() > 0 ? first->parent->children[(size_t) first->indexInParent() - 1].get() : nullptr;
            if (prev == nullptr) return;
            beforeId = prev->id;
        }
        else
        {
            Cue* next = last->nextSibling();
            if (next == nullptr) return;
            if (Cue* after = next->nextSibling()) beforeId = after->id; // sonst ans Ende
        }
    }
    moveSelectedTo (parentId, beforeId);
}

void CueListView::setAllCollapsed (bool collapse)
{
    collapsed.clear();
    if (collapse)
    {
        app::ShowController::Guard g (controller.modelLock());
        controller.workspace().forEach ([this] (Cue& c) { if (c.type == CueType::Group && ! c.children.empty()) collapsed.insert (c.id); });
    }
    refresh();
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
