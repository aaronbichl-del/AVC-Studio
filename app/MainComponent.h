// AVC Studio – Hauptfenster: GO-Leiste, Listen, Cue-Liste/Cart, laufende Cues, Inspector, Menüs
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "SimpleView.h"

#include "CueListView.h"
#include "Inspector.h"
#include "SettingsWindow.h"
#include "Preflight.h"
#include "RehearsalNotes.h"
#include "HardwareTest.h"
#include "RemoteWindow.h"
#include "ScheduleWindow.h"
#include "MacroWindow.h"
#include "TransportViews.h"
#include "ScheduleBanner.h"
#include "CrashGuard.h"
#include "VideoPreview.h"
#include "ToolWindows.h"
#include "ControlWindows.h"

namespace avc::ui
{
class MainComponent : public juce::Component,
                      public juce::ApplicationCommandTarget,
                      public juce::MenuBarModel,
                      public juce::DragAndDropContainer,
                      private juce::ChangeListener,
                      private juce::Timer
{
public:
    MainComponent (app::ShowController& controller, juce::ApplicationCommandManager& commands);
    ~MainComponent() override;

    void resized () override;
    void paint (juce::Graphics&) override;
    void applyShotOptions ();
    // Prüfhilfe (AVC_TEST_DROP): Dateien wie per Drag & Drop in Liste bzw. Cart fallen lassen
    void dropFilesForTest (const juce::StringArray& files, int round);
    bool keyPressed (const juce::KeyPress&) override;

    // Befehle
    juce::ApplicationCommandTarget* getNextCommandTarget () override { return nullptr; }
    void getAllCommands (juce::Array<juce::CommandID>&) override;
    void getCommandInfo (juce::CommandID, juce::ApplicationCommandInfo&) override;
    bool perform (const InvocationInfo&) override;

    // Menü
    juce::StringArray getMenuBarNames () override;
    juce::PopupMenu getMenuForIndex (int index, const juce::String& name) override;
    void menuItemSelected (int, int) override {}

    // Datei-Befehle (auch für das Schließen des Fensters)
    void askToSaveThen (std::function<void()> next);
    void openFile (const juce::File& f);
    void checkAutosave ();
    // Beim Start: ist die letzte Sitzung abgestürzt, Fortsetzen an der letzten Stelle anbieten; sonst automatische Sicherung
    void checkPreviousSession (const app::crash::Previous& prev);

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback () override;

    void rebuildListTabs ();
    void showList (const CueId& listId);
    void newCue (CueType type);
    void deleteSelected ();
    void copySelected (bool cut);
    void paste ();
    void duplicateSelected ();
    void newShowScene (bool mute = false);
    void groupSelected ();
    void renumberSelected ();
    void loadSelectedToTime ();
    void adjustSelectedLevels ();
    void movePlayhead (int delta);
    void showAbout ();
    void showContextMenu (const CueId& clicked, juce::Point<int> screenPos);
    void showListMenu (int tabIndex);
    void revealCue (const CueId& list, const CueId& cue);
    void pasteProperties ();
    void toggleRecording ();
    void jumpToTargets ();
    void saveAsTemplate ();
    void newFromTemplate (const juce::File& f);
    void saveAs (std::function<void (bool)> done = {});
    void save (std::function<void (bool)> done = {});
    std::vector<CueId> topLevelSelection () const;
    void editSelectedCues (const juce::String& label, std::function<void (Cue&)> fn);
    void editNotes ();
    void selectCueByNumber (bool movePlayhead);
    void movePlayheadToSequence (int delta);
    bool doubleTap (double& last);           // zweiter Tastendruck innerhalb von 0,5 s (QLab: Esc Esc = sofort stoppen)
    double lastPanicTap = 0.0, lastPanicSelTap = 0.0;
    void applyStartSimple ();
    bool inspectorHidden = false, sidebarHidden = false, previewHidden = false;

    app::ShowController& controller;
    juce::ApplicationCommandManager& commands;
    // Erklärtexte beim Verweilen mit der Maus – ein Fenster für die ganze App (auch Einstellungen und Werkzeugfenster)
    juce::TooltipWindow tooltipWindow { nullptr, 700 };
    // Klick außerhalb eines Textfeldes gibt den Tastaturfokus an die Cue-Liste zurück (wie in QLab)
    struct FocusKeeper : juce::MouseListener
    {
        explicit FocusKeeper (juce::Component& o) : owner (o) {}
        void mouseDown (const juce::MouseEvent&) override;
        juce::Component& owner;
    };
    FocusKeeper focusKeeper { *this };
    juce::String commandTip (juce::CommandID id, const juce::String& text) const; // Text plus aktuelles Tastenkürzel
    std::function<juce::String()> tipFor (juce::CommandID id, juce::String text) { return [this, id, text] { return commandTip (id, text); }; }
    Selection selection;
    HeaderBar header;
    StatusBar statusBar;
    ScheduleBanner scheduleBanner;
    juce::TabbedButtonBar listTabs { juce::TabbedButtonBar::TabsAtTop };
    icons::IconButton addListButton { "Neue Liste", icons::Icon::Plus };
    std::vector<std::unique_ptr<icons::IconButton>> cueButtons;
    icons::IconButton outputsButton { "Video-Ausgabe", icons::Icon::Monitor },
                      showModeButton { "Show-Modus", icons::Icon::Lock },
                      remoteButton { "Fernbedienung", icons::Icon::Network },
                      settingsButton { "Einstellungen", icons::Icon::Settings },
                      loopButton { "Loop", icons::Icon::Loop };
    // Loop der Auswahl: −1 = kein wiederholbarer Cue gewählt, 0 = aus, 1 = endlos
    int selectionLoopState ();
    void toggleSelectionLoop ();
    juce::Rectangle<int> listCard, inspectorCard;
    CueListView cueList;
    CartView cartView;
    ActiveCuesPanel activePanel;
    VideoPreviewPanel videoPreview { controller };
    Inspector inspector;
    juce::StretchableLayoutManager layout;
    std::unique_ptr<juce::StretchableLayoutResizerBar> resizer;
    std::unique_ptr<SettingsWindow> settingsWindow;
    int pendingSettingsTab = -1; // Reiter, der beim nächsten Öffnen der Einstellungen gewählt wird (-1 = unverändert)
    std::unique_ptr<SimpleView> simpleView;   // einfache Bedienung (Play/Pause/Stop) über dem ganzen Fenster
    void setSimpleMode (bool on);
    std::unique_ptr<StatusWindow> statusWindow;
    std::unique_ptr<PreflightWindow> preflightWindow;
    std::unique_ptr<RehearsalNotesWindow> notesWindow;
    std::unique_ptr<ScheduleWindow> scheduleWindow;
    std::unique_ptr<RemoteWindow> remoteWindow;
    std::unique_ptr<HardwareTestWindow> hardwareTestWindow;
    std::unique_ptr<MacroWindow> macroWindow;
    std::unique_ptr<juce::DocumentWindow> dashboardWindow;
    std::unique_ptr<FindWindow> findWindow;
    std::unique_ptr<LauncherWindow> launcherWindow;
    std::unique_ptr<OverridesWindow> overridesWindow;
    std::unique_ptr<TimecodeWindow> timecodeWindow;
    std::unique_ptr<juce::FileChooser> chooser;
    std::vector<CueId> listIds;
    CueId lastStandby;
    juce::uint32 lastEscape = 0;
    bool updatingTabs = false;
};
} // namespace avc::ui
