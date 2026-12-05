// AVC Studio – Oberfläche für Audio-Effekte: Effektliste, Plugin-Fenster, Plugin-Suche
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "PluginHost.h"
#include "ShowController.h"
#include "Theme.h"

#include <functional>

namespace avc::ui
{
// Liste der Effekte einer Kette (Cue-Effekte oder Ausgangs-Effekte)
class EffectsEditor : public juce::Component
{
public:
    using GetFn = std::function<std::vector<EffectSlot>()>;
    using SetFn = std::function<void (const std::vector<EffectSlot>&, const juce::String& label)>;
    // cue: Kennung des Audio-Cues, leer = Ausgangs-Effekte
    EffectsEditor (app::ShowController& controller, GetFn get, SetFn set, CueId cue);
    ~EffectsEditor() override;

    void reload ();
    int preferredHeight () const;
    void resized () override;
    void paint (juce::Graphics&) override;

private:
    struct Row;
    void addEffect ();
    void openEditor (size_t index);

    app::ShowController& controller;
    GetFn get;
    SetFn set;
    CueId cue;
    std::vector<EffectSlot> slots;
    std::vector<std::unique_ptr<Row>> rows;
    juce::TextButton add { juce::String::fromUTF8 ("Effekt hinzufügen …") };
    juce::Label empty;
};

// Suche und Liste der installierten VST3-Plugins
std::unique_ptr<juce::Component> makePluginListPage (app::ShowController& controller);
} // namespace avc::ui
