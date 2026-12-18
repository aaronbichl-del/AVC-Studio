// SPDX-License-Identifier: AGPL-3.0-or-later
#include "MainComponent.h"

#include <avc/Avantis.h>
#include <avc/CueSheet.h>

#include "LoudnessTool.h"

#include <avc/CueTools.h>

#include "ShowControl.h"
#include "StreamDeckInstall.h"

#include "LightViews.h"
#include "TriggerPickers.h"

#include <avc/LightCommand.h>

namespace avc::ui
{
namespace cmd
{
    enum : juce::CommandID
    {
        fileNew = 0x1000, fileOpen, fileSave, fileSaveAs, fileSaveTemplate,
        editUndo = 0x2000, editRedo, editCut, editCopy, editPaste, editDuplicate, editDelete, editSelectAll, editRenumber, editGroup, editRename,
        editFind, editPasteProps,
        cueAudio = 0x3000, cueVideo, cueText, cueFade, cueGroup, cueMemo, cueWait, cueStart, cueStop, cuePause, cueLoad, cueReset,
        cueGoTo, cueTarget, cueArm, cueDisarm, cueDevamp, newList, newCart,
        cueMic, cueLight, cueNetwork, cueMidi, cueTimecode, cueScript, cueCamera, cueMidiFile, cueShowScene, cueShowMute,
        playGo = 0x4000, playPanic, playStopAll, playPauseAll, playResumeAll, playStartSelected, playStopSelected, playAudition,
        playLoadToTime, playheadUp, playheadDown, playPauseSelected,
        viewSettings = 0x5000, viewStatus, viewOutputs, viewShowMode, viewFollowPlayhead, viewDashboard,
        toolsLauncher = 0x6000, toolsRevertFade, toolsRecord, toolsJumpToTarget, toolsHighlightRelated, viewOverrides, viewTimecode, toolsStreamDeck, toolsMakeTemplate, toolsClearTemplate,
        // Bedienung wie QLab 5 (Tasten siehe getCommandInfo)
        qEditNumber = 0x7000, qEditName, qEditNotes, qEditTarget, qEditPreWait, qEditAction, qEditPostWait, qCycleContinue, qFlag,
        qDeleteNumbers, qMoveUp, qMoveDown, qLoadSelected, qSelectNext, qSelectPrev, qPlayheadNextSeq, qPlayheadPrevSeq,
        qExpandAll, qCollapseAll, qEditMode, qShowModeOn, qSelectCue, qPlayheadToCue, qLevelsFromTarget, qGeometryFromTarget, qAdjustLevels,
        qToggleInspector, qToggleSidebar, qPanicSelected, qSliceNext, qSlicePrev, qSimpleMode, qColumns, qPreflight, qShowLogs, qExportSheet, qRehearsalNote, qRehearsalNotes, qLoudness, qRehearseFrom, qVideoPreview, qToggleLoop, qSchedule, qMacros, qCrashReports, qRemote, qHardwareTest
    };

    CueType typeFor (juce::CommandID id)
    {
        switch (id)
        {
            case cueAudio: return CueType::Audio;   case cueVideo: return CueType::Video;   case cueText: return CueType::Text;
            case cueFade: return CueType::Fade;     case cueGroup: return CueType::Group;   case cueMemo: return CueType::Memo;
            case cueWait: return CueType::Wait;     case cueStart: return CueType::Start;   case cueStop: return CueType::Stop;
            case cuePause: return CueType::Pause;   case cueLoad: return CueType::Load;     case cueReset: return CueType::Reset;
            case cueGoTo: return CueType::GoTo;     case cueTarget: return CueType::Target; case cueArm: return CueType::Arm;
            case cueDisarm: return CueType::Disarm; case cueMic: return CueType::Mic;     case cueLight: return CueType::Light;
            case cueNetwork: return CueType::Network; case cueMidi: return CueType::Midi; case cueTimecode: return CueType::Timecode;
            case cueScript: return CueType::Script; case cueCamera: return CueType::Camera; case cueMidiFile: return CueType::MidiFile; default: return CueType::Devamp;
        }
    }
} // namespace cmd

namespace
{
    // Kurzbeschreibung je Cue-Typ für die Werkzeugleiste
    juce::String cueTypeHint (CueType t)
    {
        switch (t)
        {
            case CueType::Audio:   return tr ("spielt eine Audiodatei über einen Audio-Patch");
            case CueType::Video:   return tr ("spielt Video oder ein Standbild auf einer Video-Stage");
            case CueType::Text:    return tr ("blendet gestalteten Text auf einer Video-Stage ein");
            case CueType::Camera:  return tr ("zeigt eine Live-Quelle: Kamera, NDI, Spout oder Webseite");
            case CueType::Fade:    return tr ("blendet Pegel, Geometrie oder Licht des Ziel-Cues auf neue Werte");
            case CueType::Group:   return tr ("fasst Cues zusammen (nacheinander, gleichzeitig, zufällig oder als Playlist)");
            case CueType::Memo:    return tr ("Notiz in der Liste, tut nichts");
            case CueType::Wait:    return tr ("wartet nur seine Dauer ab");
            case CueType::Start:   return tr ("startet den Ziel-Cue");
            case CueType::Stop:    return tr ("stoppt den Ziel-Cue");
            case CueType::Light:   return tr ("setzt Scheinwerfer über Art-Net/sACN, mit Fadezeit");
            case CueType::Network: return tr ("sendet OSC- oder Text-Nachrichten an andere Geräte");
            case CueType::Midi:    return tr ("sendet MIDI, MSC oder SysEx");
            default:               return {};
        }
    }
} // namespace

juce::String MainComponent::commandTip (juce::CommandID id, const juce::String& text) const
{
    juce::Array<juce::KeyPress> keys;
    if (auto* km = commands.getKeyMappings()) keys = km->getKeyPressesAssignedToCommand (id);
    return tipWithKeys (text, keys);
}

MainComponent::MainComponent (app::ShowController& c, juce::ApplicationCommandManager& cm)
    : controller (c), commands (cm), header (c, selection), statusBar (c), cueList (c, selection), cartView (c, selection),
      activePanel (c, selection), inspector (c, selection)
{
    if (! controller.workspace().lists.empty())
        selection.list = controller.workspace().lists.front()->id;

    header.onGo = [this] { commands.invokeDirectly (cmd::playGo, true); };
    header.onPanic = [this] { commands.invokeDirectly (cmd::playPanic, true); };
    header.onPauseAll = [this] { controller.pauseAll(); };
    header.onResumeAll = [this] { controller.resumeAll(); };
    // Tastenauswahl im Inspector: Tasten, die schon einen Befehl auslösen, sind für Cues gesperrt
    keyInUse() = [this] (const juce::KeyPress& k)
    {
        if (auto* km = commands.getKeyMappings())
            if (const auto id = km->findCommandForKeyPress (k); id != 0)
                return commands.getNameOfCommand (id);
        return juce::String();
    };
    header.setTooltips (tipFor (cmd::playGo, tr ("GO: startet den Standby-Cue und rückt den Playhead weiter")),
                        tipFor (cmd::playPanic, tr ("Alle laufenden Cues ausblenden und stoppen; zweimal = sofort")),
                        tipFor (cmd::playPauseAll, tr ("Alle laufenden Cues pausieren")),
                        tipFor (cmd::playResumeAll, tr ("Alle pausierten Cues fortsetzen")));
    addAndMakeVisible (header);
    statusBar.onClick = [this] { commands.invokeDirectly (cmd::viewStatus, true); };
    statusBar.onScheduleClick = [this] { commands.invokeDirectly (cmd::qSchedule, true); };
    controller.onDeviceLost = [] (const juce::String& name)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("AUDIOGERÄT AUSGEFALLEN"),
            name + tr (" ist nicht mehr da. Es wird NICHT auf ein anderes Gerät gewechselt – bis es zurück ist, kommt kein Ton. "
                      "Kabel und Strom prüfen; das Gerät wird automatisch wieder geöffnet. Ein anderes Gerät kann in den Einstellungen gewählt werden."));
    };
    // Backup hat übernommen: unübersehbar melden; zurück in Bereitschaft nur bewusst
    controller.onNewCueRequest = [this] (CueType t) { newCue (t); };
    controller.onSelectRequest = [this] (const CueId& id)
    {
        {
            app::ShowController::Guard g (controller.modelLock());
            if (const Cue* c = controller.workspace().find (id))
                if (const Cue* l = controller.workspace().listOf (c)) selection.list = l->id;
        }
        selection.setSingle (id);
        controller.selectedCueId = id;
    };
    controller.onBackupTakeover = [this]
    {
        auto* w = new juce::AlertWindow (tr ("BACKUP AKTIV"),
            tr ("Vom Hauptrechner kommt kein Lebenszeichen mehr. Dieser Rechner hat Ton und Licht übernommen und spielt weiter.\n\n"
                "Erst zurück in Bereitschaft schalten, wenn der Hauptrechner wieder sicher läuft."), juce::MessageBoxIconType::WarningIcon);
        w->addButton (tr ("Aktiv bleiben"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->addButton (tr ("Zurück in Bereitschaft"), 1);
        w->enterModalState (true, juce::ModalCallbackFunction::create ([this] (int r) { if (r == 1) controller.backupBackToStandby(); }), true);
    };
    addAndMakeVisible (statusBar);
    addChildComponent (scheduleBanner); // erscheint nur kurz vor einem automatischen Start
    scheduleBanner.onToggle = [this]
    {
        if (auto up = controller.upcomingShow()) controller.setStartSkipped (up->entryId, up->day, ! up->skipped);
    };

    listTabs.setMinimumTabScaleFactor (0.6);
    addAndMakeVisible (listTabs);
    addListButton.showBackground = false;
    addListButton.setTooltip (tr ("Neue Cue-Liste oder neues Cue-Cart anlegen"));
    addListButton.onClick = [this]
    {
        juce::PopupMenu m;
        m.addItem (1, tr ("Neue Cue-Liste"));
        m.addItem (2, tr ("Neues Cue-Cart"));
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (addListButton), [this] (int r)
        {
            if (r == 1) commands.invokeDirectly (cmd::newList, true);
            if (r == 2) commands.invokeDirectly (cmd::newCart, true);
        });
    };
    addAndMakeVisible (addListButton);

    // Werkzeugleiste: neue Cues
    const std::pair<juce::CommandID, CueType> newCues[] = {
        { cmd::cueAudio, CueType::Audio }, { cmd::cueVideo, CueType::Video }, { cmd::cueText, CueType::Text },
        { cmd::cueCamera, CueType::Camera }, { cmd::cueFade, CueType::Fade }, { cmd::cueGroup, CueType::Group }, { cmd::cueMemo, CueType::Memo },
        { cmd::cueWait, CueType::Wait }, { cmd::cueStart, CueType::Start }, { cmd::cueStop, CueType::Stop },
        { cmd::cueLight, CueType::Light }, { cmd::cueNetwork, CueType::Network }, { cmd::cueMidi, CueType::Midi } };
    for (auto [id, type] : newCues)
    {
        auto b = std::make_unique<icons::IconButton> (juce::String::fromUTF8 (displayName (type)), icons::iconFor (type), icons::colourFor (type));
        b->tooltipText = tipFor (id, tr ("Neuer ") + juce::String::fromUTF8 (displayName (type)) + tr ("-Cue: ") + cueTypeHint (type));
        b->onClick = [this, id = id] { commands.invokeDirectly (id, true); };
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (*b);
        cueButtons.push_back (std::move (b));
    }
    outputsButton.label = tr ("Video-Ausgabe");
    outputsButton.onClick = [this] { commands.invokeDirectly (cmd::viewOutputs, true); };
    remoteButton.label = tr ("Fernbedienung");
    remoteButton.onClick = [this] { commands.invokeDirectly (cmd::qRemote, true); };
    remoteButton.tooltipText = [] { return tr ("Fernbedienung: Show mit Handy oder Tablet im Browser bedienen – Schalter, Adresse und QR-Code. Leuchtet orange, wenn sie an ist."); };
    showModeButton.label = tr ("Show-Modus");
    showModeButton.onClick = [this] { commands.invokeDirectly (cmd::viewShowMode, true); };
    outputsButton.tooltipText = tipFor (cmd::viewOutputs, tr ("Video-Ausgänge aller Stages ein- oder ausblenden"));
    showModeButton.tooltipText = tipFor (cmd::viewShowMode, tr ("Show-Modus: sperrt jede Bearbeitung für die Vorstellung; GO und Stopp bleiben bedienbar"));
    settingsButton.tooltipText = tipFor (cmd::viewSettings, tr ("Einstellungen: Audio, Video-Stages, Show Control, Licht, Workspace"));
    settingsButton.onClick = [this] { commands.invokeDirectly (cmd::viewSettings, true); };
    loopButton.label = tr ("Loop");
    loopButton.onClick = [this] { commands.invokeDirectly (cmd::qToggleLoop, true); };
    loopButton.tooltipText = tipFor (cmd::qToggleLoop, tr ("Loop: gewählte Audio-, Video- und MIDI-Datei-Cues endlos wiederholen "
                                                            "(Playlist-Gruppen: Liste wiederholen). Leuchtet orange, wenn der Loop an ist.\n"
                                                            "Beenden während der Wiedergabe: Devamp-Cue oder Stopp; Anzahl der Durchläufe im Reiter „Zeit & Loops“."));
    for (auto* b : { &outputsButton, &remoteButton, &showModeButton, &settingsButton, &loopButton })
    {
        b->setWantsKeyboardFocus (false);
        addAndMakeVisible (*b);
    }

    addAndMakeVisible (cueList);
    addChildComponent (cartView);
    addAndMakeVisible (activePanel);
    addAndMakeVisible (videoPreview);
    addAndMakeVisible (inspector);
    cueList.onContextMenu = [this] (const CueId& id, juce::Point<int> p) { showContextMenu (id, p); };
    cartView.onContextMenu = [this] (const CueId& id, juce::Point<int> p) { showContextMenu (id, p); };

    layout.setItemLayout (0, 120, -1.0, -0.62); // Liste
    layout.setItemLayout (1, 10, 10, 10);       // Trenner
    layout.setItemLayout (2, 160, -0.8, -0.38); // Inspector
    resizer = std::make_unique<juce::StretchableLayoutResizerBar> (&layout, 1, false);
    addAndMakeVisible (*resizer);

    controller.addChangeListener (this);
    rebuildListTabs();
    // Liste und Cart holen den Fokus beim Klick selbst (vor der Auswahl, damit offene Eingaben übernommen werden);
    // der Inspector regelt das bei jedem Neuaufbau selbst
    for (auto* c : getChildren())
        if (c != &cueList && c != &cartView && c != &inspector)
        {
            c->setMouseClickGrabsKeyboardFocus (false);
            keepKeysForCueList (*c);
        }
    setWantsKeyboardFocus (true);
    juce::Desktop::getInstance().addGlobalMouseListener (&focusKeeper);
    startTimerHz (10);
    setSize (1400, 900);
    applyStartSimple();
}

void MainComponent::applyStartSimple ()
{
    bool simple;
    {
        app::ShowController::Guard g (controller.modelLock());
        simple = controller.workspace().settings.startSimple;
    }
    if (simple) setSimpleMode (true);
}

void MainComponent::setSimpleMode (bool on)
{
    if (on == (simpleView != nullptr)) return;
    if (on)
    {
        controller.showMode = true; // nichts bearbeiten
        simpleView = std::make_unique<SimpleView> (controller);
        simpleView->onLeave = [this]
        {
            askPasscode (controller, tr ("Vollansicht öffnen"), [this]
            {
                juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<MainComponent> (this)] { if (safe) safe->setSimpleMode (false); });
            });
        };
        addAndMakeVisible (*simpleView);
        simpleView->setBounds (getLocalBounds());
    }
    else
        simpleView.reset();
    commands.commandStatusChanged();
    grabKeyboardFocus();
}

MainComponent::~MainComponent()
{
    juce::Desktop::getInstance().removeGlobalMouseListener (&focusKeeper);
    keyInUse() = nullptr;
    controller.onNewCueRequest = nullptr;
    controller.onSelectRequest = nullptr;
    controller.selectedCueId.clear();
    controller.removeChangeListener (this);
}

void MainComponent::paint (juce::Graphics& g)
{
    g.fillAll (colours::background);
    drawCard (g, listCard.toFloat(), 10.0f);
    drawCard (g, inspectorCard.toFloat(), 10.0f);
}

void MainComponent::resized ()
{
    auto r = getLocalBounds();
    statusBar.setBounds (r.removeFromBottom (28));
    header.setBounds (r.removeFromTop (150));
    r.reduce (10, 0);
    r.removeFromBottom (10);
    if (scheduleBanner.isVisible())
    {
        scheduleBanner.setBounds (r.removeFromTop (ScheduleBanner::kHeight));
        r.removeFromTop (6);
    }

    // Werkzeugleiste
    auto bar = r.removeFromTop (44).withTrimmedBottom (8);
    settingsButton.setBounds (bar.removeFromRight (36));
    bar.removeFromRight (6);
    showModeButton.setBounds (bar.removeFromRight (132));
    bar.removeFromRight (6);
    remoteButton.setBounds (bar.removeFromRight (148));
    bar.removeFromRight (6);
    outputsButton.setBounds (bar.removeFromRight (148));
    bar.removeFromRight (16);
    loopButton.setBounds (bar.removeFromRight (116));
    bar.removeFromRight (12);
    for (auto it = cueButtons.rbegin(); it != cueButtons.rend(); ++it)
    {
        (*it)->setBounds (bar.removeFromRight (36));
        bar.removeFromRight (4);
    }
    bar.removeFromRight (12);
    addListButton.setBounds (bar.removeFromRight (32).reduced (2));
    listTabs.setBounds (bar);

    if (! sidebarHidden)
    {
        auto right = r.removeFromRight (340).withTrimmedLeft (10);
        if (! previewHidden)
        {
            videoPreview.setBounds (right.removeFromTop (videoPreview.preferredHeight (right.getWidth())));
            right.removeFromTop (10);
        }
        activePanel.setBounds (right);
    }

    // Liste und Inspector mit verschiebbarem Trenner (Strg+I blendet den Inspector aus, wie in QLab)
    juce::Component* listComp = cartView.isVisible() ? static_cast<juce::Component*> (&cartView) : &cueList;
    resizer->setVisible (! inspectorHidden);
    if (inspectorHidden)
    {
        listCard = r;
        inspectorCard = {};
        listComp->setBounds (listCard.reduced (1, 6));
    }
    else
    {
        juce::Component* comps[] = { listComp, resizer.get(), &inspector };
        layout.layOutComponents (comps, 3, r.getX(), r.getY(), r.getWidth(), r.getHeight(), true, true);
        listCard = listComp->getBounds();
        inspectorCard = inspector.getBounds();
        listComp->setBounds (listCard.reduced (1, 6));
        inspector.setBounds (inspectorCard.reduced (1, 1));
    }
    if (cartView.isVisible()) cueList.setBounds (cartView.getBounds());
    else cartView.setBounds (cueList.getBounds());
    if (simpleView != nullptr) simpleView->setBounds (getLocalBounds());
}

// Prüfhilfe für Bildschirmfotos (siehe Main.cpp)
void MainComponent::applyShotOptions ()
{
    auto env = [] (const char* n) { return juce::SystemStats::getEnvironmentVariable (n, {}); };
    if (env ("AVC_SHOT_LIST").isNotEmpty())
    {
        const int i = env ("AVC_SHOT_LIST").getIntValue();
        if (i >= 0 && i < (int) listIds.size()) showList (listIds[(size_t) i]);
    }
    if (env ("AVC_SHOT_SELECT").isNotEmpty())
    {
        CueId id;
        {
            app::ShowController::Guard g (controller.modelLock());
            if (const Cue* c = controller.workspace().findByNumber (env ("AVC_SHOT_SELECT").toStdString())) id = c->id;
        }
        const bool keep = selection.followPlayhead;
        selection.followPlayhead = false;
        selection.setSingle (id);
        selection.followPlayhead = keep;
    }
    if (env ("AVC_SHOT_TAB").isNotEmpty())
        inspector.showTab (env ("AVC_SHOT_TAB"));
    // AVC_SHOT_CMD=0x2010,0x6000 führt Befehle aus (z. B. Fenster öffnen)
    for (auto& id : juce::StringArray::fromTokens (env ("AVC_SHOT_CMD"), ",", ""))
        commands.invokeDirectly (id.trim().getHexValue32(), false);
    if (env ("AVC_SHOT_TESTPATTERN").isNotEmpty()) media::StageView::testPattern = true;
    if (env ("AVC_SHOT_SETTINGS").isNotEmpty() && settingsWindow != nullptr) // Reiter der Einstellungen
        settingsWindow->content().showTab (env ("AVC_SHOT_SETTINGS").getIntValue());
    for (auto& n : juce::StringArray::fromTokens (env ("AVC_SHOT_START"), ",", ""))
    {
        CueId id;
        {
            app::ShowController::Guard g (controller.modelLock());
            if (const Cue* c = controller.workspace().findByNumber (n.trim().toStdString())) id = c->id;
        }
        if (! id.empty()) controller.startCue (id);
    }
}

// ===================================================================== Listen

void MainComponent::rebuildListTabs ()
{
    updatingTabs = true;
    listTabs.clearTabs();
    listIds.clear();
    int current = 0;
    {
        app::ShowController::Guard g (controller.modelLock());
        for (auto& l : controller.workspace().lists)
        {
            const bool cart = l->type == CueType::CueCart;
            listTabs.addTab (juce::String::fromUTF8 (l->displayName().c_str()), cart ? colours::loaded : colours::panelLight, -1);
            if (l->id == selection.list) current = (int) listIds.size();
            listIds.push_back (l->id);
        }
    }
    listTabs.setCurrentTabIndex (current, false);
    updatingTabs = false;
    for (int i = 0; i < listTabs.getNumTabs(); ++i)
        if (auto* b = listTabs.getTabButton (i))
            b->onClick = [this, i] { showList (listIds[(size_t) i]); };
    keepKeysForCueList (listTabs);
    if (! listIds.empty() && std::find (listIds.begin(), listIds.end(), selection.list) == listIds.end())
        showList (listIds.front());
}

void MainComponent::showList (const CueId& listId)
{
    selection.list = listId;
    bool cart = false;
    {
        app::ShowController::Guard g (controller.modelLock());
        if (const Cue* l = controller.workspace().find (listId)) cart = l->type == CueType::CueCart;
    }
    for (int i = 0; i < (int) listIds.size(); ++i)
        if (listIds[(size_t) i] == listId) listTabs.setCurrentTabIndex (i, false);
    cartView.setVisible (cart);
    cueList.setVisible (! cart);
    selection.set ({});
    cueList.refresh();
    resized();
}

void MainComponent::showListMenu (int tabIndex)
{
    if (tabIndex < 0 || tabIndex >= (int) listIds.size()) return;
    const CueId id = listIds[(size_t) tabIndex];
    juce::PopupMenu m;
    m.addItem (1, tr ("Umbenennen …"), ! controller.showMode);
    m.addItem (2, tr ("Löschen"), ! controller.showMode && listIds.size() > 1);
    m.showMenuAsync ({}, [this, id] (int r)
    {
        if (r == 1)
        {
            auto* w = new juce::AlertWindow (tr ("Liste umbenennen"), {}, juce::MessageBoxIconType::NoIcon);
            juce::String current;
            { app::ShowController::Guard g (controller.modelLock()); if (Cue* l = controller.workspace().find (id)) current = juce::String::fromUTF8 (l->name.c_str()); }
            w->addTextEditor ("name", current);
            w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
            w->addButton (tr ("Abbrechen"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
            w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, id] (int res)
            {
                if (res == 1)
                {
                    const auto name = w->getTextEditorContents ("name").toStdString();
                    controller.edit (tr ("Liste umbenennen"), [id, name] (Workspace& ws) { if (Cue* l = ws.find (id)) l->name = name; });
                }
            }), true);
        }
        if (r == 2)
            controller.edit (tr ("Liste löschen"), [id] (Workspace& ws)
            {
                ws.lists.erase (std::remove_if (ws.lists.begin(), ws.lists.end(), [&] (auto& l) { return l->id == id; }), ws.lists.end());
            });
    });
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    rebuildListTabs();
    commands.commandStatusChanged();
}

void MainComponent::timerCallback ()
{
    // Fenstertitel und Vorladen des Standby-Cues
    if (auto* w = findParentComponentOfClass<juce::DocumentWindow>())
    {
        const auto t = tr ("AVC Studio – ") + controller.title() + (controller.showMode ? tr ("  [SHOW-MODUS]") : juce::String());
        if (w->getName() != t) w->setName (t);
    }
    controller.selectedCueId = selection.primary();
    outputsButton.setToggleState (controller.stages().areOutputsVisible(), juce::dontSendNotification);
    showModeButton.setToggleState (controller.showMode, juce::dontSendNotification);
    remoteButton.setToggleState (controller.control().remoteAddress().isNotEmpty(), juce::dontSendNotification);
    for (auto& b : cueButtons) b->setEnabled (! controller.showMode);
    {
        const int loopState = selectionLoopState();
        loopButton.setEnabled (loopState >= 0 && ! controller.showMode);
        loopButton.setToggleState (loopState == 1, juce::dontSendNotification);
    }
    {
        // Vorwarnung vor automatischem Start (Spielplan)
        const bool changed = scheduleBanner.update (controller.upcomingShow());
        if (changed)
        {
            scheduleBanner.setVisible (scheduleBanner.isShown());
            resized();
        }
    }
    CueId standby;
    {
        app::ShowController::Guard g (controller.modelLock());
        standby = controller.engine().playhead (selection.list);
        if (standby != lastStandby)
            if (const Cue* c = controller.workspace().find (standby))
                if (isMediaCue (c->type))
                    controller.host().prepare (*c, controller.engine().loadedOffset (c->id).value_or (0.0));
    }
    if (standby != lastStandby)
    {
        lastStandby = standby;
        cueList.scrollToCue (standby);
    }
    // Rechtsklick auf Listen-Reiter
    for (int i = 0; i < listTabs.getNumTabs(); ++i)
        if (auto* b = listTabs.getTabButton (i))
            if (b->onStateChange == nullptr)
                b->onStateChange = [this, i, b]
                {
                    if (b->isDown() && juce::ModifierKeys::getCurrentModifiers().isPopupMenu()) showListMenu (i);
                };
}

// ===================================================================== Befehle

void MainComponent::getAllCommands (juce::Array<juce::CommandID>& c)
{
    using namespace cmd;
    c.addArray ({ fileNew, fileOpen, fileSave, fileSaveAs, fileSaveTemplate, editFind, editPasteProps,
                  toolsLauncher, toolsRevertFade, toolsRecord, toolsJumpToTarget, toolsHighlightRelated, viewDashboard, viewOverrides, viewTimecode, toolsStreamDeck, toolsMakeTemplate, toolsClearTemplate,
                  editUndo, editRedo, editCut, editCopy, editPaste, editDuplicate, editDelete, editSelectAll, editRenumber, editGroup, editRename,
                  cueAudio, cueVideo, cueText, cueFade, cueGroup, cueMemo, cueWait, cueStart, cueStop, cuePause, cueLoad, cueReset,
                  cueGoTo, cueTarget, cueArm, cueDisarm, cueDevamp, newList, newCart,
        cueMic, cueLight, cueNetwork, cueMidi, cueTimecode, cueScript, cueCamera, cueMidiFile, cueShowScene, cueShowMute,
                  playGo, playPanic, playStopAll, playPauseAll, playResumeAll, playStartSelected, playStopSelected, playAudition,
                  playLoadToTime, playheadUp, playheadDown, playPauseSelected,
                  viewSettings, viewStatus, viewOutputs, viewShowMode, viewFollowPlayhead,
                  qEditNumber, qEditName, qEditNotes, qEditTarget, qEditPreWait, qEditAction, qEditPostWait, qCycleContinue, qFlag,
                  qDeleteNumbers, qMoveUp, qMoveDown, qLoadSelected, qSelectNext, qSelectPrev, qPlayheadNextSeq, qPlayheadPrevSeq,
                  qExpandAll, qCollapseAll, qEditMode, qShowModeOn, qSelectCue, qPlayheadToCue, qAdjustLevels, qLevelsFromTarget, qGeometryFromTarget,
                  qToggleInspector, qToggleSidebar, qPanicSelected, qSliceNext, qSlicePrev, qSimpleMode, qColumns, qPreflight, qShowLogs, qExportSheet, qRehearsalNote, qRehearsalNotes, qLoudness, qRehearseFrom, qVideoPreview, qToggleLoop, qSchedule, qMacros, qCrashReports, qRemote, qHardwareTest });
}

void MainComponent::getCommandInfo (juce::CommandID id, juce::ApplicationCommandInfo& info)
{
    using namespace cmd;
    using KP = juce::KeyPress;
    const auto ctrl = juce::ModifierKeys::commandModifier, shift = juce::ModifierKeys::shiftModifier;
    const bool edit = ! controller.showMode;
    const bool sel = ! selection.empty();
    const auto alt = juce::ModifierKeys::altModifier;
    auto set = [&] (const char* name, const char* cat, bool active = true) { info.setInfo (tr (name), {}, tr (cat), 0); info.setActive (active); };
    // Zeichen-Tasten: auch mit Umschalt bzw. AltGr (deutsche Tastatur: [ ] = AltGr+8/9, > = Umschalt+<, = = Umschalt+0)
    auto symbol = [&] (juce::juce_wchar ch)
    {
        info.addDefaultKeypress (ch, 0);
        info.addDefaultKeypress (ch, shift);
        info.addDefaultKeypress (ch, ctrl | alt);
    };
    switch (id)
    {
        case fileNew: set ("Neuer Workspace", "Datei", edit); info.addDefaultKeypress ('n', ctrl); break;
        case fileOpen: set ("Öffnen …", "Datei", edit); info.addDefaultKeypress ('o', ctrl); break;
        case fileSave: set ("Speichern", "Datei"); info.addDefaultKeypress ('s', ctrl); break;
        case fileSaveAs: set ("Speichern unter …", "Datei"); info.addDefaultKeypress ('s', ctrl | shift); break;
        case fileSaveTemplate: set ("Als Vorlage speichern …", "Datei"); break;
        case editFind: set ("Suchen und Ersetzen …", "Bearbeiten"); info.addDefaultKeypress ('f', ctrl); break;
        case editPasteProps: set ("Cue-Eigenschaften einfügen …", "Bearbeiten", edit && sel); info.addDefaultKeypress ('v', ctrl | shift); break;
        case toolsLauncher: set ("Launcher …", "Werkzeuge"); info.addDefaultKeypress ('k', ctrl); break;
        case toolsRevertFade:
        {
            bool fade = false;
            { app::ShowController::Guard g (controller.modelLock()); if (const Cue* c = controller.workspace().find (selection.primary())) fade = c->type == CueType::Fade; }
            set ("Fade-Aktion zurücknehmen", "Werkzeuge", fade);
            info.addDefaultKeypress ('r', ctrl | shift);
            break;
        }
        case toolsRecord: set (controller.isRecording() ? "Aufnahme der Cue-Folge beenden" : "Cue-Folge aufnehmen", "Werkzeuge", edit); info.setTicked (controller.isRecording()); break;
        case toolsJumpToTarget: set ("Zu den Ziel-Cues springen", "Werkzeuge", sel); info.addDefaultKeypress ('j', ctrl | shift); break;
        case toolsHighlightRelated: set ("Verwandte Cues hervorheben", "Werkzeuge"); info.setTicked (selection.highlightRelated); break;
        case viewOverrides: set ("Übersteuerungen …", "Fenster"); info.setTicked (controller.control().overrides.any()); info.addDefaultKeypress ('o', ctrl | shift); break;
        case viewTimecode: set ("Timecode-Status", "Fenster"); break;
        case toolsStreamDeck: set ("Stream-Deck-Plugin installieren …", "Werkzeuge"); break;
        case toolsMakeTemplate: set ("Auswahl als Vorlage für neue Cues dieses Typs", "Werkzeuge", edit && sel); break;
        case toolsClearTemplate:
        {
            bool has = false;
            { app::ShowController::Guard g (controller.modelLock()); if (const Cue* c = controller.workspace().find (selection.primary())) has = controller.workspace().hasTemplate (c->type); }
            set ("Vorlage dieses Cue-Typs entfernen", "Werkzeuge", edit && has);
            break;
        }

        case editUndo: set ("Rückgängig", "Bearbeiten", edit); info.shortName = tr ("Rückgängig: ") + controller.undoLabel(); info.addDefaultKeypress ('z', ctrl); break;
        case editRedo: set ("Wiederholen", "Bearbeiten", edit); info.addDefaultKeypress ('y', ctrl); info.addDefaultKeypress ('z', ctrl | shift); break;
        case editCut: set ("Ausschneiden", "Bearbeiten", edit && sel); info.addDefaultKeypress ('x', ctrl); break;
        case editCopy: set ("Kopieren", "Bearbeiten", sel); info.addDefaultKeypress ('c', ctrl); break;
        case editPaste: set ("Einfügen", "Bearbeiten", edit); info.addDefaultKeypress ('v', ctrl); break;
        case editDuplicate: set ("Duplizieren", "Bearbeiten", edit && sel); info.addDefaultKeypress ('d', ctrl | alt); break;
        case editDelete: set ("Löschen", "Bearbeiten", edit && sel); info.addDefaultKeypress (KP::deleteKey, 0); info.addDefaultKeypress (KP::backspaceKey, 0); break;
        case editSelectAll: set ("Alles auswählen", "Bearbeiten"); info.addDefaultKeypress ('a', ctrl); break;
        case editRenumber: set ("Neu nummerieren", "Bearbeiten", edit && sel); info.addDefaultKeypress ('r', ctrl); break;
        case editGroup: set ("In Gruppe zusammenfassen", "Bearbeiten", edit && sel); info.addDefaultKeypress ('g', ctrl); break;
        case editRename: set ("Umbenennen", "Bearbeiten", edit && sel); info.addDefaultKeypress (KP::F2Key, 0); break;

        // Strg+0 … 9 wie QLab 5: Gruppe, Audio, Mikrofon, Video, Kamera, Text, Licht, Fade, Netzwerk, MIDI
        case cueAudio: set ("Audio-Cue", "Cue", edit); info.addDefaultKeypress ('1', ctrl); break;
        case cueVideo: set ("Video-Cue", "Cue", edit); info.addDefaultKeypress ('3', ctrl); break;
        case cueText: set ("Text-Cue", "Cue", edit); info.addDefaultKeypress ('5', ctrl); break;
        case cueFade: set ("Fade-Cue", "Cue", edit); info.addDefaultKeypress ('7', ctrl); break;
        case cueGroup: set ("Gruppen-Cue", "Cue", edit); info.addDefaultKeypress ('0', ctrl); break;
        case cueMemo: set ("Memo-Cue", "Cue", edit); break;
        case cueWait: set ("Wait-Cue", "Cue", edit); break;
        case cueShowScene: set ("Pult-Szene (Avantis, dLive, SQ)", "Cue", edit); break;
        case cueShowMute: set ("Pult-Kanal: Mute / Pegel / Send / Pan (A&H, Midas M32, Yamaha)", "Cue", edit); break;
        case cueStart: set ("Start-Cue", "Cue", edit); break;
        case cueStop: set ("Stop-Cue", "Cue", edit); break;
        case cuePause: set ("Pause-Cue", "Cue", edit); break;
        case cueLoad: set ("Load-Cue", "Cue", edit); break;
        case cueReset: set ("Reset-Cue", "Cue", edit); break;
        case cueGoTo: set ("GoTo-Cue", "Cue", edit); break;
        case cueTarget: set ("Target-Cue", "Cue", edit); break;
        case cueArm: set ("Arm-Cue", "Cue", edit); break;
        case cueDisarm: set ("Disarm-Cue", "Cue", edit); break;
        case cueDevamp: set ("Devamp-Cue", "Cue", edit); break;
        case cueMic: set ("Mic-Cue", "Cue", edit); info.addDefaultKeypress ('2', ctrl); break;
        case cueLight: set ("Licht-Cue", "Cue", edit); info.addDefaultKeypress ('6', ctrl); break;
        case cueNetwork: set ("Netzwerk-Cue (OSC)", "Cue", edit); info.addDefaultKeypress ('8', ctrl); break;
        case cueMidi: set ("MIDI-Cue", "Cue", edit); info.addDefaultKeypress ('9', ctrl); break;
        case cueTimecode: set ("Timecode-Cue", "Cue", edit); break;
        case cueScript: set ("Script-Cue", "Cue", edit); break;
        case cueCamera: set ("Kamera-Cue", "Cue", edit); info.addDefaultKeypress ('4', ctrl); break;
        case cueMidiFile: set ("MIDI-Datei-Cue", "Cue", edit); break;
        case viewDashboard: set ("Licht-Dashboard", "Fenster"); info.addDefaultKeypress ('d', ctrl | shift); break;
        case newList: set ("Neue Cue-Liste", "Cue", edit); break;
        case newCart: set ("Neues Cue-Cart", "Cue", edit); break;

        case playGo: set ("GO", "Wiedergabe"); info.addDefaultKeypress (KP::spaceKey, 0); break;
        case playPanic: set ("Stop (alles ausblenden)", "Wiedergabe"); info.addDefaultKeypress (KP::escapeKey, 0); break;
        case playStopAll: set ("Alles sofort stoppen (Esc zweimal)", "Wiedergabe"); info.addDefaultKeypress (KP::escapeKey, shift); break;
        case playPauseAll: set ("Alle pausieren", "Wiedergabe"); symbol ('['); info.addDefaultKeypress ('8', ctrl | alt); break;  // AltGr+8
        case playResumeAll: set ("Alle fortsetzen", "Wiedergabe"); symbol (']'); info.addDefaultKeypress ('9', ctrl | alt); break; // AltGr+9
        case playStartSelected: set ("Ausgewählte Cues starten", "Wiedergabe", sel); info.addDefaultKeypress (KP::returnKey, shift); break;
        case playStopSelected: set ("Ausgewählte Cues sofort stoppen", "Wiedergabe", sel); break;
        case playPauseSelected: set ("Ausgewählte Cues pausieren/fortsetzen", "Wiedergabe", sel); info.addDefaultKeypress ('p', 0); break;
        case playAudition: set ("Vorhören", "Wiedergabe", sel); info.addDefaultKeypress ('v', 0); break;
        case playLoadToTime: set ("Laden bei Zeit …", "Wiedergabe", sel); info.addDefaultKeypress ('t', ctrl); break;
        case playheadUp: set ("Playhead nach oben", "Wiedergabe"); info.addDefaultKeypress (KP::upKey, 0); info.addDefaultKeypress (KP::upKey, ctrl | shift); break;
        case playheadDown: set ("Playhead nach unten", "Wiedergabe"); info.addDefaultKeypress (KP::downKey, 0); info.addDefaultKeypress (KP::downKey, ctrl | shift); break;

        case viewSettings: set ("Einstellungen …", "Fenster"); info.addDefaultKeypress (',', ctrl); break;
        case viewStatus: set ("Status, Warnungen und Protokoll", "Fenster"); info.addDefaultKeypress ('b', ctrl); info.addDefaultKeypress ('w', ctrl | shift); break;
        case viewOutputs: set ("Video-Ausgabe zeigen", "Fenster"); info.setTicked (controller.stages().areOutputsVisible()); info.addDefaultKeypress ('o', ctrl | alt); break;
        case viewShowMode: set ("Show-Modus (Bearbeiten sperren)", "Fenster"); info.setTicked (controller.showMode); info.addDefaultKeypress (KP::F12Key, 0); break;
        case viewFollowPlayhead: set ("Auswahl setzt Playhead", "Fenster"); info.setTicked (selection.followPlayhead); break;

        // ---- Bedienung wie QLab 5
        case qEditNumber: set ("Cue-Nummer bearbeiten", "Bearbeiten", edit && sel); info.addDefaultKeypress ('n', 0); break;
        case qEditName: set ("Cue-Name bearbeiten", "Bearbeiten", edit && sel); info.addDefaultKeypress ('q', 0); break;
        case qEditNotes: set ("Notizen bearbeiten …", "Bearbeiten", edit && sel); info.addDefaultKeypress ('o', 0); break;
        case qEditTarget: set ("Ziel bearbeiten", "Bearbeiten", edit && sel); info.addDefaultKeypress ('t', 0); break;
        case qEditPreWait: set ("Pre-Wait bearbeiten", "Bearbeiten", edit && sel); info.addDefaultKeypress ('e', 0); break;
        case qEditAction: set ("Dauer bearbeiten", "Bearbeiten", edit && sel); info.addDefaultKeypress ('d', 0); break;
        case qEditPostWait: set ("Post-Wait bearbeiten", "Bearbeiten", edit && sel); info.addDefaultKeypress ('w', 0); break;
        case qCycleContinue: set ("Fortsetzung wechseln (keine / Auto-Continue / Auto-Follow)", "Bearbeiten", edit && sel); info.addDefaultKeypress ('c', 0); break;
        case qFlag: set ("Markieren / Markierung entfernen", "Bearbeiten", edit && sel); info.addDefaultKeypress ('f', 0); break;
        case qDeleteNumbers: set ("Nummern der Auswahl löschen", "Werkzeuge", edit && sel); info.addDefaultKeypress ('d', ctrl); break;
        case qMoveUp: set ("Auswahl nach oben verschieben", "Bearbeiten", edit && sel); info.addDefaultKeypress (KP::upKey, ctrl | alt); break;
        case qMoveDown: set ("Auswahl nach unten verschieben", "Bearbeiten", edit && sel); info.addDefaultKeypress (KP::downKey, ctrl | alt); break;
        case qLoadSelected: set ("Ausgewählten Cue laden", "Wiedergabe", sel); info.addDefaultKeypress ('l', 0); break;
        case qPanicSelected: set ("Ausgewählte Cues ausblenden (S zweimal = sofort)", "Wiedergabe", sel); info.addDefaultKeypress ('s', 0); break;
        case qSelectNext: set ("Nächsten Cue auswählen", "Fenster"); info.addDefaultKeypress (KP::downKey, ctrl); break;
        case qSelectPrev: set ("Vorherigen Cue auswählen", "Fenster"); info.addDefaultKeypress (KP::upKey, ctrl); break;
        case qPlayheadNextSeq: set ("Playhead zur nächsten Sequenz", "Wiedergabe"); symbol ('='); break;
        case qPlayheadPrevSeq: set ("Playhead zur vorherigen Sequenz", "Wiedergabe"); symbol ('-'); break;
        case qExpandAll: set ("Alle Gruppen aufklappen", "Fenster"); symbol ('>'); break;
        case qCollapseAll: set ("Alle Gruppen zuklappen", "Fenster"); symbol ('<'); break;
        case qEditMode: set ("Bearbeiten-Modus", "Fenster"); info.setTicked (! controller.showMode); info.addDefaultKeypress ('[', ctrl | shift); break;
        case qShowModeOn: set ("Show-Modus", "Fenster"); info.setTicked (controller.showMode); info.addDefaultKeypress (']', ctrl | shift); break;
        case qSelectCue: set ("Cue auswählen …", "Fenster"); info.addDefaultKeypress ('j', ctrl); break;
        case qPlayheadToCue: set ("Playhead auf Cue …", "Wiedergabe"); info.addDefaultKeypress ('j', ctrl | alt); break;
        case qLevelsFromTarget: set ("Pegel vom Ziel übernehmen (Fade-Cue)", "Werkzeuge", edit && sel); info.addDefaultKeypress ('t', ctrl | shift); break;
        case qGeometryFromTarget: set ("Geometrie vom Ziel übernehmen (Fade-Cue)", "Werkzeuge", edit && sel); info.addDefaultKeypress ('v', ctrl | alt | shift); break;
        case qToggleInspector: set ("Inspector", "Fenster"); info.setTicked (! inspectorHidden); info.addDefaultKeypress ('i', ctrl); break;
        case qToggleSidebar: set ("Listen und laufende Cues", "Fenster"); info.setTicked (! sidebarHidden); info.addDefaultKeypress ('l', ctrl); break;
        case qColumns: set ("Spalten…", "Fenster"); break;
        case qShowLogs: set ("Show-Protokolle öffnen", "Datei"); break;
        case qAdjustLevels: set ("Pegel der markierten Cues ändern …", "Werkzeuge", edit && sel); break;
        case qLoudness: set ("Lautheit angleichen (LUFS) …", "Werkzeuge", edit); break;
        case qRehearseFrom: set ("Ab hier proben (Zustand herstellen)", "Wiedergabe", sel); info.addDefaultKeypress ('g', ctrl | shift); break;
        case qVideoPreview: set ("Video-Vorschau", "Fenster"); info.setTicked (! previewHidden); info.addDefaultKeypress ('p', ctrl | alt); break;
        case qSchedule: set ("Spielplan …", "Werkzeuge"); info.addDefaultKeypress ('k', ctrl | shift); break;
        case qCrashReports: set ("Absturzberichte anzeigen", "Werkzeuge"); break;
        case qRemote: set ("Fernbedienung …", "Werkzeuge"); break;
        case qHardwareTest: set ("Hardware-Test …", "Werkzeuge"); break;
        case qMacros: set ("Macros …", "Werkzeuge"); info.addDefaultKeypress ('m', ctrl | alt); break;
        case qToggleLoop:
        {
            const int loopState = selectionLoopState();
            set ("Loop ein/aus", "Cue", edit && loopState >= 0);
            info.setTicked (loopState == 1);
            info.addDefaultKeypress ('l', ctrl | shift);
            break;
        }
        case qRehearsalNote: set ("Probennotiz zum laufenden Cue …", "Werkzeuge"); info.addDefaultKeypress ('n', ctrl | shift); break;
        case qRehearsalNotes: set ("Probennotizen", "Fenster"); info.addDefaultKeypress ('m', ctrl | shift); break;
        case qExportSheet: set ("Cue-Liste exportieren (PDF/CSV) …", "Datei"); info.addDefaultKeypress ('p', ctrl); break;
        case qPreflight: set ("Vorab-Prüfung …", "Werkzeuge"); info.addDefaultKeypress ('p', ctrl | shift); break;
        case qSimpleMode: set ("Einfache Bedienung (Play/Pause/Stop)", "Fenster"); info.setTicked (simpleView != nullptr); info.addDefaultKeypress ('e', ctrl | shift); break;
        case qSliceNext: set ("Laufende Auswahl: zum nächsten Slice springen", "Wiedergabe", sel); info.addDefaultKeypress (KP::rightKey, alt); break;
        case qSlicePrev: set ("Laufende Auswahl: zum vorherigen Slice springen", "Wiedergabe", sel); info.addDefaultKeypress (KP::leftKey, alt); break;
        default: break;
    }
}

bool MainComponent::perform (const InvocationInfo& info)
{
    using namespace cmd;
    switch (info.commandID)
    {
        case fileNew: askToSaveThen ([this] { controller.newWorkspace(); selection.list = controller.workspace().lists.front()->id; rebuildListTabs(); showList (selection.list); }); break;
        case fileOpen:
            askToSaveThen ([this]
            {
                chooser = std::make_unique<juce::FileChooser> (tr ("Workspace öffnen"),
                    juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("AVC Studio"), "*.avcs");
                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                      [this] (const juce::FileChooser& fc) { if (fc.getResult() != juce::File()) openFile (fc.getResult()); });
            });
            break;
        case fileSave: save(); break;
        case fileSaveAs: saveAs(); break;
        case fileSaveTemplate: saveAsTemplate(); break;
        case editFind:
            if (findWindow == nullptr) findWindow = std::make_unique<FindWindow> (controller, [this] (const CueId& l, const CueId& c) { revealCue (l, c); });
            findWindow->setVisible (true);
            findWindow->toFront (true);
            findWindow->focusSearch();
            break;
        case editPasteProps: pasteProperties(); break;
        case toolsLauncher:
            if (launcherWindow == nullptr)
                launcherWindow = std::make_unique<LauncherWindow> (controller, [this] (const CueId& l, const CueId& c, bool start)
                {
                    revealCue (l, c);
                    if (start) controller.startCue (c);
                    else { app::ShowController::Guard g (controller.modelLock()); controller.engine().setPlayhead (l, c); }
                });
            launcherWindow->setVisible (true);
            launcherWindow->toFront (true);
            launcherWindow->focusInput();
            break;
        case toolsRevertFade: for (auto& id : selection.cues()) controller.revertFade (id); break;
        case toolsRecord: toggleRecording(); break;
        case toolsJumpToTarget: jumpToTargets(); break;
        case toolsHighlightRelated: selection.highlightRelated = ! selection.highlightRelated; cueList.repaint(); break;
        case toolsStreamDeck:
        {
            // Plugin-Datei liegt neben dem Programm (Installer bzw. portable Version) und wird direkt in die Stream-Deck-Software kopiert
            const auto err = streamdeck::install (juce::File::getSpecialLocation (juce::File::currentExecutableFile).getSiblingFile ("AVC-Studio.streamDeckPlugin"));
            juce::AlertWindow::showMessageBoxAsync (err.isEmpty() ? juce::MessageBoxIconType::InfoIcon : juce::MessageBoxIconType::WarningIcon, tr ("Stream Deck"),
                err.isEmpty() ? tr ("Das Stream-Deck-Plugin „AVC Studio“ ist installiert. Die Aktionen findest du in der Stream-Deck-Software in der Kategorie „AVC Studio“.")
                              : err);
            break;
        }
        case toolsMakeTemplate:
        case toolsClearTemplate:
        {
            const CueId id = selection.primary();
            const bool make = info.commandID == toolsMakeTemplate;
            controller.edit (make ? tr ("Cue-Vorlage festlegen") : tr ("Cue-Vorlage entfernen"), [id, make] (Workspace& w)
            {
                const Cue* c = w.find (id);
                if (c == nullptr || c->type == CueType::CueList || c->type == CueType::CueCart) return;
                if (make) w.setTemplate (*c);
                else w.settings.cueTemplates.erase (c->type);
            });
            break;
        }
        case viewOverrides:
            if (overridesWindow == nullptr) overridesWindow = std::make_unique<OverridesWindow> (controller);
            overridesWindow->setVisible (true);
            overridesWindow->toFront (true);
            break;
        case viewTimecode:
            if (timecodeWindow == nullptr) timecodeWindow = std::make_unique<TimecodeWindow> (controller);
            timecodeWindow->setVisible (true);
            timecodeWindow->toFront (true);
            break;

        case editUndo: controller.undo(); break;
        case editRedo: controller.redo(); break;
        case editCut: copySelected (true); break;
        case editCopy: copySelected (false); break;
        case editPaste: paste(); break;
        case editDuplicate: duplicateSelected(); break;
        case editDelete: deleteSelected(); break;
        case editSelectAll: cueList.selectAll(); break;
        case editRenumber: renumberSelected(); break;
        case editGroup: groupSelected(); break;
        case editRename: cueList.startRename (selection.primary(), false); break;

        case cueAudio: case cueVideo: case cueText: case cueFade: case cueGroup: case cueMemo: case cueWait: case cueStart:
        case cueStop: case cuePause: case cueLoad: case cueReset: case cueGoTo: case cueTarget: case cueArm: case cueDisarm: case cueDevamp:
        case cueMic: case cueLight: case cueNetwork: case cueMidi: case cueTimecode: case cueScript: case cueCamera: case cueMidiFile:
            newCue (typeFor (info.commandID));
            break;
        case cueShowScene: newShowScene(); break;
        case cueShowMute: newShowScene (true); break;
        case newList:
        case newCart:
        {
            CueId created;
            controller.edit (info.commandID == newList ? tr ("Neue Cue-Liste") : tr ("Neues Cart"), [&] (Workspace& w)
            {
                created = w.addList (info.commandID == newList ? CueType::CueList : CueType::CueCart)->id;
            });
            rebuildListTabs();
            showList (created);
            break;
        }

        case playGo:
        {
            // Im Cart gilt GO der ersten Cue-Liste
            {
                app::ShowController::Guard g (controller.modelLock());
                auto& w = controller.workspace();
                if (const Cue* l = w.find (selection.list); l != nullptr && l->type == CueType::CueCart)
                {
                    for (auto& other : w.lists)
                        if (other->type == CueType::CueList) { controller.go (other->id); break; }
                    break;
                }
            }
            controller.go (selection.list);
            app::ShowController::Guard g (controller.modelLock());
            const CueId ph = controller.engine().playhead (selection.list);
            if (selection.followPlayhead)
            {
                const bool keep = selection.followPlayhead;
                selection.followPlayhead = false; // Auswahl folgt dem Playhead, nicht umgekehrt
                selection.setSingle (ph);
                selection.followPlayhead = keep;
            }
            break;
        }
        case playPanic:
            if (doubleTap (lastPanicTap)) controller.stopAll(); // Esc zweimal = sofort stoppen
            else controller.panic();
            break;
        case playStopAll: controller.stopAll(); break;
        case playPauseAll: controller.pauseAll(); break;
        case playResumeAll: controller.resumeAll(); break;
        case playStartSelected: for (auto& id : topLevelSelection()) controller.startCue (id); break;
        case playStopSelected: for (auto& id : topLevelSelection()) controller.stopCue (id); break;
        case playPauseSelected: for (auto& id : topLevelSelection()) controller.pauseOrResumeCue (id); break;
        case playAudition: controller.audition (selection.primary()); break;
        case playLoadToTime: loadSelectedToTime(); break;
        case playheadUp: movePlayhead (-1); break;
        case playheadDown: movePlayhead (1); break;

        // ---- Bedienung wie QLab 5
        case qEditNumber: cueList.startEdit (selection.primary(), CueListView::EditField::Number); break;
        case qEditName: cueList.startEdit (selection.primary(), CueListView::EditField::Name); break;
        case qEditTarget: cueList.startEdit (selection.primary(), CueListView::EditField::Target); break;
        case qEditPreWait: cueList.startEdit (selection.primary(), CueListView::EditField::PreWait); break;
        case qEditAction: cueList.startEdit (selection.primary(), CueListView::EditField::Action); break;
        case qEditPostWait: cueList.startEdit (selection.primary(), CueListView::EditField::PostWait); break;
        case qEditNotes: editNotes(); break;
        case qCycleContinue:
            editSelectedCues (tr ("Fortsetzung wechseln"), [] (Cue& c)
            {
                c.continueMode = c.continueMode == ContinueMode::None ? ContinueMode::AutoContinue
                               : c.continueMode == ContinueMode::AutoContinue ? ContinueMode::AutoFollow : ContinueMode::None;
            });
            break;
        case qFlag: editSelectedCues (tr ("Markierung"), [] (Cue& c) { c.flagged = ! c.flagged; }); break;
        case qDeleteNumbers: editSelectedCues (tr ("Nummern löschen"), [] (Cue& c) { c.number.clear(); }); break;
        case qMoveUp: cueList.moveSelection (-1); break;
        case qMoveDown: cueList.moveSelection (1); break;
        case qLoadSelected: for (auto& id : topLevelSelection()) controller.loadCue (id, 0.0); break;
        case qPanicSelected:
            if (doubleTap (lastPanicSelTap)) for (auto& id : topLevelSelection()) controller.stopCue (id);
            else for (auto& id : topLevelSelection()) controller.panicCue (id);
            break;
        case qSelectNext: case qSelectPrev:
        {
            // Auswahl in Anzeigereihenfolge verschieben; der Playhead folgt nur, wenn „Auswahl setzt Playhead“ an ist
            const CueId next = cueList.neighbour (selection.primary(), info.commandID == qSelectNext ? 1 : -1);
            if (! next.empty()) { selection.setSingle (next); cueList.scrollToCue (next); }
            break;
        }
        case qPlayheadNextSeq: movePlayheadToSequence (1); break;
        case qPlayheadPrevSeq: movePlayheadToSequence (-1); break;
        case qExpandAll: cueList.setAllCollapsed (false); break;
        case qCollapseAll: cueList.setAllCollapsed (true); break;
        case qEditMode: if (controller.showMode) commands.invokeDirectly (viewShowMode, false); break;
        case qShowModeOn: if (! controller.showMode) commands.invokeDirectly (viewShowMode, false); break;
        case qSelectCue: selectCueByNumber (false); break;
        case qPlayheadToCue: selectCueByNumber (true); break;
        case qLevelsFromTarget: inspector.fadeFromTarget (true); break;
        case qGeometryFromTarget: inspector.fadeFromTarget (false); break;
        case qToggleInspector: inspectorHidden = ! inspectorHidden; inspector.setVisible (! inspectorHidden); resized(); repaint(); break;
        case qColumns: cueList.showColumnMenu(); break;
        case qExportSheet:
        {
            const auto base = controller.currentFile() == juce::File()
                                  ? juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("Cue-Liste.pdf")
                                  : controller.currentFile().withFileExtension ("pdf");
            chooser = std::make_unique<juce::FileChooser> (tr ("Cue-Liste exportieren (PDF zum Drucken, CSV für Excel)"), base, "*.pdf;*.csv");
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                      | juce::FileBrowserComponent::warnAboutOverwriting,
                [this] (const juce::FileChooser& fc)
                {
                    auto file = fc.getResult();
                    if (file == juce::File()) return;
                    if (! file.hasFileExtension ("pdf") && ! file.hasFileExtension ("csv")) file = file.withFileExtension ("pdf");
                    std::string data;
                    {
                        app::ShowController::Guard g (controller.modelLock());
                        auto& w = controller.workspace();
                        int count = 0;
                        w.forEach ([&] (Cue& c) { if (! isContainer (c.type) || c.type == CueType::Group) ++count; });
                        const auto title = controller.currentFile() == juce::File() ? tr ("Cue-Liste") : controller.currentFile().getFileNameWithoutExtension();
                        const auto subtitle = tr ("Stand ") + juce::Time::getCurrentTime().formatted ("%d.%m.%Y, %H:%M") + "  ·  " + juce::String (count) + tr (" Cues");
                        data = file.hasFileExtension ("csv") ? cueSheetCsv (w) : cueSheetPdf (w, title.toStdString(), subtitle.toStdString());
                    }
                    if (file.replaceWithData (data.data(), data.size()))
                    {
                        controller.log (tr ("Cue-Liste exportiert: ") + file.getFullPathName());
                        file.startAsProcess(); // gleich öffnen (PDF-Anzeige bzw. Excel)
                    }
                    else
                        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("Export fehlgeschlagen"), file.getFullPathName());
                });
            break;
        }
        case qRehearsalNote: askRehearsalNote (controller, selection.list); break;
        case qAdjustLevels: adjustSelectedLevels(); break;
        case qLoudness: runLoudnessMatch (controller, topLevelSelection()); break;
        case qRehearseFrom:
            if (! selection.primary().empty()) controller.rehearseFrom (selection.primary());
            break;
        case qRehearsalNotes:
            if (notesWindow == nullptr)
                notesWindow = std::make_unique<RehearsalNotesWindow> (controller, [this] (const CueId& id)
                {
                    CueId list;
                    {
                        app::ShowController::Guard g (controller.modelLock());
                        const Cue* c = controller.workspace().find (id);
                        while (c != nullptr && c->parent != nullptr) c = c->parent;
                        if (c != nullptr) list = c->id;
                    }
                    if (! list.empty()) revealCue (list, id);
                });
            notesWindow->setVisible (true);
            notesWindow->toFront (true);
            break;
        case qShowLogs:
        {
            const auto folder = controller.showLogFolder();
            folder.createDirectory();
            const auto today = controller.showLogFile();
            (today.existsAsFile() ? today : folder).revealToUser();
            break;
        }
        case qPreflight:
            if (preflightWindow == nullptr) preflightWindow = std::make_unique<PreflightWindow> (controller);
            else preflightWindow->recheck();
            preflightWindow->setVisible (true);
            preflightWindow->toFront (true);
            break;
        case qSimpleMode:
            if (simpleView == nullptr) setSimpleMode (true);
            else simpleView->onLeave();
            break;
        case qSliceNext: for (auto& id : topLevelSelection()) controller.jumpToSlice (id, 1, true); break;
        case qSlicePrev: for (auto& id : topLevelSelection()) controller.jumpToSlice (id, -1, true); break;
        case qToggleSidebar: sidebarHidden = ! sidebarHidden; activePanel.setVisible (! sidebarHidden); videoPreview.setVisible (! sidebarHidden && ! previewHidden); resized(); repaint(); break;
        case qToggleLoop: toggleSelectionLoop(); break;
        case qMacros:
            if (macroWindow == nullptr) macroWindow = std::make_unique<MacroWindow> (controller, selection);
            macroWindow->setVisible (true);
            macroWindow->toFront (true);
            break;
        case qHardwareTest:
            if (hardwareTestWindow == nullptr) hardwareTestWindow = std::make_unique<HardwareTestWindow> (controller);
            hardwareTestWindow->setVisible (true);
            hardwareTestWindow->toFront (true);
            break;
        case qRemote:
            if (remoteWindow == nullptr) remoteWindow = std::make_unique<RemoteWindow> (controller);
            remoteWindow->setVisible (true);
            remoteWindow->toFront (true);
            break;
        case qCrashReports:
            app::crash::reportFolder().createDirectory();
            app::crash::reportFolder().startAsProcess();
            break;
        case qSchedule:
            if (scheduleWindow == nullptr) scheduleWindow = std::make_unique<ScheduleWindow> (controller);
            scheduleWindow->setVisible (true);
            scheduleWindow->toFront (true);
            break;
        case qVideoPreview: previewHidden = ! previewHidden; videoPreview.setVisible (! sidebarHidden && ! previewHidden); resized(); repaint(); break;

        case viewSettings:
        {
            bool ask;
            {
                app::ShowController::Guard g (controller.modelLock());
                ask = controller.workspace().settings.lock.protectSettings;
            }
            auto open = [this]
            {
                if (settingsWindow == nullptr) settingsWindow = std::make_unique<SettingsWindow> (controller, &commands);
                settingsWindow->setVisible (true);
                settingsWindow->toFront (true);
                if (pendingSettingsTab >= 0) settingsWindow->content().showTab (pendingSettingsTab);
                pendingSettingsTab = -1;
            };
            if (ask) askPasscode (controller, tr ("Die Einstellungen sind geschützt."), open);
            else open();
            break;
        }
        case viewStatus:
            if (statusWindow == nullptr) statusWindow = std::make_unique<StatusWindow> (controller);
            statusWindow->setVisible (true);
            statusWindow->toFront (true);
            break;
        case viewOutputs: controller.stages().setOutputsVisible (! controller.stages().areOutputsVisible()); break;
        case viewShowMode:
            if (! controller.showMode) controller.showMode = true;
            else
                askPasscode (controller, tr ("Show-Modus verlassen"), [this]
                {
                    controller.showMode = false;
                    commands.commandStatusChanged();
                    controller.sendChangeMessage();
                });
            break;
        case viewFollowPlayhead: selection.followPlayhead = ! selection.followPlayhead; break;
        case viewDashboard:
            if (dashboardWindow == nullptr) dashboardWindow = std::make_unique<LightDashboardWindow> (controller);
            dashboardWindow->setVisible (true);
            dashboardWindow->toFront (true);
            break;
        default: return false;
    }
    commands.commandStatusChanged();
    return true;
}

void MainComponent::dropFilesForTest (const juce::StringArray& files, int round)
{
    // abwechselnd: oben, Mitte, unterhalb der letzten Zeile; dazwischen GO, Rückgängig, Löschen
    const int ys[] = { 40, cueList.getHeight() / 2, cueList.getHeight() - 5, 70 };
    cueList.fileDragMove (files, 200, ys[round % 4]);
    cueList.filesDropped (files, 200, ys[round % 4]);
    switch (round % 5)
    {
        case 1: commands.invokeDirectly (cmd::playGo, false); break;
        case 2: commands.invokeDirectly (cmd::editUndo, false); break;
        case 3: commands.invokeDirectly (cmd::editSelectAll, false); commands.invokeDirectly (cmd::editDelete, false); break;
        default: break;
    }
}

void MainComponent::FocusKeeper::mouseDown (const juce::MouseEvent& e)
{
    auto* c = e.eventComponent;
    if (c == nullptr || ! owner.isParentOf (c) || ! owner.isShowing()) return;
    for (auto* p = c; p != nullptr && p != &owner; p = p->getParentComponent())
        if (dynamic_cast<juce::TextEditor*> (p) != nullptr) return; // Textfeld behält den Fokus
    if (! owner.hasKeyboardFocus (false))
        owner.grabKeyboardFocus();
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    // Tastenkürzel einzelner Cues (z. B. im Cart)
    CueId hit;
    {
        app::ShowController::Guard g (controller.modelLock());
        const auto desc = key.getTextDescription().toStdString();
        controller.workspace().forEach ([&] (Cue& c) { if (hit.empty() && ! c.hotkey.empty() && c.hotkey == desc) hit = c.id; });
    }
    if (! hit.empty())
    {
        controller.startCue (hit);
        return true;
    }
    return false;
}

// ===================================================================== Menüs

juce::StringArray MainComponent::getMenuBarNames ()
{
    return { tr ("Datei"), tr ("Einstellungen"), tr ("Bearbeiten"), tr ("Cue"), tr ("Wiedergabe"), tr ("Werkzeuge"), tr ("Fenster") };
}

juce::PopupMenu MainComponent::getMenuForIndex (int index, const juce::String&)
{
    using namespace cmd;
    juce::PopupMenu m;
    auto add = [&] (juce::CommandID id) { m.addCommandItem (&commands, id); };
    switch (index)
    {
        case 0:
        {
            add (fileNew);
            juce::PopupMenu templates;
            for (auto& f : app::ShowController::templateFolder().findChildFiles (juce::File::findFiles, false, "*.avcs"))
                templates.addItem (f.getFileNameWithoutExtension(), ! controller.showMode, false, [this, f] { newFromTemplate (f); });
            if (templates.getNumItems() == 0) templates.addItem (tr ("Keine Vorlagen – „Als Vorlage speichern …“"), false, false, [] {});
            m.addSubMenu (tr ("Neu aus Vorlage"), templates);
            add (fileOpen); m.addSeparator(); add (fileSave); add (fileSaveAs); add (fileSaveTemplate); m.addSeparator(); add (qExportSheet); add (qShowLogs);
            break;
        }
        case 1:
        {
            // Einstellungen direkt in der Menüleiste: „Einstellungen …“ öffnet das Fenster, die übrigen Einträge springen gleich zum Reiter
            add (viewSettings);
            m.addSeparator();
            const char* tabs[] = { "Audiogerät", "Audio-Patches", "Video-Stages", "Show Control", "Netzwerk (Pulte, OSC)", "Licht", "Plugins", "Workspace", "Tastenbelegung" };
            for (int i = 0; i < 9; ++i)
                m.addItem (juce::String::fromUTF8 (tabs[i]), [this, i]
                {
                    pendingSettingsTab = i;
                    commands.invokeDirectly (cmd::viewSettings, true);
                });
            // Darstellung: dunkel, hell oder wie Windows (wirkt sofort, wird gemerkt)
            m.addSeparator();
            {
                juce::PopupMenu look;
                const auto saved = loadThemeMode();
                look.addItem (tr ("Dunkel"), true, saved == ThemeMode::Dark, [] { switchTheme (ThemeMode::Dark); });
                look.addItem (tr ("Hell"), true, saved == ThemeMode::Light, [] { switchTheme (ThemeMode::Light); });
                look.addItem (tr ("Wie Windows"), true, saved == ThemeMode::System, [] { switchTheme (ThemeMode::System); });
                m.addSubMenu (tr ("Darstellung"), look);
            }
            m.addItem (tr ("Über AVC Studio und Lizenzen …"), [this] { showAbout(); });
            break;
        }
        case 2:
            add (editUndo); add (editRedo); m.addSeparator(); add (editCut); add (editCopy); add (editPaste); add (editDuplicate);
            add (editDelete); add (editPasteProps); m.addSeparator(); add (editSelectAll); add (editRename); add (editRenumber); add (editGroup);
            m.addSeparator(); add (editFind);
            {
                // Zellen bearbeiten wie in QLab (N, Q, O, T, E, D, W, C, F)
                juce::PopupMenu cell;
                for (auto id : { qEditNumber, qEditName, qEditNotes, qEditTarget, qEditPreWait, qEditAction, qEditPostWait, qCycleContinue, qFlag,
                                 qDeleteNumbers, qMoveUp, qMoveDown })
                    cell.addCommandItem (&commands, id);
                m.addSubMenu (tr ("Cue bearbeiten"), cell);
            }
            break;
        case 3:
            add (cueAudio); add (cueVideo); add (cueText); m.addSeparator(); add (cueFade); add (cueGroup); add (cueMemo); add (cueWait);
            m.addSeparator(); add (cueStart); add (cueStop); add (cuePause); add (cueLoad); add (cueReset); add (cueGoTo); add (cueTarget);
            add (cueArm); add (cueDisarm); add (cueDevamp); m.addSeparator();
            add (cueCamera); add (cueMic); add (cueLight); add (cueNetwork); add (cueMidi); add (cueMidiFile); add (cueTimecode); add (cueScript);
            m.addSeparator(); add (cueShowScene); add (cueShowMute);
            m.addSeparator(); add (qToggleLoop);
            m.addSeparator(); add (newList); add (newCart);
            break;
        case 4:
            add (playGo); add (playPanic); add (playStopAll); m.addSeparator(); add (playPauseAll); add (playResumeAll);
            m.addSeparator(); add (playStartSelected); add (qPanicSelected); add (playStopSelected); add (playPauseSelected); add (qLoadSelected); add (qRehearseFrom);
            add (playAudition); add (playLoadToTime); m.addSeparator(); add (qSliceNext); add (qSlicePrev);
            m.addSeparator(); add (playheadUp); add (playheadDown); add (qPlayheadNextSeq); add (qPlayheadPrevSeq); add (qPlayheadToCue);
            break;
        case 5:
            add (qPreflight); add (qRehearsalNote); add (qAdjustLevels); add (qLoudness); add (toolsLauncher); m.addSeparator(); add (qSchedule); add (qMacros); m.addSeparator(); add (toolsRecord); add (toolsRevertFade); m.addSeparator(); add (toolsJumpToTarget); add (toolsHighlightRelated); add (qLevelsFromTarget); add (qGeometryFromTarget); m.addSeparator(); add (toolsMakeTemplate); add (toolsClearTemplate); m.addSeparator(); add (toolsStreamDeck); add (qRemote); add (qHardwareTest); add (qCrashReports);
            break;
        case 6:
            add (viewSettings); add (viewStatus); add (viewDashboard); add (viewOverrides); add (viewTimecode); m.addSeparator();
            add (qSimpleMode); add (qRehearsalNotes); add (qColumns); add (qToggleInspector); add (qToggleSidebar); add (qVideoPreview); add (qSelectCue); add (qExpandAll); add (qCollapseAll); m.addSeparator();
            add (viewOutputs); add (qEditMode); add (qShowModeOn); add (viewShowMode); add (viewFollowPlayhead);
            break;
        default: break;
    }
    return m;
}

void MainComponent::showAbout ()
{
    const auto version = juce::JUCEApplication::getInstance() != nullptr ? juce::JUCEApplication::getInstance()->getApplicationVersion() : juce::String();
    const auto text = juce::String ("AVC Studio ") + version + "\n\n"
        + tr ("Lizenz: GNU Affero General Public License, Version 3 (Datei LICENSE.md im Programmordner).\n\n"
              "Enthaltene Fremdsoftware: JUCE, FFmpeg (LGPL, als austauschbare DLLs), Spout, nlohmann/json, Signalsmith Stretch, "
              "QR Code generator library, Fira Sans und JetBrains Mono. Alle Lizenztexte liegen im Ordner „Lizenzen“.\n\n"
              "NDI® is a registered trademark of Vizrt NDI AB. ASIO ist eine Marke der Steinberg Media Technologies GmbH. "
              "QLab ist eine Marke von Figure 53, LLC; AVC Studio steht in keiner Verbindung dazu.");
    auto options = juce::MessageBoxOptions().withIconType (juce::MessageBoxIconType::InfoIcon).withTitle (tr ("Über AVC Studio"))
                       .withMessage (text).withButton (tr ("Schließen"), 0).withButton (tr ("Lizenzordner öffnen"), 1);
    juce::AlertWindow::showAsync (options, [] (int result)
    {
        if (result == 1) // Lizenzordner öffnen
        {
            auto dir = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory().getChildFile ("Lizenzen");
            if (dir.isDirectory()) dir.startAsProcess();
        }
    });
}

void MainComponent::showContextMenu (const CueId& clicked, juce::Point<int>)
{
    using namespace cmd;
    if (! clicked.empty() && ! selection.contains (clicked))
        selection.setSingle (clicked);
    juce::PopupMenu m, newMenu;
    for (auto id : { cueAudio, cueVideo, cueText, cueFade, cueGroup, cueMemo, cueWait, cueStart, cueStop, cuePause, cueLoad, cueReset, cueGoTo, cueTarget, cueArm, cueDisarm, cueDevamp,
                     cueCamera, cueMic, cueLight, cueNetwork, cueMidi, cueMidiFile, cueTimecode, cueScript, cueShowScene, cueShowMute })
        newMenu.addCommandItem (&commands, id);
    m.addSubMenu (tr ("Neuer Cue"), newMenu, ! controller.showMode);
    m.addSeparator();
    for (auto id : { playStartSelected, playStopSelected, playPauseSelected, playAudition, playLoadToTime })
        m.addCommandItem (&commands, id);
    m.addSeparator();
    for (auto id : { editCut, editCopy, editPaste, editDuplicate, editDelete, editGroup, editRenumber })
        m.addCommandItem (&commands, id);
    m.showMenuAsync (juce::PopupMenu::Options());
}

// ===================================================================== Bearbeiten

std::vector<CueId> MainComponent::topLevelSelection () const
{
    std::vector<CueId> out;
    app::ShowController::Guard g (controller.modelLock());
    auto& w = controller.workspace();
    for (auto& id : selection.cues())
    {
        const Cue* c = w.find (id);
        if (c == nullptr) continue;
        bool nested = false;
        for (auto& other : selection.cues())
            if (const Cue* o = w.find (other))
                if (o != c && o->isAncestorOf (c)) nested = true;
        if (! nested) out.push_back (id);
    }
    return out;
}

namespace
{
    // Patch-Feld eines neuen Cues füllen, wenn es leer ist oder auf nichts Gültiges zeigt
    void fill (std::string& field, const std::string& id, bool valid)
    {
        if (field.empty() || ! valid) field = id;
    }
}

void MainComponent::newCue (CueType type)
{
    const CueId after = selection.primary();
    const CueId listId = selection.list;
    CueId created;
    controller.edit (tr ("Neuer ") + juce::String::fromUTF8 (displayName (type)) + "-Cue", [&] (Workspace& w)
    {
        Cue* sel = w.find (after);
        Cue* list = w.find (listId);
        if (list == nullptr) return;
        const bool fromTemplate = w.hasTemplate (type);
        auto c = w.makeFromTemplate (type);
        c->number = list->type == CueType::CueCart ? std::string() : w.nextNumber (sel);
        if (c->number.empty() && list->type == CueType::CueCart) c->number = w.nextNumber (nullptr);
        // Standard-Patches nur, wo die Vorlage nichts (Gültiges) vorgibt
        if (! w.settings.patches.empty())
        {
            const auto& p = w.settings.patches.front().id;
            fill (c->audio.patch, p, w.findPatch (c->audio.patch) != nullptr);
            fill (c->mic.patch, p, w.findPatch (c->mic.patch) != nullptr);
            fill (c->timecode.patch, p, w.findPatch (c->timecode.patch) != nullptr);
            if (! fromTemplate || ! c->video.patch.empty()) fill (c->video.patch, p, w.findPatch (c->video.patch) != nullptr);
        }
        if (! w.settings.stages.empty())
        {
            const auto& st = w.settings.stages.front().id;
            fill (c->video.stage, st, w.findStage (c->video.stage) != nullptr);
            fill (c->text.stage, st, w.findStage (c->text.stage) != nullptr);
        }
        if (type == CueType::Camera && ! fromTemplate) c->video.patch.clear(); // Kamera ohne Ton
        if (! w.settings.networkPatches.empty())
            fill (c->network.patch, w.settings.networkPatches.front().id, w.findNetworkPatch (c->network.patch) != nullptr);
        if (! fromTemplate && type == CueType::Light && ! w.settings.light.fixtures.empty())
        {
            c->light.command = w.settings.light.fixtures.front().name + " @ 100";
            c->light.levels = parseLightCommand (c->light.command, w.settings.light.fixtures, w.settings.light.groups).levels;
        }
        if (needsCueTarget (type) && sel != nullptr)
            c->target = sel->id;
        if (type == CueType::Fade && ! fromTemplate)
        {
            c->fade.duration = w.settings.defaultFadeDuration;
            c->fade.targets.push_back ({ { ParamId::Kind::MainLevel }, kSilentDb });
            c->fade.targets.push_back ({ { ParamId::Kind::Opacity }, 0.0 });
            c->fade.stopTargetWhenDone = true;
        }
        if (type == CueType::Memo && ! fromTemplate) c->name = "Memo";
        if (list->type == CueType::CueCart)
        {
            // erster freier Platz im Cart
            bool found = false;
            for (int r = 0; r < list->cart.rows && ! found; ++r)
                for (int col = 0; col < list->cart.columns && ! found; ++col)
                {
                    bool used = false;
                    for (auto& ch : list->children) if (ch->cartRow == r && ch->cartColumn == col) used = true;
                    if (! used) { c->cartRow = r; c->cartColumn = col; found = true; }
                }
            if (! found) { c->cartRow = -1; c->cartColumn = -1; }
            created = list->addChild (std::move (c))->id;
            return;
        }
        Cue* parent = sel != nullptr && sel->parent != nullptr ? sel->parent : list;
        const int index = sel != nullptr && sel->parent == parent ? sel->indexInParent() + 1 : -1;
        created = parent->addChild (std::move (c), index)->id;
    });
    if (! created.empty())
    {
        selection.setSingle (created);
        cueList.scrollToCue (created);
        if (type == CueType::Audio || type == CueType::Video)
            juce::MessageManager::callAsync ([this, type, created]
            {
                // gleich eine Datei wählen lassen
                chooser = std::make_unique<juce::FileChooser> (tr ("Datei wählen"), juce::File(),
                    type == CueType::Audio ? "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a;*.aac" : "*.mov;*.mp4;*.m4v;*.avi;*.mkv;*.png;*.jpg;*.jpeg");
                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this, type, created] (const juce::FileChooser& fc)
                {
                    const auto f = fc.getResult();
                    if (f == juce::File()) return;
                    const std::string p = f.getFullPathName().toStdString();
                    auto& host = controller.host();
                    controller.edit (tr ("Datei wählen"), [created, type, p, &host] (Workspace& w)
                    {
                        if (Cue* c = w.find (created))
                        {
                            (type == CueType::Audio ? c->audio.file : c->video.file) = p;
                            host.refreshMediaInfo (*c);
                        }
                    });
                });
            });
    }
}

void MainComponent::deleteSelected ()
{
    const auto ids = topLevelSelection();
    if (ids.empty()) return;
    controller.edit (tr ("Löschen"), [&] (Workspace& w)
    {
        for (auto& id : ids)
            if (Cue* c = w.find (id))
                if (c->parent != nullptr)
                    c->parent->removeChild (c);
    });
    selection.set ({});
}

void MainComponent::copySelected (bool cut)
{
    const auto ids = topLevelSelection();
    if (ids.empty()) return;
    std::string json;
    {
        app::ShowController::Guard g (controller.modelLock());
        std::vector<const Cue*> cues;
        for (auto& id : ids)
            if (const Cue* c = controller.workspace().find (id)) cues.push_back (c);
        json = controller.workspace().cuesToJson (cues);
    }
    juce::SystemClipboard::copyTextToClipboard (juce::String::fromUTF8 (json.c_str()));
    if (cut) deleteSelected();
}

void MainComponent::paste ()
{
    const auto text = juce::SystemClipboard::getTextFromClipboard().toStdString();
    const CueId after = selection.primary();
    const CueId listId = selection.list;
    std::vector<CueId> created;
    controller.edit (tr ("Einfügen"), [&] (Workspace& w)
    {
        auto cues = w.cuesFromJson (text, true);
        if (cues.empty()) return;
        Cue* sel = w.find (after);
        Cue* list = w.find (listId);
        Cue* parent = sel != nullptr && sel->parent != nullptr ? sel->parent : list;
        if (parent == nullptr) return;
        int index = sel != nullptr && sel->parent == parent ? sel->indexInParent() + 1 : -1;
        Cue* prev = sel;
        for (auto& c : cues)
        {
            // doppelte Nummern vermeiden
            std::function<void (Cue&)> renumber = [&] (Cue& x)
            {
                if (! x.number.empty() && w.isNumberUsed (x.number)) x.number = w.nextNumber (prev);
                for (auto& ch : x.children) renumber (*ch);
            };
            renumber (*c);
            prev = parent->addChild (std::move (c), index);
            created.push_back (prev->id);
            if (index >= 0) ++index;
        }
    });
    if (! created.empty()) selection.set (created);
}

void MainComponent::duplicateSelected ()
{
    copySelected (false);
    paste();
}

void MainComponent::groupSelected ()
{
    const auto ids = topLevelSelection();
    if (ids.empty()) return;
    CueId groupId;
    controller.edit (tr ("Gruppieren"), [&] (Workspace& w)
    {
        std::vector<Cue*> cues;
        w.forEach ([&] (Cue& c) { if (std::find (ids.begin(), ids.end(), c.id) != ids.end()) cues.push_back (&c); });
        if (cues.empty()) return;
        Cue* parent = cues.front()->parent;
        if (parent == nullptr) return;
        const int index = cues.front()->indexInParent();
        auto g = makeCue (CueType::Group);
        g->number = w.nextNumber (nullptr);
        Cue* grp = parent->addChild (std::move (g), index);
        for (Cue* c : cues)
            if (c->parent != nullptr)
                grp->addChild (c->parent->removeChild (c));
        groupId = grp->id;
    });
    if (! groupId.empty()) selection.setSingle (groupId);
}

// Netzwerk-Cue, der eine Szene am Pult (Avantis, dLive, SQ) abruft; legt das Netzwerk-Ziel beim ersten Mal an
void MainComponent::newShowScene (bool mute)
{
    const CueId listId = selection.list, after = selection.primary();
    CueId created;
    controller.edit (mute ? tr ("Neuer Pult-Kanal") : tr ("Neue Pult-Szene"), [&] (Workspace& w)
    {
        std::string desk;
        for (auto& p : w.settings.networkPatches)
            if (p.avantis) { desk = p.id; break; }
        if (desk.empty())
        {
            NetworkPatch p;
            p.name = "Avantis";
            p.host = "192.168.1.70";
            p.port = kAvantisPort;
            p.osc = false;
            p.tcp = true;
            p.avantis = true;
            w.settings.networkPatches.push_back (p);
            desk = p.id;
        }

        Cue* list = w.find (listId);
        if (list == nullptr || list->type != CueType::CueList) list = w.lists.front().get();
        Cue* parent = list;
        int index = (int) list->children.size();
        if (Cue* sel = w.find (after); sel != nullptr && sel->parent != nullptr)
        {
            parent = sel->parent;
            index = sel->indexInParent() + 1;
        }

        auto c = makeCue (CueType::Network);
        c->name = mute ? "Pult-Kanal Eingang 1" : "Pult-Szene";
        c->number = w.nextNumber (index > 0 ? parent->children[(size_t) index - 1].get() : nullptr);
        c->network.patch = desk;
        c->network.message = mute ? "/mute eingang 1 an" : "/scene 1";
        created = parent->addChild (std::move (c), index)->id;
    });
    controller.applyPatchesAndStages();
    if (! created.empty())
    {
        selection.setSingle (created);
        cueList.scrollToCue (created);
    }
}

void MainComponent::revealCue (const CueId& list, const CueId& cue)
{
    if (selection.list != list) showList (list);
    const bool keep = selection.followPlayhead;
    selection.followPlayhead = false; // nur anzeigen, Playhead nicht verschieben
    selection.setSingle (cue);
    selection.followPlayhead = keep;
    cueList.scrollToCue (cue);
}

void MainComponent::pasteProperties ()
{
    const auto text = juce::SystemClipboard::getTextFromClipboard().toStdString();
    std::shared_ptr<Cue> source;
    {
        app::ShowController::Guard g (controller.modelLock());
        auto cues = controller.workspace().cuesFromJson (text, false);
        if (! cues.empty()) source = std::shared_ptr<Cue> (std::move (cues.front()));
    }
    if (source == nullptr)
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, tr ("Cue-Eigenschaften einfügen"),
                                                tr ("Zuerst einen Cue kopieren (Strg+C), dann Ziel-Cues auswählen."));
        return;
    }
    const auto targets = selection.cues();
    showPastePropertiesDialog (this, [this, source, targets] (unsigned groups)
    {
        controller.edit (tr ("Eigenschaften einfügen"), [&] (Workspace& w)
        {
            for (auto& id : targets)
                if (Cue* c = w.find (id)) pasteCueProperties (*source, *c, groups);
        });
    });
}

void MainComponent::toggleRecording ()
{
    if (! controller.isRecording())
    {
        controller.startRecording();
        return;
    }
    const auto starts = controller.stopRecording();
    if (starts.empty()) return;
    // Gruppe (Zeitachse) aus Start-Cues mit den aufgenommenen Abständen als Pre-Wait
    CueId created;
    const CueId listId = selection.list;
    controller.edit (tr ("Cue-Folge aufnehmen"), [&] (Workspace& w)
    {
        Cue* list = w.find (listId);
        if (list == nullptr || list->type != CueType::CueList) list = w.lists.front().get();
        auto group = std::make_unique<Cue>();
        group->type = CueType::Group;
        group->group.mode = GroupMode::Timeline;
        group->name = tr ("Aufgenommene Cue-Folge").toStdString();
        group->number = w.nextNumber (list->children.empty() ? nullptr : list->children.back().get());
        for (auto& s : starts)
        {
            const Cue* target = w.find (s.cue);
            auto st = std::make_unique<Cue>();
            st->type = CueType::Start;
            st->target = s.cue;
            st->preWait = std::max (0.0, s.time - starts.front().time);
            st->name = "Start " + (target != nullptr ? (target->number.empty() ? target->name : target->number) : std::string());
            group->addChild (std::move (st));
        }
        created = list->addChild (std::move (group))->id;
    });
    selection.setSingle (created);
    cueList.scrollToCue (created);
}

void MainComponent::jumpToTargets ()
{
    std::vector<CueId> targets;
    {
        app::ShowController::Guard g (controller.modelLock());
        for (auto& id : selection.cues())
            if (const Cue* c = controller.workspace().find (id))
            {
                const CueId t = controller.engine().effectiveTarget (*c);
                if (! t.empty() && controller.workspace().find (t) != nullptr) targets.push_back (t);
            }
    }
    if (targets.empty()) return;
    const bool keep = selection.followPlayhead;
    selection.followPlayhead = false;
    selection.set (targets);
    selection.followPlayhead = keep;
    cueList.scrollToCue (targets.back());
}

void MainComponent::saveAsTemplate ()
{
    auto* w = new juce::AlertWindow (tr ("Als Vorlage speichern"), tr ("Name der Vorlage (Patches, Stages, Licht und alle Cues werden übernommen)"), juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("name", controller.title());
    w->addButton (tr ("Speichern"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (tr ("Abbrechen"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w] (int r)
    {
        if (r != 1) return;
        juce::String err;
        if (! controller.saveTemplate (w->getTextEditorContents ("name"), err))
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("Vorlage"), err);
    }), true);
}

void MainComponent::newFromTemplate (const juce::File& f)
{
    askToSaveThen ([this, f]
    {
        juce::String err;
        if (! controller.open (f, err, true))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("Vorlage"), err);
            return;
        }
        selection.list = controller.workspace().lists.front()->id;
        rebuildListTabs();
        showList (selection.list);
    });
}

void MainComponent::renumberSelected ()
{
    const auto ids = selection.cues();
    if (ids.empty()) return;
    auto* w = new juce::AlertWindow (tr ("Neu nummerieren"), tr ("Startnummer und Schrittweite"), juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("start", "1", tr ("Start"));
    w->addTextEditor ("step", "1", tr ("Schritt"));
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (tr ("Abbrechen"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, ids] (int r)
    {
        if (r != 1) return;
        const double start = w->getTextEditorContents ("start").replaceCharacter (',', '.').getDoubleValue();
        const double step = std::max (0.001, w->getTextEditorContents ("step").replaceCharacter (',', '.').getDoubleValue());
        controller.edit (tr ("Neu nummerieren"), [&] (Workspace& ws)
        {
            std::vector<Cue*> order;
            ws.forEach ([&] (Cue& c) { if (std::find (ids.begin(), ids.end(), c.id) != ids.end()) order.push_back (&c); });
            for (Cue* c : order) c->number.clear(); // erst freimachen, damit sich die neuen Nummern nicht beißen
            double n = start;
            for (Cue* c : order)
            {
                std::string num = Workspace::formatNumber (n);
                while (ws.isNumberUsed (num)) { n += step; num = Workspace::formatNumber (n); }
                c->number = num;
                n += step;
            }
        });
    }), true);
}

void MainComponent::loadSelectedToTime ()
{
    const CueId id = selection.primary();
    if (id.empty()) return;
    auto* w = new juce::AlertWindow (tr ("Laden bei Zeit"), tr ("Ab welcher Zeit soll der Cue beim nächsten Start laufen?"), juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("time", "0:00.00", tr ("Zeit"));
    w->addButton (tr ("Laden"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (tr ("Abbrechen"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, id] (int r)
    {
        double t;
        if (r == 1 && parseTime (w->getTextEditorContents ("time"), t) && std::isfinite (t))
            controller.loadCue (id, t);
    }), true);
}

void MainComponent::adjustSelectedLevels ()
{
    const auto ids = selection.cues();
    if (ids.empty() || controller.showMode) return;
    auto* w = new juce::AlertWindow (tr ("Pegel der markierten Cues ändern"),
                                     tr ("Wert in dB. „Ändern um“ addiert (z. B. +3 oder -6), „Setzen auf“ überschreibt. Gruppen zählen mit ihrem Inhalt."),
                                     juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("db", "+3", "dB");
    w->addButton (tr ("Ändern um"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (tr ("Setzen auf"), 2);
    w->addButton (tr ("Abbrechen"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, ids] (int r)
    {
        const auto text = w->getTextEditorContents ("db").trim().replaceCharacter (',', '.');
        if (r == 0) return;
        if (text.isEmpty() || ! text.containsOnly ("+-.0123456789") || ! text.containsAnyOf ("0123456789"))
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("Pegel ändern"), tr ("Bitte eine Zahl in dB eingeben."));
            return;
        }
        const double db = text.getDoubleValue();
        controller.edit (tr ("Pegel ändern"), [ids, db, r] (Workspace& ws)
        {
            std::vector<Cue*> cues;
            for (auto& id : ids)
                if (Cue* c = ws.find (id)) cues.push_back (c);
            adjustLevels (cues, db, r == 1);
        });
    }), true);
}

bool MainComponent::doubleTap (double& last)
{
    const double now = juce::Time::getMillisecondCounterHiRes() / 1000.0;
    const bool twice = now - last < 0.5;
    last = twice ? 0.0 : now;
    return twice;
}

void MainComponent::editSelectedCues (const juce::String& label, std::function<void (Cue&)> fn)
{
    const auto ids = selection.cues();
    if (ids.empty() || controller.showMode) return;
    controller.edit (label, [ids, fn] (Workspace& w)
    {
        for (auto& id : ids)
            if (Cue* c = w.find (id)) fn (*c);
    });
}

namespace
{
// Zeiger auf das Feld „Durchläufe“ bzw. den Playlist-Loop; nullptr = Cue lässt sich nicht wiederholen
int* loopCount (Cue& c)
{
    switch (c.type)
    {
        case CueType::Audio: return &c.audio.timing.playCount;
        case CueType::Video: return &c.video.timing.playCount;
        case CueType::MidiFile: return &c.midiFile.playCount;
        default: return nullptr;
    }
}
bool canLoop (const Cue& c) { return loopCount (const_cast<Cue&> (c)) != nullptr || (c.type == CueType::Group && c.group.mode == GroupMode::Playlist); }
MediaTiming* mediaTiming (Cue& c)
{
    return c.type == CueType::Audio ? &c.audio.timing : c.type == CueType::Video ? &c.video.timing : nullptr;
}
bool isLooping (const Cue& c)
{
    if (c.type == CueType::Group) return c.group.loop;
    if (const MediaTiming* t = mediaTiming (const_cast<Cue&> (c)))
        for (int n : t->sliceCounts)
            if (n < 0) return true; // endlos wiederholter Abschnitt (Vamp)
    const int* n = loopCount (const_cast<Cue&> (c));
    return n != nullptr && *n < 0;
}
} // namespace

int MainComponent::selectionLoopState ()
{
    const auto ids = selection.cues();
    app::ShowController::Guard g (controller.modelLock());
    int state = -1;
    for (auto& id : ids)
    {
        const Cue* c = controller.workspace().find (id);
        if (c == nullptr || ! canLoop (*c)) continue;
        if (! isLooping (*c)) return 0; // mindestens einer ohne Loop
        state = 1;
    }
    return state;
}

void MainComponent::toggleSelectionLoop ()
{
    const int state = selectionLoopState();
    if (state < 0) return;
    const bool on = state == 0;
    editSelectedCues (on ? tr ("Loop ein") : tr ("Loop aus"), [on] (Cue& c)
    {
        if (c.type == CueType::Group)
        {
            if (c.group.mode == GroupMode::Playlist) c.group.loop = on;
        }
        else if (int* n = loopCount (c))
        {
            *n = on ? -1 : 1;
            if (! on)
                if (MediaTiming* t = mediaTiming (c))
                    for (int& k : t->sliceCounts)
                        if (k < 0) k = 1; // auch endlose Abschnitte beenden
        }
    });
}

void MainComponent::editNotes ()
{
    const CueId id = selection.primary();
    juce::String notes;
    {
        app::ShowController::Guard g (controller.modelLock());
        const Cue* c = controller.workspace().find (id);
        if (c == nullptr) return;
        notes = juce::String::fromUTF8 (c->notes.c_str());
    }
    auto* w = new juce::AlertWindow (tr ("Notizen"), {}, juce::MessageBoxIconType::NoIcon);
    auto* ed = new juce::TextEditor();
    ed->setMultiLine (true, true);
    ed->setReturnKeyStartsNewLine (true);
    ed->setFont (uiFont (14.0f));
    ed->setText (notes, false);
    ed->setSize (420, 160);
    w->addCustomComponent (ed);
    w->addButton ("OK", 1);
    w->addButton (tr ("Abbrechen"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, id, ed, w] (int res)
    {
        juce::ignoreUnused (w);
        if (res == 1)
        {
            const auto text = ed->getText().toStdString();
            controller.edit (tr ("Notizen ändern"), [id, text] (Workspace& ws) { if (Cue* c = ws.find (id)) c->notes = text; });
        }
        delete ed;
    }), true);
    ed->grabKeyboardFocus();
}

void MainComponent::selectCueByNumber (bool setPlayhead)
{
    auto* w = new juce::AlertWindow (setPlayhead ? tr ("Playhead auf Cue") : tr ("Cue auswählen"), tr ("Cue-Nummer:"), juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("n", {});
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (tr ("Abbrechen"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([this, w, setPlayhead] (int res)
    {
        if (res != 1) return;
        const auto number = w->getTextEditorContents ("n").trim().toStdString();
        CueId id, list;
        {
            app::ShowController::Guard g (controller.modelLock());
            if (const Cue* c = controller.workspace().findByNumber (number))
            {
                id = c->id;
                const Cue* top = c;
                while (top->parent != nullptr) top = top->parent; // oberste Ebene = Cue-Liste
                list = top->id;
                if (setPlayhead && ! list.empty()) controller.engine().setPlayhead (list, id);
            }
        }
        if (id.empty())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("Cue auswählen"),
                                                    tr ("Kein Cue mit der Nummer ") + juce::String::fromUTF8 (number.c_str()));
            return;
        }
        revealCue (list, id);
    }), true);
}

void MainComponent::movePlayheadToSequence (int delta)
{
    // Sequenz = Cue mit allen per Auto-Continue/-Follow angehängten Folgecues; Playhead springt zum Anfang der nächsten
    CueId ph;
    {
        app::ShowController::Guard g (controller.modelLock());
        auto& e = controller.engine();
        for (int guard = 0; guard < 10000; ++guard)
        {
            const CueId before = e.playhead (selection.list);
            if (delta < 0) e.playheadPrevious (selection.list);
            else e.playheadNext (selection.list);
            ph = e.playhead (selection.list);
            if (ph == before || ph.empty()) break;
            const Cue* c = controller.workspace().find (ph);
            if (c == nullptr || c->parent == nullptr) break;
            const int i = c->indexInParent();
            const Cue* prev = i > 0 ? c->parent->children[(size_t) i - 1].get() : nullptr;
            if (prev == nullptr || prev->continueMode == ContinueMode::None) break; // Anfang einer Sequenz
        }
    }
    selection.setSingle (ph);
    cueList.scrollToCue (ph);
}

void MainComponent::movePlayhead (int delta)
{
    CueId ph;
    {
        app::ShowController::Guard g (controller.modelLock());
        if (delta < 0) controller.engine().playheadPrevious (selection.list);
        else controller.engine().playheadNext (selection.list);
        ph = controller.engine().playhead (selection.list);
    }
    selection.setSingle (ph);
    cueList.scrollToCue (ph);
}

// ===================================================================== Dateien

void MainComponent::openFile (const juce::File& f)
{
    juce::String err;
    if (! controller.open (f, err))
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("Öffnen fehlgeschlagen"), err);
        return;
    }
    selection.list = controller.workspace().lists.front()->id;
    rebuildListTabs();
    showList (selection.list);
    applyStartSimple();
}

void MainComponent::save (std::function<void (bool)> done)
{
    if (controller.currentFile() == juce::File())
    {
        saveAs (std::move (done));
        return;
    }
    juce::String err;
    const bool ok = controller.save (err);
    if (! ok)
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("Speichern fehlgeschlagen"), err);
    if (done) done (ok);
}

void MainComponent::saveAs (std::function<void (bool)> done)
{
    auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("AVC Studio").getChildFile ("Workspaces");
    dir.createDirectory();
    chooser = std::make_unique<juce::FileChooser> (tr ("Workspace speichern"), dir.getChildFile (controller.title().upToFirstOccurrenceOf (" *", false, false) + ".avcs"), "*.avcs");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
                          [this, done] (const juce::FileChooser& fc)
    {
        auto f = fc.getResult();
        if (f == juce::File()) { if (done) done (false); return; }
        if (! f.hasFileExtension ("avcs")) f = f.withFileExtension ("avcs");
        juce::String err;
        const bool ok = controller.saveAs (f, err);
        if (! ok)
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("Speichern fehlgeschlagen"), err);
        if (done) done (ok);
    });
}

void MainComponent::askToSaveThen (std::function<void()> next)
{
    if (! controller.isDirty())
    {
        next();
        return;
    }
    juce::AlertWindow::showYesNoCancelBox (juce::MessageBoxIconType::QuestionIcon, tr ("Änderungen speichern?"),
        tr ("Der Workspace „") + controller.title().upToFirstOccurrenceOf (" *", false, false) + tr ("“ wurde geändert."),
        tr ("Speichern"), tr ("Verwerfen"), tr ("Abbrechen"), this,
        juce::ModalCallbackFunction::create ([this, next] (int r)
        {
            if (r == 1) save ([next] (bool ok) { if (ok) next(); });
            else if (r == 2) next();
        }));
}

void MainComponent::checkPreviousSession (const app::crash::Previous& prev)
{
    if (! prev.crashed)
    {
        checkAutosave();
        return;
    }
    const auto& st = prev.state;
    const juce::File original (juce::String::fromUTF8 (st.workspace.c_str()));
    const auto autosaveDir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("AVC Studio").getChildFile ("Autosave");
    const juce::File autosave = autosaveDir.getChildFile ((st.workspace.empty() ? juce::String ("Unbenannt") : original.getFileNameWithoutExtension()) + ".avcs");
    const bool useAutosave = autosave.existsAsFile() && (! original.existsAsFile() || autosave.getLastModificationTime() > original.getLastModificationTime());
    const juce::File source = useAutosave ? autosave : original;

    juce::String text = tr ("Die letzte Sitzung ist nicht sauber zu Ende gegangen");
    if (st.savedAt > 0) text += tr (" (zuletzt gesichert ") + juce::Time (st.savedAt * 1000).formatted ("%d.%m.%Y %H:%M:%S") + ")";
    text += ".\n";
    if (! st.workspaceName.empty()) text += tr ("\nWorkspace: ") + juce::String::fromUTF8 (st.workspaceName.c_str());
    if (! st.running.empty())
    {
        juce::StringArray names;
        for (size_t i = 0; i < st.running.size() && i < 6; ++i) names.add (juce::String::fromUTF8 (st.running[i].c_str()));
        text += tr ("\nZuletzt liefen: ") + names.joinIntoString (", ") + (st.running.size() > 6 ? " …" : "");
    }
    if (prev.report != juce::File())
        text += tr ("\nAbsturzbericht: ") + prev.report.getFullPathName();
    if (! source.existsAsFile())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("AVC Studio wurde unerwartet beendet"), text);
        return;
    }
    text += tr ("\n\nShow an der letzten Stelle fortsetzen? Es wird nichts gestartet – der Playhead steht an der gesicherten Stelle.");
    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::WarningIcon, tr ("AVC Studio wurde unerwartet beendet"), text,
        tr ("Fortsetzen"), tr ("Neu beginnen"), this,
        juce::ModalCallbackFunction::create ([this, st, original, source, useAutosave] (int r)
        {
            if (r != 1)
            {
                if (useAutosave) source.moveToTrash();
                return;
            }
            openFile (source);
            if (useAutosave)
            {
                // Sicherung wieder mit dem Original verbinden, damit Speichern die gewohnte Datei schreibt
                const std::string path = original.getFullPathName().toStdString();
                const bool keepPath = ! st.workspace.empty() && original.getParentDirectory().isDirectory();
                controller.edit (tr ("Wiederhergestellt"), [path, keepPath] (Workspace& w) { w.filePath = keepPath ? path : std::string(); });
            }
            controller.applySession (st);
            controller.log (tr ("Sitzung nach Absturz fortgesetzt – Playhead an der gesicherten Stelle"));
        }));
}

void MainComponent::checkAutosave ()
{
    const auto dir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory).getChildFile ("AVC Studio").getChildFile ("Autosave");
    auto files = dir.findChildFiles (juce::File::findFiles, false, "*.avcs");
    if (files.isEmpty()) return;
    std::sort (files.begin(), files.end(), [] (const juce::File& a, const juce::File& b) { return a.getLastModificationTime() > b.getLastModificationTime(); });
    const auto f = files.getFirst();
    juce::AlertWindow::showOkCancelBox (juce::MessageBoxIconType::QuestionIcon, tr ("Wiederherstellen?"),
        tr ("Es gibt eine automatische Sicherung („") + f.getFileNameWithoutExtension() + tr ("“ vom ")
            + f.getLastModificationTime().formatted ("%d.%m.%Y %H:%M") + tr (").\nWurde AVC Studio unerwartet beendet? Sicherung öffnen?"),
        tr ("Öffnen"), tr ("Verwerfen"), this,
        juce::ModalCallbackFunction::create ([this, f] (int r)
        {
            if (r == 1)
            {
                openFile (f);
                controller.edit (tr ("Wiederhergestellt"), [] (Workspace& w) { w.filePath.clear(); });
            }
            else
                f.moveToTrash();
        }));
}
} // namespace avc::ui
