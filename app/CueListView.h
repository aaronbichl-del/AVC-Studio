// AVC Studio – Cue-Liste (Tabelle mit Playhead, Status, Wartezeiten, Drag & Drop)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Selection.h"
#include "ShowController.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <map>
#include <set>

namespace avc::ui
{
class CueListView : public juce::Component,
                    public juce::TooltipClient,
                    private juce::ListBoxModel,
                    public juce::DragAndDropTarget,
                    public juce::FileDragAndDropTarget,
                    private juce::ChangeListener,
                    private juce::Timer
{
public:
    CueListView (app::ShowController& controller, Selection& selection);
    ~CueListView() override;

    void refresh ();
    void scrollToCue (const CueId& id);
    CueId neighbour (const CueId& id, int delta) const; // sichtbare Nachbarzeile (leer am Rand)
    void selectAll ();
    // Zelle direkt bearbeiten (wie QLab: N, Q, T, E, D, W)
    enum class EditField { Number, Name, Target, PreWait, Action, PostWait, Memo };
    void startEdit (const CueId& id, EditField field, int memo = 0);
    void moveSelection (int delta);          // ausgewählte Cues eine Zeile hoch/runter (gleiche Ebene)
    void setAllCollapsed (bool collapse);    // alle Gruppen auf- oder zuklappen
    void startRename (const CueId& id, bool number) { startEdit (id, number ? EditField::Number : EditField::Name); }

    // Kontextmenü (wird von außen befüllt)
    std::function<void (const CueId& clicked, juce::Point<int> screenPos)> onContextMenu;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void resized () override;

    // Drag & Drop innerhalb der Liste
    bool isInterestedInDragSource (const SourceDetails&) override;
    void itemDragMove (const SourceDetails&) override;
    void itemDragExit (const SourceDetails&) override;
    void itemDropped (const SourceDetails&) override;
    // Dateien aus dem Explorer
    bool isInterestedInFileDrag (const juce::StringArray&) override { return ! controller.showMode; }
    void fileDragMove (const juce::StringArray&, int x, int y) override;
    void fileDragExit (const juce::StringArray&) override;
    void filesDropped (const juce::StringArray& files, int x, int y) override;

    void showColumnMenu (); // Spalten ein-/ausblenden (Rechtsklick auf die Kopfzeile oder Menü)
    juce::String getTooltip () override; // Kopfzeile: Bedeutung der Spalte

private:
    struct Row
    {
        Cue* cue = nullptr;
        int depth = 0;
    };
    struct Columns
    {
        juce::Rectangle<int> status, number, name, target, preWait, action, postWait, cont, notes;
        std::vector<juce::Rectangle<int>> memos; // Memo-Spalten vor der Nummer
        juce::StringArray memoTitles;
    };

    void mouseDown (const juce::MouseEvent&) override; // Rechtsklick auf die Kopfzeile: Spalten wählen
    void setMemoColumnCount (int n);
    void renameMemoColumns ();
    int getNumRows () override { return (int) rows.size(); }
    void paintListBoxItem (int row, juce::Graphics&, int width, int height, bool selected) override;
    void selectedRowsChanged (int lastRow) override;
    void listBoxItemClicked (int row, const juce::MouseEvent&) override;
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override;
    void backgroundClicked (const juce::MouseEvent&) override;
    juce::var getDragSourceDescription (const juce::SparseSet<int>& rows) override;
    juce::String getTooltipForRow (int row) override; // Symbole der Zeile erklären

    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback () override;

    Columns columns (int width, int height) const;
    void addRows (Cue& parent, int depth);
    void syncSelectionToList ();
    void updateDropTarget (int x, int y);
    void moveSelectedTo (const CueId& parentId, const CueId& beforeId);
    void refreshBrokenCache ();

    app::ShowController& controller;
    Selection& selection;
    juce::ListBox list;
    std::vector<Row> rows;
    std::set<CueId> collapsed;
    std::map<CueId, juce::String> broken;
    std::map<CueId, RunInfo> runInfo;   // je Paint neu
    bool updatingSelection = false;
    int dropRow = -1;      // Einfügemarke vor dieser Zeile (== rows.size(): ans Ende)
    bool dropInto = false; // in Gruppe ablegen
    int tick = 0;
    std::unique_ptr<juce::TextEditor> renameEditor;
    std::vector<std::unique_ptr<juce::TextEditor>> retiredEditors; // werden asynchron freigegeben
    void retireEditor ();
};
} // namespace avc::ui
