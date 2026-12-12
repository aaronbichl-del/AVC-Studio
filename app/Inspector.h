// AVC Studio – Inspector: Eigenschaften des ausgewählten Cues (Tabs je nach Cue-Typ)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <avc/Gel.h>
#include "Props.h"
#include "Selection.h"
#include "ShowController.h"

namespace avc::ui
{
class Inspector : public juce::Component, private juce::ChangeListener, private juce::Timer
{
public:
    Inspector (app::ShowController& controller, Selection& selection);
    ~Inspector() override;

    void paint (juce::Graphics&) override;
    void resized () override;
    void showTab (const juce::String& name)
    {
        for (int i = 0; i < tabs.getNumTabs(); ++i)
            if (tabs.getTabNames()[i] == name) tabs.setCurrentTabIndex (i);
    }

    // Für die Unterkomponenten
    app::ShowController& controller;
    Selection& selection;
    CueId cueId;

    // Liest aus dem aktuellen Cue (unter Sperre); Standardwert, wenn keiner gewählt
    template <typename T>
    T read (const std::function<T (const Cue&)>& fn) const
    {
        app::ShowController::Guard g (controller.modelLock());
        const Cue* c = controller.workspace().find (cueId);
        return c != nullptr ? fn (*c) : T {};
    }
    // Ändert den aktuellen Cue – bei allSelected alle ausgewählten Cues gleichen Typs
    void write (const juce::String& label, const std::function<void (Cue&)>& fn, const void* mergeKey, bool allSelected = true);
    // Fade-Cue: Pegel bzw. Geometrie vom Ziel übernehmen (Strg+Umschalt+T wie in QLab)
    void applyGelToCues (const Gel& gel);
    void fadeFromTarget (bool levels);

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override;
    void timerCallback () override;
    void rebuild ();
    void reloadPages ();
    PropPage* addPage (const juce::String& name, int columns = 2);

    void buildBasics (PropPage&);
    void buildTriggers (PropPage&);
    void buildAudio ();
    void buildObjects (PropPage&);
    void buildFadePath (PropPage&);
    void buildVideo (bool camera);
    void buildCameraSource (PropPage&);
    void buildMidiFile (PropPage&);
    void buildText (PropPage&);
    void buildTiming (PropPage&, bool video);
    void buildGeometry (PropPage&, bool text);
    void buildFade (PropPage&);
    void buildGroup (PropPage&);
    void buildControl (PropPage&);
    void buildFadeInOut (PropPage&);
    void buildMic (PropPage&);
    void addPatchProp (PropPage&, std::function<std::string& (Cue&)> field);
    void buildLight (PropPage&);
    void buildNetwork (PropPage&);
    void buildMidi (PropPage&);
    template <typename P> void addValueFade (PropPage&, P Cue::* params, double lo, double hi, bool integer);
    void buildTimecode (PropPage&);
    void buildScript (PropPage&);

    juce::StringArray cueChoices (std::vector<CueId>& ids, bool includeNone) const;

    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
    std::vector<PropPage*> pages;
    std::vector<juce::Component*> extras; // weitere Unterkomponenten mit reload()
    CueType builtType = CueType::Memo;
    CueId builtFor;
    std::vector<std::string> builtMemoTitles; // Memo-Spalten beim letzten Aufbau
    bool flushing = false;
    bool rebuildPending = false;
    void requestRebuild (); // während rebuild(): Eingaben nur für den bisher gezeigten Cue übernehmen
    juce::String headerText;
    bool builtShowMode = false;
};
} // namespace avc::ui
