// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Inspector.h"

#include "Icons.h"
#include "MediaWidgets.h"
#include "PluginViews.h"
#include "ShowControl.h"
#include "TriggerPickers.h"

#include <avc/Avantis.h>
#include <avc/CueTools.h>
#include "LightViews.h"
#include <avc/Gel.h>
#include <avc/LightCommand.h>
#include <avc/ObjectAudio.h>
#include <video/CameraSource.h>

namespace avc::ui
{
namespace
{
    struct NamedColour
    {
        const char* name;
        Color c;
    };
    const NamedColour palette[] = {
        { "Keine", { 0, 0, 0, 0 } },        { "Rot", { 231, 76, 60, 255 } },   { "Orange", { 230, 126, 34, 255 } },
        { "Gelb", { 241, 196, 15, 255 } },  { "Grün", { 46, 204, 113, 255 } }, { "Blau", { 52, 152, 219, 255 } },
        { "Lila", { 155, 89, 182, 255 } },  { "Grau", { 149, 165, 166, 255 } }
    };

    juce::StringArray items (std::initializer_list<const char*> l)
    {
        juce::StringArray a;
        for (auto* s : l) a.add (tr (s));
        return a;
    }

    bool parseNumber (const juce::String& t, double& v)
    {
        auto s = t.trim().replaceCharacter (',', '.');
        if (s.isEmpty() || ! s.containsOnly ("+-0123456789.e")) return false;
        v = s.getDoubleValue();
        return std::isfinite (v);
    }

    juce::String num (double v, int decimals = 2)
    {
        auto s = juce::String (v, decimals);
        if (s.containsChar ('.'))
        {
            s = s.trimCharactersAtEnd ("0");
            if (s.endsWithChar ('.')) s = s.dropLastCharacters (1);
        }
        return s;
    }

    juce::String countText (int c) { return c < 0 ? juce::String::fromUTF8 ("∞") : juce::String (c); }
    bool parseCount (const juce::String& t, int& out)
    {
        auto s = t.trim();
        if (s == juce::String::fromUTF8 ("∞") || s.equalsIgnoreCase ("inf") || s.equalsIgnoreCase ("endlos")) { out = -1; return true; }
        if (! s.containsOnly ("0123456789") || s.isEmpty()) return false;
        out = s.getIntValue();
        return true;
    }

    juce::String colourHex (const Color& c) { return juce::String::formatted ("#%02X%02X%02X%02X", c.r, c.g, c.b, c.a); }
    bool parseHex (const juce::String& t, Color& c)
    {
        auto s = t.trim().trimCharactersAtStart ("#");
        if (! s.containsOnly ("0123456789abcdefABCDEF") || (s.length() != 6 && s.length() != 8)) return false;
        const auto v = (juce::uint32) s.getHexValue64();
        if (s.length() == 6) c = { (std::uint8_t) (v >> 16), (std::uint8_t) (v >> 8), (std::uint8_t) v, 255 };
        else c = { (std::uint8_t) (v >> 24), (std::uint8_t) (v >> 16), (std::uint8_t) (v >> 8), (std::uint8_t) v };
        return true;
    }

    // Fade-Parameter: Schalter + Wert
    class FadeParamEditor : public juce::Component
    {
    public:
        FadeParamEditor (Inspector& i, ParamId p, bool level, double def) : insp (i), param (p), isLevel (level), defaultValue (def)
        {
            toggle.onClick = [this] { apply (toggle.getToggleState(), currentValue()); };
            value.onReturnKey = [this]
            {
                juce::Component::SafePointer<juce::TextEditor> safe (&value);
                commitText();
                if (safe != nullptr) returnFocusToMain (*safe);
            };
            value.onFocusLost = [this] { commitText(); };
            addAndMakeVisible (toggle);
            addAndMakeVisible (value);
        }
        void reload ()
        {
            bool on = false;
            double v = defaultValue;
            {
                app::ShowController::Guard g (insp.controller.modelLock());
                if (const Cue* c = insp.controller.workspace().find (insp.cueId))
                    for (auto& t : c->fade.targets)
                        if (t.param == param) { on = true; v = t.value; }
            }
            toggle.setToggleState (on, juce::dontSendNotification);
            if (! value.hasKeyboardFocus (true))
                value.setText (show (v), false);
            value.setEnabled (on);
        }
        void resized () override
        {
            auto r = getLocalBounds();
            toggle.setBounds (r.removeFromLeft (28));
            value.setBounds (r.removeFromLeft (110));
        }

    private:
        juce::String show (double v) const
        {
            if (isLevel) return formatDb (v);
            if (param.kind == ParamId::Kind::Opacity || param.kind == ParamId::Kind::EffectParam) return num (v * 100.0, 1) + " %";
            return num (v, 3);
        }
        double currentValue ()
        {
            double v;
            return parse (value.getText(), v) ? v : defaultValue;
        }
        bool parse (const juce::String& t, double& v) const
        {
            if (isLevel) return parseDb (t, v);
            if (param.kind == ParamId::Kind::Opacity || param.kind == ParamId::Kind::EffectParam)
            {
                if (! parseNumber (t.upToFirstOccurrenceOf ("%", false, false), v)) return false;
                v = juce::jlimit (0.0, 1.0, v / 100.0);
                return true;
            }
            return parseNumber (t, v);
        }
        void commitText ()
        {
            double v;
            if (parse (value.getText(), v)) apply (true, v);
            reload();
        }
        void apply (bool on, double v)
        {
            const ParamId p = param;
            insp.write (tr ("Fade ändern"), [p, on, v] (Cue& c)
            {
                auto& t = c.fade.targets;
                t.erase (std::remove_if (t.begin(), t.end(), [&] (const FadeTarget& f) { return f.param == p; }), t.end());
                if (on) t.push_back ({ p, v });
            }, this);
            reload();
        }
        Inspector& insp;
        ParamId param;
        bool isLevel;
        double defaultValue;
        juce::ToggleButton toggle;
        juce::TextEditor value;
    };

    // Datei-Auswahl
    class FileChooserRow : public juce::Component
    {
    public:
        // kind: 0 = Audio, 1 = Video, 2 = MIDI-Datei
        FileChooserRow (Inspector& i, int k) : insp (i), kind (k)
        {
            name.setColour (juce::Label::textColourId, colours::text);
            choose.setButtonText (tr ("Wählen …"));
            choose.onClick = [this] { pick(); };
            reveal.setButtonText (tr ("Im Explorer zeigen"));
            reveal.onClick = [this] { juce::File (path).revealToUser(); };
            addAndMakeVisible (name);
            addAndMakeVisible (choose);
            addAndMakeVisible (reveal);
        }
        void reload ()
        {
            path = insp.read<juce::String> ([this] (const Cue& c) { return juce::String::fromUTF8 ((kind == 1 ? c.video.file : kind == 2 ? c.midiFile.file : c.audio.file).c_str()); });
            name.setText (path.isEmpty() ? tr ("– keine Datei –") : path, juce::dontSendNotification);
            reveal.setEnabled (path.isNotEmpty());
        }
        void resized () override
        {
            auto r = getLocalBounds();
            reveal.setBounds (r.removeFromRight (130));
            r.removeFromRight (4);
            choose.setBounds (r.removeFromRight (90));
            name.setBounds (r);
        }

    private:
        void pick ()
        {
            const juce::String pattern = kind == 1 ? "*.mov;*.mp4;*.m4v;*.avi;*.mkv;*.mxf;*.png;*.jpg;*.jpeg;*.bmp;*.tif;*.tiff"
                                       : kind == 2 ? "*.mid;*.midi;*.smf"
                                                   : "*.wav;*.aif;*.aiff;*.flac;*.mp3;*.ogg;*.m4a;*.aac;*.caf;*.w64";
            chooser = std::make_unique<juce::FileChooser> (tr ("Datei wählen"), juce::File (path).getParentDirectory(), pattern);
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (f == juce::File()) return;
                const std::string p = f.getFullPathName().toStdString();
                const int k = kind;
                auto& host = insp.controller.host();
                insp.write (tr ("Datei wählen"), [p, k, &host] (Cue& c)
                {
                    (k == 1 ? c.video.file : k == 2 ? c.midiFile.file : c.audio.file) = p;
                    host.refreshMediaInfo (c);
                }, nullptr, false);
            });
        }
        Inspector& insp;
        int kind;
        juce::String path;
        juce::Label name;
        juce::TextButton choose, reveal;
        std::unique_ptr<juce::FileChooser> chooser;
    };
} // namespace

// ===================================================================== Aufbau

Inspector::Inspector (app::ShowController& c, Selection& s) : controller (c), selection (s)
{
    tabs.setTabBarDepth (36);
    tabs.setOutline (0);
    addAndMakeVisible (tabs);
    controller.addChangeListener (this);
    selection.addChangeListener (this);
    rebuild();
    startTimerHz (4);
}

Inspector::~Inspector()
{
    controller.removeChangeListener (this);
    selection.removeChangeListener (this);
}

void Inspector::changeListenerCallback (juce::ChangeBroadcaster* src)
{
    if (src == &selection)
    {
        requestRebuild();
        return;
    }
    // Typ geändert oder Cue gelöscht → neu aufbauen, sonst nur Werte neu laden
    bool exists = false;
    CueType t = CueType::Memo;
    bool memosChanged = false;
    {
        app::ShowController::Guard g (controller.modelLock());
        if (const Cue* cue = controller.workspace().find (cueId)) { exists = true; t = cue->type; }
        memosChanged = controller.workspace().settings.memoColumns != builtMemoTitles;
    }
    if (! exists || t != builtType || cueId != builtFor || memosChanged)
        requestRebuild();
    else if (! flushing && ! rebuildPending)
        reloadPages();
}

// Neuaufbau eine Runde später: Die Meldung kommt oft aus dem Rückruf eines Feldes, das der Aufbau löschen würde
void Inspector::requestRebuild ()
{
    if (rebuildPending) return;
    rebuildPending = true;
    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<Inspector> (this)]
    {
        if (safe == nullptr) return;
        safe->rebuildPending = false;
        safe->rebuild();
    });
}

void Inspector::timerCallback ()
{
    if (builtShowMode != controller.showMode)
        rebuild();
    else
        reloadPages();
}

void Inspector::write (const juce::String& label, const std::function<void (Cue&)>& fn, const void* mergeKey, bool allSelected)
{
    if (controller.showMode) return;
    std::vector<CueId> ids { cueId };
    if (allSelected && ! flushing && selection.cues().size() > 1)
        ids = selection.cues();
    const CueType type = builtType;
    controller.edit (label, [ids, fn, type, allSelected] (Workspace& w)
    {
        for (auto& id : ids)
            if (Cue* c = w.find (id))
                if (! allSelected || ids.size() == 1 || c->type == type)
                    fn (*c);
    }, mergeKey);
}

juce::StringArray Inspector::cueChoices (std::vector<CueId>& ids, bool includeNone) const
{
    juce::StringArray names;
    ids.clear();
    if (includeNone) { names.add (tr ("– keines –")); ids.push_back ({}); }
    app::ShowController::Guard g (controller.modelLock());
    controller.workspace().forEach ([&] (Cue& c)
    {
        if (c.id == cueId) return;
        juce::String n = juce::String::fromUTF8 (c.number.c_str());
        if (c.type == CueType::CueList || c.type == CueType::CueCart) n = tr ("[Liste] ");
        names.add ((n.isEmpty() ? juce::String() : n + "  ") + juce::String::fromUTF8 (c.displayName().c_str()));
        ids.push_back (c.id);
    });
    return names;
}

PropPage* Inspector::addPage (const juce::String& name, int columns)
{
    auto* page = new PropPage (columns);
    auto* vp = new juce::Viewport();
    // Kein Tastaturfokus: sonst schluckt der Bereich die Pfeiltasten (Playhead) und scrollt stattdessen
    vp->setWantsKeyboardFocus (false);
    vp->setViewedComponent (page, true);
    vp->setScrollBarsShown (true, false);
    tabs.addTab (name, colours::panel, vp, true);
    pages.push_back (page);
    return page;
}

void Inspector::rebuild ()
{
    // Eingabe im Textfeld übernehmen, bevor die Felder verschwinden (JUCE meldet den Fokusverlust erst später)
    // – nur für den bisher gezeigten Cue, nicht für eine inzwischen geänderte Auswahl
    if (! cueId.empty())
    {
        flushing = true;
        for (auto* p : pages) p->flushAll();
        flushing = false;
    }
    const int lastTab = tabs.getCurrentTabIndex();
    const auto lastTabName = lastTab >= 0 ? tabs.getTabNames()[lastTab] : juce::String();
    tabs.clearTabs();
    pages.clear();
    extras.clear();
    builtShowMode = controller.showMode;

    cueId = selection.primary();
    builtFor = cueId;
    {
        app::ShowController::Guard g (controller.modelLock());
        const Cue* c = controller.workspace().find (cueId);
        if (c == nullptr)
        {
            cueId.clear();
            headerText = selection.empty() ? tr ("Kein Cue ausgewählt") : juce::String();
            repaint();
            resized();
            return;
        }
        builtType = c->type;
        headerText = (c->number.empty() ? juce::String() : juce::String::fromUTF8 (c->number.c_str()) + "  ") + juce::String::fromUTF8 (c->displayName().c_str())
                     + "   " + juce::String::fromUTF8 ("·") + "   " + juce::String::fromUTF8 (displayName (c->type));
        if (selection.cues().size() > 1)
            headerText << "  (" << (int) selection.cues().size() << tr (" ausgewählt – Änderungen gelten für alle") << ")";
    }

    buildBasics (*addPage (tr ("Grundlagen")));
    if (builtType != CueType::CueList && builtType != CueType::CueCart)
        buildTriggers (*addPage (tr ("Trigger"), 1));
    switch (builtType)
    {
        case CueType::Audio: buildAudio(); break;
        case CueType::Video: buildVideo (false); break;
        case CueType::Camera: buildVideo (true); break;
        case CueType::MidiFile: buildMidiFile (*addPage (tr ("MIDI-Datei"))); break;
        case CueType::Text:
            buildText (*addPage (tr ("Text")));
            buildGeometry (*addPage (tr ("Geometrie")), true);
            break;
        case CueType::Fade: buildFade (*addPage (tr ("Fade"))); buildFadePath (*addPage (tr ("Pfad"), 2)); break;
        case CueType::Group: buildGroup (*addPage (tr ("Gruppe"))); break;
        case CueType::Load: case CueType::Devamp: case CueType::Target: case CueType::Wait: case CueType::Stop:
            buildControl (*addPage (tr ("Aktion")));
            break;
        case CueType::Mic: buildMic (*addPage (tr ("Eingang & Pegel"), 1)); break;
        case CueType::Light: buildLight (*addPage (tr ("Licht"), 1)); break;
        case CueType::Network: buildNetwork (*addPage (tr ("Netzwerk"))); break;
        case CueType::Midi: buildMidi (*addPage (tr ("MIDI"))); break;
        case CueType::Timecode: buildTimecode (*addPage (tr ("Timecode"), 1)); break;
        case CueType::Script: buildScript (*addPage (tr ("Script"), 1)); break;
        default: break;
    }

    for (auto* p : pages)
        p->setEditable (! controller.showMode);
    keepKeysForCueList (*this);
    reloadPages();
    for (int i = 0; i < tabs.getNumTabs(); ++i)
        if (tabs.getTabNames()[i] == lastTabName)
            tabs.setCurrentTabIndex (i, false);
    resized();
    repaint();
}

void Inspector::reloadPages ()
{
    for (auto* p : pages) p->reloadAll();
}

void Inspector::paint (juce::Graphics& g)
{
    g.fillAll (colours::panel);
    auto head = getLocalBounds().removeFromTop (44).reduced (14, 8);
    if (cueId.empty())
    {
        drawCaption (g, headerText, head);
        return;
    }
    auto ic = head.removeFromLeft (28).toFloat().withSizeKeepingCentre (28.0f, 28.0f);
    g.setColour (icons::colourFor (builtType).withAlpha (0.15f));
    g.fillRoundedRectangle (ic, 7.0f);
    icons::draw (g, icons::iconFor (builtType), ic.reduced (6.0f), icons::colourFor (builtType));
    head.removeFromLeft (12);
    g.setColour (colours::text);
    g.setFont (uiFont (17.0f, Weight::Bold));
    g.drawText (headerText, head, juce::Justification::centredLeft, true);
}

void Inspector::resized ()
{
    auto r = getLocalBounds();
    r.removeFromTop (44);
    tabs.setBounds (r.reduced (6, 0));
    for (int i = 0; i < tabs.getNumTabs(); ++i)
        if (auto* vp = dynamic_cast<juce::Viewport*> (tabs.getTabContentComponent (i)))
            if (auto* page = dynamic_cast<PropPage*> (vp->getViewedComponent()))
                page->setSize (std::max (400, tabs.getWidth() - 12), page->requiredHeight());
}

// ===================================================================== Seiten

void Inspector::buildBasics (PropPage& p)
{
    p.add (std::make_unique<TextProp> (tr ("Nummer"),
        [this] { return read<juce::String> ([] (const Cue& c) { return juce::String::fromUTF8 (c.number.c_str()); }); },
        [this] (const juce::String& t)
        {
            const std::string s = t.trim().toStdString();
            {
                app::ShowController::Guard g (controller.modelLock());
                if (controller.workspace().isNumberUsed (s, controller.workspace().find (cueId))) return false;
            }
            write (tr ("Nummer ändern"), [s] (Cue& c) { c.number = s; }, nullptr, false);
            return true;
        }));
    p.add (std::make_unique<TextProp> (tr ("Name"),
        [this] { return read<juce::String> ([] (const Cue& c) { return juce::String::fromUTF8 (c.name.c_str()); }); },
        [this] (const juce::String& t) { const auto s = t.toStdString(); write (tr ("Name ändern"), [s] (Cue& c) { c.name = s; }, nullptr); return true; }));

    if (needsCueTarget (builtType))
    {
        auto ids = std::make_shared<std::vector<CueId>>();
        auto names = cueChoices (*ids, true);
        p.add (std::make_unique<ChoiceProp> (tr ("Ziel"), names,
            [this, ids] { const auto t = read<CueId> ([] (const Cue& c) { return c.target; }); for (size_t i = 0; i < ids->size(); ++i) if ((*ids)[i] == t) return (int) i; return 0; },
            [this, ids] (int i) { const CueId t = (*ids)[(size_t) i]; write (tr ("Ziel ändern"), [t] (Cue& c) { c.target = t; }, nullptr); }));
    }

    auto timeProp = [this] (const char* label, double Cue::*field)
    {
        return std::make_unique<TextProp> (tr (label),
            [this, field] { return formatTime (read<double> ([field] (const Cue& c) { return c.*field; })); },
            [this, field, label] (const juce::String& t)
            {
                double v;
                if (! parseTime (t, v) || ! std::isfinite (v) || v < 0) return false;
                write (tr (label) + tr (" ändern"), [field, v] (Cue& c) { c.*field = v; }, nullptr);
                return true;
            });
    };
    p.add (timeProp ("Pre-Wait", &Cue::preWait));
    p.add (timeProp ("Post-Wait", &Cue::postWait));
    p.add (std::make_unique<ChoiceProp> (tr ("Fortsetzen"), items ({ "Nicht fortsetzen", "Auto-Continue (nach Post-Wait)", "Auto-Follow (nach Ende)" }),
        [this] { return (int) read<ContinueMode> ([] (const Cue& c) { return c.continueMode; }); },
        [this] (int i) { write (tr ("Fortsetzen ändern"), [i] (Cue& c) { c.continueMode = (ContinueMode) i; }, nullptr); }));
    p.add (std::make_unique<ChoiceProp> (tr ("Erneuter Start"), items ({ "Nichts tun", "Stoppen", "Sofort stoppen", "Ausblenden und stoppen", "Neu starten", "Zusätzlich starten" }),
        [this] { return (int) read<SecondTrigger> ([] (const Cue& c) { return c.secondTrigger; }); },
        [this] (int i) { write (tr ("Erneuter Start ändern"), [i] (Cue& c) { c.secondTrigger = (SecondTrigger) i; }, nullptr); }));
    // Ansage im Talkback, sobald der Cue Standby wird (Patch unter Einstellungen → Workspace)
    p.add (std::make_unique<TextProp> (tr ("Ansage"),
        [this] { return read<juce::String> ([] (const Cue& c) { return juce::String::fromUTF8 (c.announce.c_str()); }); },
        [this] (const juce::String& t) { const auto s = t.trim().toStdString(); write (tr ("Ansage ändern"), [s] (Cue& c) { c.announce = s; }, nullptr); return true; }));

    p.columnBreak();
    p.add (std::make_unique<TextProp> (tr ("Notizen"),
        [this] { return read<juce::String> ([] (const Cue& c) { return juce::String::fromUTF8 (c.notes.c_str()); }); },
        [this] (const juce::String& t) { const auto s = t.toStdString(); write (tr ("Notizen ändern"), [s] (Cue& c) { c.notes = s; }, nullptr); return true; }, true));
    juce::StringArray colourNames;
    for (auto& pc : palette) colourNames.add (tr (pc.name));
    p.add (std::make_unique<ChoiceProp> (tr ("Farbe"), colourNames,
        [this] { const Color col = read<Color> ([] (const Cue& c) { return c.color; }); for (int i = 0; i < (int) std::size (palette); ++i) if (palette[i].c == col) return i; return 0; },
        [this] (int i) { const Color col = palette[i].c; write (tr ("Farbe ändern"), [col] (Cue& c) { c.color = col; }, nullptr); }));
    p.add (std::make_unique<BoolProp> (tr ("Aktiviert"), tr ("Cue ist scharf (wird ausgeführt)"),
        [this] { return read<bool> ([] (const Cue& c) { return c.armed; }); },
        [this] (bool b) { write (b ? tr ("Aktivieren") : tr ("Deaktivieren"), [b] (Cue& c) { c.armed = b; }, nullptr); }));
    p.add (std::make_unique<BoolProp> (tr ("Markiert"), tr ("Zum Nacharbeiten markieren"),
        [this] { return read<bool> ([] (const Cue& c) { return c.flagged; }); },
        [this] (bool b) { write (tr ("Markierung ändern"), [b] (Cue& c) { c.flagged = b; }, nullptr); }));

    // Memo-Spalten der Liste (Rechtsklick auf die Kopfzeile der Cue-Liste)
    std::vector<std::string> memoTitles;
    {
        app::ShowController::Guard g (controller.modelLock());
        memoTitles = controller.workspace().settings.memoColumns;
    }
    builtMemoTitles = memoTitles;
    for (size_t i = 0; i < memoTitles.size(); ++i)
    {
        const juce::String title = memoTitles[i].empty() ? tr ("Memo ") + juce::String ((int) i + 1) : juce::String::fromUTF8 (memoTitles[i].c_str());
        p.add (std::make_unique<TextProp> (title,
            [this, i] { return read<juce::String> ([i] (const Cue& c) { return i < c.memos.size() ? juce::String::fromUTF8 (c.memos[i].c_str()) : juce::String(); }); },
            [this, i] (const juce::String& t)
            {
                const auto s = t.trim().toStdString();
                write (tr ("Memo ändern"), [i, s] (Cue& c)
                {
                    if (c.memos.size() <= i) c.memos.resize (i + 1);
                    c.memos[i] = s;
                    while (! c.memos.empty() && c.memos.back().empty()) c.memos.pop_back();
                }, nullptr);
                return true;
            }));
    }
}

// Auslöser eines Cues (eigener Reiter wie „Triggers“ in QLab): Taste, MIDI, Timecode, Uhrzeit
void Inspector::buildTriggers (PropPage& p)
{
    // Alle Auslöser werden per Maus gewählt: Klick auf das Feld öffnet die Auswahl, „×“ entfernt den Auslöser
    p.add (std::make_unique<PickerProp> (tr ("Tastenkürzel"),
        [this] { return hotkeyText (read<std::string> ([] (const Cue& c) { return c.hotkey; })); },
        [this]
        {
            return makeKeyPicker ([this] (const juce::String& desc)
            {
                const auto s = desc.toStdString();
                write (tr ("Tastenkürzel ändern"), [s] (Cue& c) { c.hotkey = s; }, nullptr, false);
            });
        },
        [this] { write (tr ("Tastenkürzel entfernen"), [] (Cue& c) { c.hotkey.clear(); }, nullptr, false); },
        tr ("Keine Taste – klicken zum Auswählen"),
        tr ("Eine Taste, die diesen Cue jederzeit startet (auch im Cart)")));
    p.add (std::make_unique<PickerProp> (tr ("MIDI-Auslöser"),
        [this] { return midiTriggerText (read<std::string> ([] (const Cue& c) { return c.midiTrigger; })); },
        [this]
        {
            return makeMidiPicker (read<std::string> ([] (const Cue& c) { return c.midiTrigger; }), controller.control(),
                [this] (const std::string& s) { write (tr ("MIDI-Auslöser ändern"), [s] (Cue& c) { c.midiTrigger = s; }, nullptr, false); });
        },
        [this] { write (tr ("MIDI-Auslöser entfernen"), [] (Cue& c) { c.midiTrigger.clear(); }, nullptr, false); },
        tr ("Kein MIDI-Auslöser – klicken zum Auswählen oder Lernen"),
        tr ("Note, Controller oder Programmwechsel am MIDI-Eingang startet diesen Cue")));
    p.add (std::make_unique<TextProp> (tr ("OSC-Auslöser"),
        [this] { return juce::String::fromUTF8 (read<std::string> ([] (const Cue& c) { return c.oscTrigger; }).c_str()); },
        [this] (const juce::String& t)
        {
            auto s = t.trim().toStdString();
            if (! s.empty() && s[0] != '/') return false; // OSC-Adressen beginnen mit „/“
            write (tr ("OSC-Auslöser ändern"), [s] (Cue& c) { c.oscTrigger = s; }, nullptr, false);
            return true;
        }));
    p.add (std::make_unique<PickerProp> (tr ("Timecode-Auslöser"),
        [this]
        {
            const double t = read<double> ([] (const Cue& c) { return c.timecodeTrigger; });
            return t < 0.0 ? juce::String() : app::Timecode::fromSeconds (t, TimecodeFormat::Fps25).toString();
        },
        [this]
        {
            return makeTimecodePicker (read<double> ([] (const Cue& c) { return c.timecodeTrigger; }),
                [this] { return controller.control().receivedTimecode(); },
                [this] (double v) { write (tr ("Timecode-Auslöser ändern"), [v] (Cue& c) { c.timecodeTrigger = v; }, nullptr, false); });
        },
        [this] { write (tr ("Timecode-Auslöser entfernen"), [] (Cue& c) { c.timecodeTrigger = -1.0; }, nullptr, false); },
        tr ("Kein Timecode – klicken zum Auswählen"),
        tr ("Startet den Cue, wenn eingehender MTC/LTC diese Zeit erreicht")));
    p.add (std::make_unique<TextProp> (tr ("Uhrzeit-Auslöser"),
        [this] { return clockInputText (read<double> ([] (const Cue& c) { return c.wallClockTrigger; })); },
        [this] (const juce::String& t)
        {
            if (t.trim().isEmpty()) // leer = Auslöser entfernen
            {
                write (tr ("Uhrzeit-Auslöser entfernen"), [] (Cue& c) { c.wallClockTrigger = -1.0; }, nullptr, false);
                return true;
            }
            const auto sec = parseClockInput (t);
            if (! sec) return false;
            const double v = *sec;
            write (tr ("Uhrzeit-Auslöser ändern"), [v] (Cue& c) { c.wallClockTrigger = v; }, nullptr, false);
            return true;
        }));
    std::function<void()> reloadDays;
    auto days = makeWeekdayRow ([this] { return read<int> ([] (const Cue& c) { return c.wallClockDays; }); },
                                [this] (int mask) { write (tr ("Wochentage ändern"), [mask] (Cue& c) { c.wallClockDays = mask; }, nullptr, false); },
                                reloadDays);
    p.add (std::make_unique<CustomProp> (tr ("Wochentage"), std::move (days), 32, reloadDays));
}

void Inspector::buildFadeInOut (PropPage& p)
{
    auto prop = [this, &p] (const char* label, double Cue::*field)
    {
        p.add (std::make_unique<TextProp> (tr (label),
            [this, field] { return formatTime (read<double> ([field] (const Cue& c) { return c.*field; })); },
            [this, field, label] (const juce::String& t)
            {
                double v;
                if (! parseTime (t, v) || ! std::isfinite (v) || v < 0) return false;
                write (tr (label), [field, v] (Cue& c) { c.*field = v; }, nullptr);
                return true;
            }));
    };
    prop ("Einblenden", &Cue::fadeInTime);
    prop ("Ausblenden", &Cue::fadeOutTime);
}

void Inspector::addPatchProp (PropPage& p, std::function<std::string& (Cue&)> field)
{
    juce::StringArray patchNames;
    {
        app::ShowController::Guard g (controller.modelLock());
        for (auto& pa : controller.workspace().settings.patches) patchNames.add (juce::String::fromUTF8 (pa.name.c_str()));
    }
    p.add (std::make_unique<ChoiceProp> (tr ("Audio-Patch"), patchNames,
        [this, field]
        {
            app::ShowController::Guard g (controller.modelLock());
            Cue* c = controller.workspace().find (cueId);
            auto& ps = controller.workspace().settings.patches;
            for (int i = 0; i < (int) ps.size(); ++i) if (c != nullptr && ps[(size_t) i].id == field (*c)) return i;
            return -1;
        },
        [this, field] (int i)
        {
            std::string id;
            { app::ShowController::Guard g (controller.modelLock()); id = controller.workspace().settings.patches[(size_t) i].id; }
            write (tr ("Patch ändern"), [id, field] (Cue& c) { field (c) = id; }, nullptr);
        }));
}

void Inspector::buildMic (PropPage& p)
{
    addPatchProp (p, [] (Cue& c) -> std::string& { return c.mic.patch; });
    p.add (std::make_unique<TextProp> (tr ("Eingänge"),
        [this] { return read<juce::String> ([] (const Cue& c) { juce::StringArray a; for (int i : c.mic.inputs) a.add (juce::String (i + 1)); return a.joinIntoString (", "); }); },
        [this] (const juce::String& t)
        {
            juce::StringArray a;
            a.addTokens (t, ", ", "");
            a.removeEmptyStrings();
            std::vector<int> in;
            for (auto& x : a) { if (! x.containsOnly ("0123456789")) return false; in.push_back (std::max (0, x.getIntValue() - 1)); }
            if (in.empty()) return false;
            write (tr ("Eingänge ändern"), [in] (Cue& c) { c.mic.inputs = in; }, nullptr);
            return true;
        }));
    p.add (std::make_unique<TextProp> (tr ("Pegel (dB)"),
        [this] { return formatDb (read<double> ([] (const Cue& c) { return c.mic.mainDb; })); },
        [this] (const juce::String& t) { double v; if (! parseDb (t, v)) return false; write (tr ("Pegel ändern"), [v] (Cue& c) { c.mic.mainDb = v; }, this); return true; }));
    p.add (std::make_unique<TextProp> (tr ("Dauer"),
        [this] { return formatTime (read<double> ([] (const Cue& c) { return c.mic.duration; })); },
        [this] (const juce::String& t) { double v; if (! parseTime (t, v) || v <= 0) return false; write (tr ("Dauer ändern"), [v] (Cue& c) { c.mic.duration = v; }, nullptr); return true; }))->withReset (tr ("∞"), juce::String::fromUTF8 ("∞"), tr ("Zurück auf endlos (∞)"));
}

void Inspector::buildLight (PropPage& p)
{
    p.add (std::make_unique<TextProp> (tr ("Befehle"),
        [this] { return read<juce::String> ([] (const Cue& c) { return juce::String::fromUTF8 (c.light.command.c_str()); }); },
        [this] (const juce::String& t)
        {
            LightSettings ls;
            { app::ShowController::Guard g (controller.modelLock()); ls = controller.workspace().settings.light; }
            const auto r = parseLightCommand (t.toStdString(), ls.fixtures, ls.groups);
            if (! r.ok()) return false;
            const auto cmd = t.toStdString();
            const auto levels = r.levels;
            write (tr ("Licht ändern"), [cmd, levels] (Cue& c) { c.light.command = cmd; c.light.levels = levels; }, nullptr);
            return true;
        }, true));
    auto check = std::make_unique<juce::Label>();
    auto* cl = check.get();
    cl->setFont (monoFont (13.0f));
    p.add (std::make_unique<CustomProp> (tr ("Ergebnis"), std::move (check), 28, [this, cl]
    {
        LightSettings ls;
        std::string cmd;
        size_t count = 0;
        {
            app::ShowController::Guard g (controller.modelLock());
            ls = controller.workspace().settings.light;
            if (const Cue* c = controller.workspace().find (cueId)) { cmd = c->light.command; count = c->light.levels.size(); }
        }
        const auto r = parseLightCommand (cmd, ls.fixtures, ls.groups);
        cl->setColour (juce::Label::textColourId, r.ok() ? colours::textDim : colours::broken);
        cl->setText (r.ok() ? juce::String ((int) count) + tr (" Werte  ·  Beispiel: 1-4 @ 50   |   Front rot = 100   |   alle @ 0")
                            : juce::String::fromUTF8 (r.error.c_str()), juce::dontSendNotification);
    }));
    auto gelButton = std::make_unique<juce::TextButton> (tr ("Farbfilter wählen …"));
    auto* gb = gelButton.get();
    gb->onClick = [this, gb]
    {
        juce::Component::SafePointer<Inspector> safe (this);
        showGelMenu (*gb, [safe] (const Gel& gel) { if (safe != nullptr) safe->applyGelToCues (gel); });
    };
    p.add (std::make_unique<CustomProp> (tr ("Farbe"), std::move (gelButton), 32));
    p.add (std::make_unique<TextProp> (tr ("Fadezeit"),
        [this] { return formatTime (read<double> ([] (const Cue& c) { return c.light.fadeTime; })); },
        [this] (const juce::String& t) { double v; if (! parseTime (t, v) || ! std::isfinite (v) || v < 0) return false; write (tr ("Fadezeit ändern"), [v] (Cue& c) { c.light.fadeTime = v; }, nullptr); return true; }));
    p.add (std::make_unique<ChoiceProp> (tr ("Kurve"), items ({ "Linear", "S-Kurve", "Schnell", "Langsam" }),
        [this] { const auto fc = read<FadeCurve> ([] (const Cue& c) { return c.light.curve; }); return fc == FadeCurve::Linear ? 0 : fc == FadeCurve::SCurve ? 1 : fc == FadeCurve::Sharp ? 2 : 3; },
        [this] (int i) { const FadeCurve fc = i == 0 ? FadeCurve::Linear : i == 1 ? FadeCurve::SCurve : i == 2 ? FadeCurve::Sharp : FadeCurve::Slow;
                         write (tr ("Kurve ändern"), [fc] (Cue& c) { c.light.curve = fc; }, nullptr); }));
}

void Inspector::applyGelToCues (const Gel& gel)
{
    std::vector<Fixture> fx;
    {
        app::ShowController::Guard g (controller.modelLock());
        fx = controller.workspace().settings.light.fixtures;
    }
    write (tr ("Farbfilter anwenden"), [fx, &gel] (Cue& c)
    {
        if (c.type != CueType::Light || applyGel (c.light.levels, fx, gel) == 0) return;
        c.light.command = lightLevelsToCommand (c.light.levels, fx);
    }, nullptr);
}

void Inspector::fadeFromTarget (bool levels)
{
    std::vector<FadeTarget> values;
    {
        app::ShowController::Guard g (controller.modelLock());
        auto& w = controller.workspace();
        const Cue* c = w.find (cueId);
        const Cue* t = c != nullptr && c->type == CueType::Fade ? w.find (controller.engine().effectiveTarget (*c)) : nullptr;
        if (t == nullptr) return;
        const AudioPatch* pa = w.findPatch (t->type == CueType::Audio ? t->audio.patch : t->type == CueType::Mic ? t->mic.patch : t->video.patch);
        values = fadeTargetsFromCue (*t, levels, ! levels, pa != nullptr ? pa->cueOutputs : 2);
    }
    write (levels ? tr ("Pegel vom Ziel") : tr ("Geometrie vom Ziel"), [values] (Cue& c)
    {
        for (auto& v : values)
        {
            // ohne verschachteltes Lambda (MSVC)
            bool found = false;
            for (auto& x : c.fade.targets)
                if (x.param == v.param) { x.value = v.value; found = true; }
            if (! found) c.fade.targets.push_back (v);
        }
    }, nullptr, false);
}

// Fade eines Zahlwerts (Netzwerk-/MIDI-Cues): an/aus, von, bis, Dauer, Kurve, Senderate
template <typename P>
void Inspector::addValueFade (PropPage& p, P Cue::* params, double lo, double hi, bool integer)
{
    p.add (std::make_unique<BoolProp> (tr ("Fade"), tr ("Wert über die Zeit senden"),
        [this, params] { return read<bool> ([params] (const Cue& c) { return (c.*params).fade.enabled; }); },
        [this, params] (bool v) { write (tr ("Fade ein/aus"), [params, v] (Cue& c) { (c.*params).fade.enabled = v; }, nullptr); }));
    auto num = [this, &p, params, lo, hi, integer] (const char* label, double ValueFade::* field)
    {
        p.add (std::make_unique<TextProp> (tr (label),
            [this, params, field, integer]
            {
                const double v = read<double> ([params, field] (const Cue& c) { return (c.*params).fade.*field; });
                return integer ? juce::String (juce::roundToInt (v)) : juce::String (v, 3);
            },
            [this, params, field, lo, hi, label] (const juce::String& t)
            {
                const auto s = t.trim().replaceCharacter (',', '.');
                if (s.isEmpty() || ! s.containsOnly ("+-0123456789.eE")) return false;
                const double v = juce::jlimit (lo, hi, s.getDoubleValue());
                write (tr (label), [params, field, v] (Cue& c) { (c.*params).fade.*field = v; }, nullptr);
                return true;
            }));
    };
    num ("Von", &ValueFade::from);
    num ("Bis", &ValueFade::to);
    p.add (std::make_unique<TextProp> (tr ("Fade-Dauer"),
        [this, params] { return formatTime (read<double> ([params] (const Cue& c) { return (c.*params).fade.duration; })); },
        [this, params] (const juce::String& t)
        {
            double v;
            if (! parseTime (t, v) || ! std::isfinite (v) || v < 0) return false;
            write (tr ("Fade-Dauer ändern"), [params, v] (Cue& c) { (c.*params).fade.duration = v; }, nullptr);
            return true;
        }));
    p.add (std::make_unique<ChoiceProp> (tr ("Kurve"), items ({ "Linear", "S-Kurve", "Schnell", "Langsam" }),
        [this, params]
        {
            const auto fc = read<FadeCurve> ([params] (const Cue& c) { return (c.*params).fade.curve; });
            return fc == FadeCurve::Linear ? 0 : fc == FadeCurve::SCurve ? 1 : fc == FadeCurve::Sharp ? 2 : fc == FadeCurve::Slow ? 3 : 0;
        },
        [this, params] (int i)
        {
            const FadeCurve fc = i == 0 ? FadeCurve::Linear : i == 1 ? FadeCurve::SCurve : i == 2 ? FadeCurve::Sharp : FadeCurve::Slow;
            write (tr ("Kurve ändern"), [params, fc] (Cue& c) { (c.*params).fade.curve = fc; }, nullptr);
        }));
    p.add (std::make_unique<TextProp> (tr ("Nachrichten/s"),
        [this, params] { return juce::String (read<double> ([params] (const Cue& c) { return (c.*params).fade.rate; }), 0); },
        [this, params] (const juce::String& t)
        {
            if (! t.trim().containsOnly ("0123456789") || t.trim().isEmpty()) return false;
            const double v = juce::jlimit (1.0, 200.0, t.getDoubleValue());
            write (tr ("Senderate ändern"), [params, v] (Cue& c) { (c.*params).fade.rate = v; }, nullptr);
            return true;
        }));
}

void Inspector::buildNetwork (PropPage& p)
{
    juce::StringArray names;
    {
        app::ShowController::Guard g (controller.modelLock());
        for (auto& n : controller.workspace().settings.networkPatches)
            names.add (juce::String::fromUTF8 (n.name.c_str()) + "  (" + juce::String::fromUTF8 (n.host.c_str()) + ":" + juce::String (n.port) + ")");
    }
    p.add (std::make_unique<ChoiceProp> (tr ("Ziel"), names,
        [this]
        {
            app::ShowController::Guard g (controller.modelLock());
            const Cue* c = controller.workspace().find (cueId);
            auto& ns = controller.workspace().settings.networkPatches;
            for (int i = 0; i < (int) ns.size(); ++i) if (c != nullptr && ns[(size_t) i].id == c->network.patch) return i;
            return -1;
        },
        [this] (int i)
        {
            std::string id;
            { app::ShowController::Guard g (controller.modelLock()); id = controller.workspace().settings.networkPatches[(size_t) i].id; }
            write (tr ("Ziel ändern"), [id] (Cue& c) { c.network.patch = id; }, nullptr);
        }));
    // Pult-Familie des gewählten Ziels (Avantis, dLive, SQ, M32, Yamaha): bestimmt Kanalarten, Kanalzahlen und Wertebereiche
    auto consoleOf = [this]
    {
        const auto id = read<juce::String> ([] (const Cue& c) { return juce::String::fromUTF8 (c.network.patch.c_str()); }).toStdString();
        app::ShowController::Guard g (controller.modelLock());
        for (auto& n : controller.workspace().settings.networkPatches)
            if (n.id == id) return avantisConsoleFromInt (n.console);
        return AvantisConsole::Avantis;
    };
    // Kurzeingabe für die Show-Verbindung: nur die Szenennummer
    p.add (std::make_unique<TextProp> (tr ("Pult-Szene"),
        [this, consoleOf]
        {
            const auto m = read<juce::String> ([] (const Cue& c) { return juce::String::fromUTF8 (c.network.message.c_str()); });
            const int scene = m.startsWith ("/scene ") ? parseAvantisScene (m.toStdString(), consoleOf()) : 0;
            return scene > 0 ? juce::String (scene) : juce::String();
        },
        [this, consoleOf] (const juce::String& t)
        {
            const int scene = parseAvantisScene (t.trim().toStdString(), consoleOf());
            if (scene == 0) return false;
            const auto text = "/scene " + std::to_string (scene);
            write (tr ("Nachricht ändern"), [text] (Cue& c) { c.network.message = text; }, nullptr);
            return true;
        }));
    // Kurzeingabe für einen Avantis-Kanal: Kanalart, Nummer und Aktion (Mute an/aus oder Pegel) getrennt wählen
    {
        struct State { AvantisKind kind = AvantisKind::Input; int number = 1; int action = 0; double db = 0.0; bool off = false; }; // action: 0 stumm, 1 frei, 2 Pegel
        auto current = [this, consoleOf]
        {
            const auto text = read<juce::String> ([] (const Cue& c) { return juce::String::fromUTF8 (c.network.message.c_str()); }).toStdString();
            const auto console = consoleOf();
            State s;
            s.kind = avantisKinds (console).front().kind;
            if (const auto m = parseAvantisMute (text, console)) { s.kind = m->kind; s.number = m->number; s.action = m->on ? 0 : 1; }
            else if (const auto f = parseAvantisFader (text, console)) { s.kind = f->kind; s.number = f->number; s.action = 2; s.db = f->db; s.off = f->off; }
            else return std::pair<State, bool> { s, false };
            return std::pair<State, bool> { s, true };
        };
        auto store = [this, consoleOf] (const State& s)
        {
            const auto console = consoleOf();
            const auto text = s.action == 2 ? avantisFaderText ({ s.kind, s.number, s.db, s.off }, console)
                                            : avantisMuteText ({ s.kind, s.number, s.action == 0 }, console);
            write (tr ("Nachricht ändern"), [text] (Cue& c) { c.network.message = text; }, nullptr);
        };
        juce::StringArray kinds;
        for (auto& k : avantisKinds (consoleOf())) kinds.add (juce::String::fromUTF8 (k.label));
        p.add (std::make_unique<ChoiceProp> (tr ("Pult-Kanal: Art"), kinds,
            [current, consoleOf]
            {
                const auto c = current();
                if (! c.second) return -1;
                const auto& tab = avantisKinds (consoleOf());
                for (size_t i = 0; i < tab.size(); ++i) if (tab[i].kind == c.first.kind) return (int) i;
                return -1;
            },
            [current, store, consoleOf] (int idx)
            {
                auto s = current().first;
                const auto console = consoleOf();
                const auto& tab = avantisKinds (console);
                if (idx < 0 || idx >= (int) tab.size()) return;
                s.kind = tab[(size_t) idx].kind;
                s.number = std::min (s.number, avantisKindInfo (s.kind, console).count);
                store (s);
            }));
        p.add (std::make_unique<TextProp> (tr ("Pult-Kanal: Nummer"),
            [current] { const auto c = current(); return c.second ? juce::String (c.first.number) : juce::String(); },
            [current, store, consoleOf] (const juce::String& t)
            {
                auto s = current().first;
                const int n = t.trim().getIntValue();
                if (! t.trim().containsOnly ("0123456789") || n < 1 || n > avantisKindInfo (s.kind, consoleOf()).count) return false;
                s.number = n;
                store (s);
                return true;
            }));
        p.add (std::make_unique<ChoiceProp> (tr ("Pult-Kanal: Aktion"),
            juce::StringArray { tr ("Stumm schalten (Mute an)"), tr ("Freigeben (Mute aus)"), tr ("Pegel setzen (dB)") },
            [current] { const auto c = current(); return c.second ? c.first.action : -1; },
            [current, store] (int idx)
            {
                auto s = current().first;
                s.action = idx;
                store (s);
            }));
        p.add (std::make_unique<TextProp> (tr ("Pult-Kanal: Pegel in dB"),
            [current]
            {
                const auto c = current();
                if (! c.second || c.first.action != 2) return juce::String();
                return c.first.off ? juce::String ("-inf") : juce::String (c.first.db, 1);
            },
            [current, store, consoleOf] (const juce::String& t)
            {
                auto s = current().first;
                const auto f = parseAvantisFader ("/fader 1 " + t.trim().toStdString(), consoleOf());
                if (! f) return false; // gültig: Avantis/dLive −54 bis 10, SQ −60 bis 10, oder -inf
                s.action = 2;
                s.db = f->db;
                s.off = f->off;
                store (s);
                return true;
            }));
    }
    // Kurzeingaben für Send-Pegel, Panorama und Softkey: der Text hinter dem Befehlswort, z. B. „5 aux 2 -10“ für „/send eingang 5 aux 2 -10“
    {
        auto shortProp = [this, consoleOf, &p] (const char* caption, const char* command, const char* prefixInMessage, const char* insertPrefix)
        {
            const std::string cmd = command, readPrefix = prefixInMessage, insert = insertPrefix;
            p.add (std::make_unique<TextProp> (tr (caption),
                [this, readPrefix] 
                {
                    const auto m = read<juce::String> ([] (const Cue& c) { return juce::String::fromUTF8 (c.network.message.c_str()); });
                    return m.startsWith (juce::String (readPrefix)) ? m.substring ((int) readPrefix.size()) : juce::String();
                },
                [this, consoleOf, cmd, insert] (const juce::String& t)
                {
                    const auto text = cmd + " " + insert + t.trim().toStdString();
                    const auto console = consoleOf();
                    const bool ok = cmd == "/send" ? parseAvantisSend (text, console).has_value()
                                  : cmd == "/pan"  ? parseAvantisPan (text, console).has_value()
                                                   : parseAvantisSoftkey (text, console) > 0;
                    if (! ok) return false;
                    write (tr ("Nachricht ändern"), [text] (Cue& c) { c.network.message = text; }, nullptr);
                    return true;
                }));
        };
        shortProp ("Pult-Send (Eingang an Aux/FX)", "/send", "/send eingang ", "eingang ");
        shortProp ("Pult-Panorama (SQ, M32, Yamaha)", "/pan", "/pan ", "");
        shortProp ("Pult-Softkey (nur SQ)", "/softkey", "/softkey ", "");
        auto hint = std::make_unique<juce::Label> (juce::String(),
            tr ("Send: z. B.  5 aux 2 -10  (Eingang 5 an Aux 2 mit −10 dB; auch fxsend, staux, stfxsend; M32: bus, DM7: mix).  Panorama: z. B.  eingang 5 -30  (−100 links … 0 Mitte … 100 rechts).  Softkey (nur SQ): 1 bis 16."));
        hint->setColour (juce::Label::textColourId, colours::textDim);
        hint->setMinimumHorizontalScale (1.0f);
        p.add (std::make_unique<CustomProp> (juce::String(), std::move (hint), 56));
    }
    p.add (std::make_unique<TextProp> (tr ("Nachricht"),
        [this] { return read<juce::String> ([] (const Cue& c) { return juce::String::fromUTF8 (c.network.message.c_str()); }); },
        [this] (const juce::String& t) { const auto m = t.trim().toStdString(); write (tr ("Nachricht ändern"), [m] (Cue& c) { c.network.message = m; }, nullptr); return true; }));
    // Befehle für ein anderes AVC Studio oder QLab (gleiches OSC-Wörterbuch)
    p.add (std::make_unique<ChoiceProp> (tr ("Befehl einsetzen"),
        items ({ "GO", "Alles stoppen", "STOP (ausblenden)", "Alles pausieren", "Alles fortsetzen", "Cue starten", "Cue stoppen",
                 "Cue pausieren", "Cue laden", "Playhead auf Cue", "Cue zurücksetzen" }),
        [] { return -1; },
        [this] (int i)
        {
            static const char* msgs[] = { "/go", "/hardStop", "/panic", "/pause", "/resume", "/cue/1/start", "/cue/1/stop",
                                          "/cue/1/pause", "/cue/1/load", "/playhead/1", "/cue/1/reset" };
            const std::string m = msgs[juce::jlimit (0, 10, i)];
            write (tr ("Nachricht ändern"), [m] (Cue& c) { c.network.message = m; }, nullptr);
        }));
    auto hint = std::make_unique<juce::Label> (juce::String(),
        tr ("OSC: Adresse und Argumente, z. B.  /cue/5/start   oder   /pult/fader 1 #v   (#v = Fade-Wert, sonst angehängt)"));
    hint->setColour (juce::Label::textColourId, colours::textDim);
    p.add (std::make_unique<CustomProp> (juce::String(), std::move (hint), 24));
    p.columnBreak();
    addValueFade (p, &Cue::network, -1.0e6, 1.0e6, false);
}

void Inspector::buildMidi (PropPage& p)
{
    p.add (std::make_unique<ChoiceProp> (tr ("Art"), items ({ "Note an", "Note aus", "Controller (CC)", "Programmwechsel", "Pitch Bend", "MIDI Show Control", "SysEx" }),
        [this] { return (int) read<MidiKind> ([] (const Cue& c) { return c.midi.kind; }); },
        [this] (int i) { write (tr ("MIDI-Art ändern"), [i] (Cue& c) { c.midi.kind = (MidiKind) i; }, nullptr); }));
    auto intProp = [this, &p] (const char* label, int MidiParams::*field, int lo, int hi)
    {
        p.add (std::make_unique<TextProp> (tr (label),
            [this, field] { return juce::String (read<int> ([field] (const Cue& c) { return c.midi.*field; })); },
            [this, field, lo, hi, label] (const juce::String& t)
            {
                if (! t.trim().containsOnly ("0123456789") || t.trim().isEmpty()) return false;
                const int v = juce::jlimit (lo, hi, t.getIntValue());
                write (tr (label), [field, v] (Cue& c) { c.midi.*field = v; }, nullptr);
                return true;
            }));
    };
    intProp ("Kanal", &MidiParams::channel, 1, 16);
    intProp ("Note / CC / Programm", &MidiParams::data1, 0, 16383);
    intProp ("Velocity / Wert", &MidiParams::data2, 0, 127);
    p.columnBreak();
    intProp ("MSC-Gerät", &MidiParams::mscDevice, 0, 127);
    intProp ("MSC-Format", &MidiParams::mscCommandFormat, 0, 127);
    intProp ("MSC-Befehl", &MidiParams::mscCommand, 0, 127);
    auto strProp = [this, &p] (const char* label, std::string MidiParams::*field)
    {
        p.add (std::make_unique<TextProp> (tr (label),
            [this, field] { return read<juce::String> ([field] (const Cue& c) { return juce::String::fromUTF8 ((c.midi.*field).c_str()); }); },
            [this, field, label] (const juce::String& t) { const auto v = t.trim().toStdString(); write (tr (label), [field, v] (Cue& c) { c.midi.*field = v; }, nullptr); return true; }));
    };
    strProp ("MSC-Cue", &MidiParams::mscCue);
    strProp ("MSC-Liste", &MidiParams::mscList);
    strProp ("SysEx (Hex)", &MidiParams::sysex);
    p.columnBreak();
    addValueFade (p, &Cue::midi, 0.0, 16383.0, true);
    auto hint = std::make_unique<juce::Label> (juce::String(), tr ("Fade nur für Controller (0–127) und Pitch Bend (0–16383)"));
    hint->setColour (juce::Label::textColourId, colours::textDim);
    p.add (std::make_unique<CustomProp> (juce::String(), std::move (hint), 24));
}

void Inspector::buildTimecode (PropPage& p)
{
    p.add (std::make_unique<ChoiceProp> (tr ("Format"), items ({ "24 fps", "25 fps", "29,97 Drop-Frame", "30 fps" }),
        [this] { return (int) read<TimecodeFormat> ([] (const Cue& c) { return c.timecode.format; }); },
        [this] (int i) { write (tr ("Format ändern"), [i] (Cue& c) { c.timecode.format = (TimecodeFormat) i; }, nullptr); }));
    p.add (std::make_unique<TextProp> (tr ("Start-Timecode"),
        [this] { return read<juce::String> ([] (const Cue& c) { return app::Timecode::fromSeconds (c.timecode.startTime, c.timecode.format).toString(); }); },
        [this] (const juce::String& t)
        {
            juce::StringArray parts;
            parts.addTokens (t.trim(), ":", "");
            if (parts.size() != 4) return false;
            const auto f = read<TimecodeFormat> ([] (const Cue& c) { return c.timecode.format; });
            const double v = app::Timecode { parts[0].getIntValue(), parts[1].getIntValue(), parts[2].getIntValue(), parts[3].getIntValue() }.toSeconds (f);
            write (tr ("Start-Timecode ändern"), [v] (Cue& c) { c.timecode.startTime = v; }, nullptr);
            return true;
        }));
    p.add (std::make_unique<TextProp> (tr ("Dauer"),
        [this] { return formatTime (read<double> ([] (const Cue& c) { return c.timecode.duration; })); },
        [this] (const juce::String& t) { double v; if (! parseTime (t, v) || v <= 0) return false; write (tr ("Dauer ändern"), [v] (Cue& c) { c.timecode.duration = v; }, nullptr); return true; }))->withReset (tr ("∞"), juce::String::fromUTF8 ("∞"), tr ("Zurück auf endlos (∞)"));
    p.add (std::make_unique<ChoiceProp> (tr ("Ausgabe"), items ({ "MIDI Time Code (MTC)", "Linear Timecode (LTC, Audio)" }),
        [this] { return (int) read<TimecodeOutput> ([] (const Cue& c) { return c.timecode.output; }); },
        [this] (int i) { write (tr ("Ausgabe ändern"), [i] (Cue& c) { c.timecode.output = (TimecodeOutput) i; }, nullptr); }));
    addPatchProp (p, [] (Cue& c) -> std::string& { return c.timecode.patch; });
    p.add (std::make_unique<TextProp> (tr ("LTC-Ausgang"),
        [this] { return juce::String (read<int> ([] (const Cue& c) { return c.timecode.channel; }) + 1); },
        [this] (const juce::String& t)
        {
            if (t.trim().isEmpty() || ! t.trim().containsOnly ("0123456789") || t.getIntValue() < 1) return false;
            const int ch = std::min (t.getIntValue(), 64) - 1;
            write (tr ("LTC-Ausgang ändern"), [ch] (Cue& c) { c.timecode.channel = ch; }, nullptr);
            return true;
        }));
    p.add (std::make_unique<TextProp> (tr ("LTC-Pegel (dB)"),
        [this] { return juce::String (read<double> ([] (const Cue& c) { return c.timecode.levelDb; }), 1); },
        [this] (const juce::String& t)
        {
            if (! t.trim().containsOnly ("-+0123456789.,") || t.trim().isEmpty()) return false;
            const double v = juce::jlimit (-60.0, 0.0, t.replaceCharacter (',', '.').getDoubleValue());
            write (tr ("LTC-Pegel ändern"), [v] (Cue& c) { c.timecode.levelDb = v; }, nullptr);
            return true;
        }));
    auto hint = std::make_unique<juce::Label> (juce::String(), tr ("MTC geht an den MIDI-Ausgang aus den Einstellungen, LTC an den gewählten Ausgang des Audio-Patches."));
    hint->setColour (juce::Label::textColourId, colours::textDim);
    p.add (std::make_unique<CustomProp> (juce::String(), std::move (hint), 24));
}

void Inspector::buildScript (PropPage& p)
{
    auto code = std::make_unique<TextProp> (tr ("Script"),
        [this] { return read<juce::String> ([] (const Cue& c) { return juce::String::fromUTF8 (c.script.code.c_str()); }); },
        [this] (const juce::String& t) { const auto s = t.toStdString(); write (tr ("Script ändern"), [s] (Cue& c) { c.script.code = s; }, nullptr); return true; }, true);
    code->editor.setFont (monoFont (14.0f));
    p.add (std::move (code));
    auto hint = std::make_unique<juce::Label> (juce::String(),
        tr ("JavaScript. Verfügbar: avc.go(), avc.start(\"5\"), avc.stop(\"5\"), avc.pause(\"5\"), avc.panic(), avc.stopAll(),\n"
            "avc.isRunning(\"5\"), avc.osc(\"Ziel\", \"/adresse 1\"), avc.log(\"Text\")"));
    hint->setColour (juce::Label::textColourId, colours::textDim);
    p.add (std::make_unique<CustomProp> (juce::String(), std::move (hint), 44));
}

void Inspector::buildAudio ()
{
    auto& io = *addPage (tr ("Datei & Pegel"), 1);
    auto file = std::make_unique<FileChooserRow> (*this, false);
    auto* fileRaw = file.get();
    io.add (std::make_unique<CustomProp> (tr ("Datei"), std::move (file), 28, [fileRaw] { fileRaw->reload(); }));
    auto info = std::make_unique<juce::Label>();
    auto* infoRaw = info.get();
    io.add (std::make_unique<CustomProp> (tr ("Format"), std::move (info), 24, [this, infoRaw]
    {
        infoRaw->setText (read<juce::String> ([] (const Cue& c)
        {
            if (c.audio.fileChannels == 0) return juce::String::fromUTF8 ("–");
            return juce::String (c.audio.fileChannels) + tr (" Kanäle, ") + juce::String (c.audio.fileSampleRate, 0) + " Hz, "
                   + formatTime (c.audio.timing.fileDuration);
        }), juce::dontSendNotification);
    }));
    auto patchNames = [this]
    {
        juce::StringArray n;
        app::ShowController::Guard g (controller.modelLock());
        for (auto& pa : controller.workspace().settings.patches) n.add (juce::String::fromUTF8 (pa.name.c_str()));
        return n;
    };
    io.add (std::make_unique<ChoiceProp> (tr ("Audio-Patch"), patchNames(),
        [this]
        {
            app::ShowController::Guard g (controller.modelLock());
            const Cue* c = controller.workspace().find (cueId);
            auto& ps = controller.workspace().settings.patches;
            for (int i = 0; i < (int) ps.size(); ++i) if (c != nullptr && ps[(size_t) i].id == c->audio.patch) return i;
            return -1;
        },
        [this] (int i)
        {
            std::string id;
            { app::ShowController::Guard g (controller.modelLock()); id = controller.workspace().settings.patches[(size_t) i].id; }
            write (tr ("Patch ändern"), [id] (Cue& c) { c.audio.patch = id; }, nullptr);
        }));
    auto matrix = std::make_unique<LevelsMatrix> (*this, false);
    auto* m = matrix.get();
    io.add (std::make_unique<CustomProp> (tr ("Pegel"), std::move (matrix), m->preferredHeight(), [m] { m->reload(); }));
    io.add (std::make_unique<TextProp> (tr ("Trim (dB)"),
        [this] { return formatDb (read<double> ([] (const Cue& c) { return c.audio.trimDb; })); },
        [this] (const juce::String& t) { double v; if (! parseDb (t, v) || ! std::isfinite (v)) return false; write (tr ("Trim ändern"), [v] (Cue& c) { c.audio.trimDb = v; }, nullptr); return true; }));

    buildTiming (*addPage (tr ("Zeit & Loops"), 2), false);
    buildObjects (*addPage (tr ("Objekt-Audio"), 2));
    auto& fxPage = *addPage (tr ("Effekte"), 1);
    auto fx = std::make_unique<EffectsEditor> (controller,
        [this] { return read<std::vector<EffectSlot>> ([] (const Cue& c) { return c.audio.effects; }); },
        [this] (const std::vector<EffectSlot>& s, const juce::String& label) { write (label, [s] (Cue& c) { c.audio.effects = s; }, nullptr, false); },
        cueId);
    auto* fxRaw = fx.get();
    fxPage.add (std::make_unique<CustomProp> (tr ("Cue-Effekte"), std::move (fx), 230, [fxRaw] { fxRaw->reload(); }));
}

void Inspector::buildObjects (PropPage& p)
{
    p.add (std::make_unique<BoolProp> (tr ("Objekt-Audio"), tr ("Pegel aus Positionen im Raum statt Matrix"),
        [this] { return read<bool> ([] (const Cue& c) { return c.audio.objectAudio; }); },
        [this] (bool b)
        {
            write (tr ("Objekt-Audio"), [b] (Cue& c)
            {
                c.audio.objectAudio = b;
                if (b && c.audio.objects.empty()) c.audio.objects = defaultObjects (std::max (1, c.audio.fileChannels));
            }, nullptr);
        }));
    p.add (std::make_unique<TextProp> (tr ("Breite (0…1)"),
        [this] { return num (read<double> ([] (const Cue& c) { return c.audio.objectSpread; }), 2); },
        [this] (const juce::String& t)
        {
            double v;
            if (! parseNumber (t, v)) return false;
            v = juce::jlimit (0.0, 1.0, v);
            write (tr ("Breite ändern"), [v] (Cue& c) { c.audio.objectSpread = v; }, nullptr);
            return true;
        }));
    // „Regen: 1 2; Wind: 3“ – Name und Dateikanäle je Objekt; Positionen bleiben erhalten
    p.add (std::make_unique<TextProp> (tr ("Objekte"),
        [this]
        {
            return read<juce::String> ([] (const Cue& c)
            {
                const auto objs = c.audio.objects.empty() ? defaultObjects (std::max (1, c.audio.fileChannels)) : c.audio.objects;
                juce::StringArray parts;
                for (auto& o : objs)
                {
                    juce::StringArray ch;
                    for (int k : o.channels) ch.add (juce::String (k + 1));
                    parts.add (juce::String::fromUTF8 (o.name.c_str()) + ": " + ch.joinIntoString (" "));
                }
                return parts.joinIntoString ("; ");
            });
        },
        [this] (const juce::String& t)
        {
            std::vector<AudioObject> parsed;
            for (auto part : juce::StringArray::fromTokens (t, ";", ""))
            {
                part = part.trim();
                if (part.isEmpty()) continue;
                AudioObject o;
                o.name = part.upToFirstOccurrenceOf (":", false, false).trim().toStdString();
                for (auto k : juce::StringArray::fromTokens (part.fromFirstOccurrenceOf (":", false, false), " ,", ""))
                {
                    if (k.isEmpty()) continue;
                    if (! k.containsOnly ("0123456789") || k.getIntValue() < 1) return false;
                    o.channels.push_back (k.getIntValue() - 1);
                }
                if (o.channels.empty() || (int) parsed.size() >= kMaxAudioObjects) return false;
                parsed.push_back (o);
            }
            if (parsed.empty()) return false;
            write (tr ("Objekte ändern"), [parsed] (Cue& c) mutable
            {
                const auto old = c.audio.objects.empty() ? defaultObjects (std::max (1, c.audio.fileChannels)) : c.audio.objects;
                for (size_t k = 0; k < parsed.size(); ++k)
                    if (k < old.size()) { parsed[k].x = old[k].x; parsed[k].y = old[k].y; }
                    else { parsed[k].x = 0.0; parsed[k].y = 0.0; }
                c.audio.objects = parsed;
            }, nullptr);
            return true;
        }));
    auto hint = std::make_unique<juce::Label> (juce::String(), tr ("Objekte im Raum ziehen. Lautsprecherpositionen stehen im Audio-Patch (Einstellungen). Fade-Cues können Positionen überblenden."));
    hint->setColour (juce::Label::textColourId, colours::textDim);
    hint->setMinimumHorizontalScale (1.0f);
    p.add (std::make_unique<CustomProp> (juce::String(), std::move (hint), 40));
    p.columnBreak();
    auto room = std::make_unique<RoomView> (*this);
    auto* rv = room.get();
    p.add (std::make_unique<CustomProp> (juce::String(), std::move (room), 300, [rv] { rv->reload(); }));
}

void Inspector::buildVideo (bool camera)
{
    auto& io = *addPage (camera ? tr ("Kamera & Ausgabe") : tr ("Datei & Ausgabe"), 1);
    if (camera)
        buildCameraSource (io);
    else
    {
    auto file = std::make_unique<FileChooserRow> (*this, true);
    auto* fileRaw = file.get();
    io.add (std::make_unique<CustomProp> (tr ("Datei"), std::move (file), 28, [fileRaw] { fileRaw->reload(); }));
    auto info = std::make_unique<juce::Label>();
    auto* infoRaw = info.get();
    io.add (std::make_unique<CustomProp> (tr ("Format"), std::move (info), 24, [this, infoRaw]
    {
        infoRaw->setText (read<juce::String> ([] (const Cue& c)
        {
            if (c.video.videoWidth == 0) return juce::String::fromUTF8 ("–");
            return juce::String (c.video.videoWidth) + " x " + juce::String (c.video.videoHeight)
                   + (c.video.isStill ? tr (", Standbild") : ", " + formatTime (c.video.timing.fileDuration));
        }), juce::dontSendNotification);
    }));
    }
    juce::StringArray stageNames, patchNames;
    {
        app::ShowController::Guard g (controller.modelLock());
        for (auto& s : controller.workspace().settings.stages) stageNames.add (juce::String::fromUTF8 (s.name.c_str()));
        patchNames.add (tr ("– kein Ton –"));
        for (auto& pa : controller.workspace().settings.patches) patchNames.add (juce::String::fromUTF8 (pa.name.c_str()));
    }
    io.add (std::make_unique<ChoiceProp> (tr ("Stage"), stageNames,
        [this]
        {
            app::ShowController::Guard g (controller.modelLock());
            const Cue* c = controller.workspace().find (cueId);
            auto& ss = controller.workspace().settings.stages;
            for (int i = 0; i < (int) ss.size(); ++i) if (c != nullptr && ss[(size_t) i].id == c->video.stage) return i;
            return 0;
        },
        [this] (int i)
        {
            std::string id;
            { app::ShowController::Guard g (controller.modelLock()); id = controller.workspace().settings.stages[(size_t) i].id; }
            write (tr ("Stage ändern"), [id] (Cue& c) { c.video.stage = id; }, nullptr);
        }));
    if (! camera)
    {
    io.add (std::make_unique<ChoiceProp> (tr ("Ton über Patch"), patchNames,
        [this]
        {
            app::ShowController::Guard g (controller.modelLock());
            const Cue* c = controller.workspace().find (cueId);
            auto& ps = controller.workspace().settings.patches;
            for (int i = 0; i < (int) ps.size(); ++i) if (c != nullptr && ps[(size_t) i].id == c->video.patch) return i + 1;
            return 0;
        },
        [this] (int i)
        {
            std::string id;
            if (i > 0) { app::ShowController::Guard g (controller.modelLock()); id = controller.workspace().settings.patches[(size_t) i - 1].id; }
            write (tr ("Patch ändern"), [id] (Cue& c) { c.video.patch = id; }, nullptr);
        }));
    auto matrix = std::make_unique<LevelsMatrix> (*this, true);
    auto* m = matrix.get();
    io.add (std::make_unique<CustomProp> (tr ("Tonpegel"), std::move (matrix), m->preferredHeight(), [m] { m->reload(); }));
    }

    buildGeometry (*addPage (tr ("Geometrie")), false);
    if (! camera)
        buildTiming (*addPage (tr ("Zeit & Loops")), true);
    auto& fx = *addPage (tr ("Effekte"));
    auto fxNum = [this, &fx] (const char* label, double VideoEffects::*field, double lo, double hi)
    {
        fx.add (std::make_unique<TextProp> (tr (label),
            [this, field] { return num (read<double> ([field] (const Cue& c) { return c.video.effects.*field; }), 2); },
            [this, field, lo, hi, label] (const juce::String& t)
            {
                double v;
                if (! parseNumber (t, v)) return false;
                v = juce::jlimit (lo, hi, v);
                write (tr (label), [field, v] (Cue& c) { c.video.effects.*field = v; }, nullptr);
                return true;
            }));
    };
    fxNum ("Helligkeit (−1…1)", &VideoEffects::brightness, -1.0, 1.0);
    fxNum ("Kontrast (0…2)", &VideoEffects::contrast, 0.0, 2.0);
    fxNum ("Sättigung (0…2)", &VideoEffects::saturation, 0.0, 2.0);
    fxNum ("Gamma", &VideoEffects::gamma, 0.2, 5.0);
    fx.columnBreak();
    fxNum ("Weichzeichner (0…1)", &VideoEffects::blur, 0.0, 1.0);
    fxNum ("Mosaik (0…1)", &VideoEffects::mosaic, 0.0, 1.0);
    fxNum ("Vignette (0…1)", &VideoEffects::vignette, 0.0, 1.0);
    fx.add (std::make_unique<BoolProp> (tr ("Chroma-Key"), tr ("Key-Farbe transparent machen"),
        [this] { return read<bool> ([] (const Cue& c) { return c.video.effects.chromaKey; }); },
        [this] (bool b) { write (tr ("Chroma-Key"), [b] (Cue& c) { c.video.effects.chromaKey = b; }, nullptr); }));
    fx.add (std::make_unique<TextProp> (tr ("Key-Farbe (#RRGGBB)"),
        [this] { return colourHex (read<Color> ([] (const Cue& c) { return c.video.effects.keyColor; })).substring (0, 7); },
        [this] (const juce::String& t) { Color c2; if (! parseHex (t, c2)) return false; c2.a = 255; write (tr ("Key-Farbe"), [c2] (Cue& c) { c.video.effects.keyColor = c2; }, nullptr); return true; }));
    fxNum ("Key-Toleranz (0…1)", &VideoEffects::keyTolerance, 0.0, 1.0);
    fxNum ("Key-Weichheit (0…1)", &VideoEffects::keySoftness, 0.0, 1.0);
    fx.columnBreak();
    fx.add (std::make_unique<BoolProp> (tr ("Invertieren"), juce::String(),
        [this] { return read<bool> ([] (const Cue& c) { return c.video.effects.invert; }); },
        [this] (bool b) { write (tr ("Invertieren"), [b] (Cue& c) { c.video.effects.invert = b; }, nullptr); }));
    fx.add (std::make_unique<TextProp> (tr ("Einfärben (#RRGGBB)"),
        [this] { return colourHex (read<Color> ([] (const Cue& c) { return c.video.effects.tint; })).substring (0, 7); },
        [this] (const juce::String& t) { Color c2; if (! parseHex (t, c2)) return false; c2.a = 255; write (tr ("Einfärben"), [c2] (Cue& c) { c.video.effects.tint = c2; }, nullptr); return true; }));
    auto reset = std::make_unique<juce::TextButton> (tr ("Effekte zurücksetzen"));
    reset->onClick = [this] { write (tr ("Effekte zurücksetzen"), [] (Cue& c) { c.video.effects = VideoEffects {}; }, nullptr); };
    fx.add (std::make_unique<CustomProp> (juce::String(), std::move (reset)));
}

void Inspector::buildMidiFile (PropPage& p)
{
    auto file = std::make_unique<FileChooserRow> (*this, 2);
    auto* fileRaw = file.get();
    p.add (std::make_unique<CustomProp> (tr ("Datei"), std::move (file), 28, [fileRaw] { fileRaw->reload(); }));
    auto info = std::make_unique<juce::Label>();
    auto* infoRaw = info.get();
    p.add (std::make_unique<CustomProp> (tr ("Länge"), std::move (info), 24, [this, infoRaw]
    {
        infoRaw->setText (formatTime (read<double> ([] (const Cue& c) { return c.midiFile.fileDuration; })), juce::dontSendNotification);
    }));
    p.add (std::make_unique<TextProp> (tr ("Tempo (Faktor)"),
        [this] { return num (read<double> ([] (const Cue& c) { return c.midiFile.rate; }), 3); },
        [this] (const juce::String& t)
        {
            double v;
            if (! parseNumber (t, v) || v <= 0.0) return false;
            v = juce::jlimit (0.03, 33.0, v);
            write (tr ("Tempo ändern"), [v] (Cue& c) { c.midiFile.rate = v; }, nullptr);
            return true;
        }));
    p.add (std::make_unique<TextProp> (tr ("Durchläufe"),
        [this] { const int n = read<int> ([] (const Cue& c) { return c.midiFile.playCount; }); return n < 0 ? juce::String::fromUTF8 ("endlos") : juce::String (n); },
        [this] (const juce::String& t)
        {
            const auto v = t.trim().toLowerCase();
            int n;
            if (v == "endlos" || v == "-1" || v == juce::String::fromUTF8 ("∞")) n = -1;
            else if (v.containsOnly ("0123456789") && v.getIntValue() >= 1) n = v.getIntValue();
            else return false;
            write (tr ("Durchläufe ändern"), [n] (Cue& c) { c.midiFile.playCount = n; }, nullptr);
            return true;
        }))->withReset (tr ("∞"), juce::String::fromUTF8 ("∞"), tr ("Zurück auf endlos (∞)"));
    auto hint = std::make_unique<juce::Label> (juce::String(), tr ("Spielt eine Standard-MIDI-Datei über den MIDI-Ausgang aus den Einstellungen. Beim Stoppen gehen alle Noten aus."));
    hint->setColour (juce::Label::textColourId, colours::textDim);
    hint->setMinimumHorizontalScale (1.0f);
    p.add (std::make_unique<CustomProp> (juce::String(), std::move (hint), 40));
}

void Inspector::buildCameraSource (PropPage& p)
{
    // Geräteliste beim Aufbau der Seite (DirectShow-Abfrage dauert nur Millisekunden)
    const auto devices = media::CameraSource::listDevices();
    juce::StringArray labels;
    for (auto& d : devices) labels.add (juce::String::fromUTF8 (d.label.c_str()));
    p.add (std::make_unique<ChoiceProp> (tr ("Kamera"), labels,
        [this, devices]
        {
            const auto dev = read<std::string> ([] (const Cue& c) { return c.camera.device; });
            for (int i = 0; i < (int) devices.size(); ++i) if (devices[(size_t) i].device == dev) return i;
            return -1;
        },
        [this, devices] (int i)
        {
            const auto dev = devices[(size_t) i].device;
            write (tr ("Kamera ändern"), [dev] (Cue& c) { c.camera.device = dev; }, nullptr);
        }));
    p.add (std::make_unique<TextProp> (tr ("Gerätename"),
        [this] { return juce::String::fromUTF8 (read<std::string> ([] (const Cue& c) { return c.camera.device; }).c_str()); },
        [this] (const juce::String& t)
        {
            const auto dev = t.trim().toStdString();
            write (tr ("Kamera ändern"), [dev] (Cue& c) { c.camera.device = dev; }, nullptr);
            return true;
        }));
    // Webseite als Quelle (Gerätename web:URL); lokale Dateien werden zu file://-Adressen
    p.add (std::make_unique<TextProp> (tr ("Webseite"),
        [this]
        {
            const auto dev = read<std::string> ([] (const Cue& c) { return c.camera.device; });
            return dev.rfind ("web:", 0) == 0 ? juce::String::fromUTF8 (dev.c_str() + 4) : juce::String();
        },
        [this] (const juce::String& t)
        {
            auto url = t.trim().unquoted();
            if (url.isNotEmpty() && juce::File::isAbsolutePath (url))
                url = juce::URL (juce::File (url)).toString (false);
            else if (url.isNotEmpty() && ! url.contains (":"))
                url = "https://" + url;
            const auto dev = url.isEmpty() ? std::string() : "web:" + url.toStdString();
            write (tr ("Webseite ändern"), [dev] (Cue& c) { c.camera.device = dev; }, nullptr);
            return true;
        }));
    auto hint = std::make_unique<juce::Label> (juce::String(), tr ("Live-Bild eines Aufnahmegeräts (Webcam, Capture-Karte), einer NDI-Quelle (ndi:Name), eines Spout-Senders auf diesem Rechner (spout:Name) "
                                                                   "oder einer Webseite (durchsichtiger Hintergrund bleibt durchsichtig; benötigt Edge oder Chrome, "
                                                                   "Ton der Seite läuft über das Standard-Audiogerät von Windows). Läuft, bis der Cue gestoppt wird."));
    hint->setColour (juce::Label::textColourId, colours::textDim);
    hint->setMinimumHorizontalScale (1.0f);
    p.add (std::make_unique<CustomProp> (juce::String(), std::move (hint), 56));
}

void Inspector::buildTiming (PropPage& p, bool video)
{
    auto timingOf = [video] (Cue& c) -> MediaTiming& { return video ? c.video.timing : c.audio.timing; };
    auto ctimingOf = [video] (const Cue& c) -> const MediaTiming& { return video ? c.video.timing : c.audio.timing; };

    if (! video)
    {
        auto wave = std::make_unique<WaveformView> (*this);
        auto* w = wave.get();
        p.add (std::make_unique<CustomProp> (tr ("Wellenform"), std::move (wave), 110, [w] { w->reload(); }))->labelWidth = 90;
        p.columnBreak();
    }
    p.add (std::make_unique<TextProp> (tr ("Startzeit"),
        [this, ctimingOf] { return formatTime (read<double> ([ctimingOf] (const Cue& c) { return ctimingOf (c).startTime; })); },
        [this, timingOf] (const juce::String& t)
        {
            double v;
            if (! parseTime (t, v) || ! std::isfinite (v) || v < 0) return false;
            write (tr ("Startzeit ändern"), [timingOf, v] (Cue& c) { timingOf (c).startTime = v; }, nullptr);
            return true;
        }));
    p.add (std::make_unique<TextProp> (tr ("Endzeit"),
        [this, ctimingOf] { return formatTime (read<double> ([ctimingOf] (const Cue& c) { return ctimingOf (c).effectiveEnd(); })); },
        [this, timingOf] (const juce::String& t)
        {
            double v;
            if (t.trim().isEmpty()) v = -1.0;
            else if (! parseTime (t, v) || ! std::isfinite (v)) return false;
            write (tr ("Endzeit ändern"), [timingOf, v] (Cue& c) { timingOf (c).endTime = v; }, nullptr);
            return true;
        }))->withReset (tr ("Ende"), "", tr ("Zurück auf das Dateiende (Endzeit leeren)"));
    p.add (std::make_unique<TextProp> (tr ("Wiederholungen"),
        [this, ctimingOf] { return countText (read<int> ([ctimingOf] (const Cue& c) { return ctimingOf (c).playCount; })); },
        [this, timingOf] (const juce::String& t)
        {
            int v;
            if (! parseCount (t, v) || v == 0) return false;
            write (tr ("Wiederholungen ändern"), [timingOf, v] (Cue& c) { timingOf (c).playCount = v; }, nullptr);
            return true;
        }))->withReset (tr ("∞"), juce::String::fromUTF8 ("∞"), tr ("Zurück auf endlos (∞)"));
    if (! video)
        p.add (std::make_unique<TextProp> (tr ("Loop-Überblendung"),
            [this, ctimingOf] { return formatTime (read<double> ([ctimingOf] (const Cue& c) { return ctimingOf (c).loopCrossfade; })); },
            [this, timingOf] (const juce::String& t)
            {
                // Überblendzeit am Loop-Punkt (Cue- und Slice-Schleifen); 0 = harter Sprung
                double v;
                if (t.trim().isEmpty()) v = 0.0;
                else if (! parseTime (t, v) || ! std::isfinite (v) || v < 0) return false;
                v = std::min (v, 60.0);
                write (tr ("Loop-Überblendung ändern"), [timingOf, v] (Cue& c) { timingOf (c).loopCrossfade = v; }, nullptr);
                return true;
            }));
    p.add (std::make_unique<TextProp> (tr ("Rate"),
        [this, ctimingOf] { return num (read<double> ([ctimingOf] (const Cue& c) { return ctimingOf (c).rate; }), 3); },
        [this, timingOf] (const juce::String& t)
        {
            double v;
            if (! parseNumber (t, v) || v < 0.03 || v > 33.0) return false;
            write (tr ("Rate ändern"), [timingOf, v] (Cue& c) { timingOf (c).rate = v; }, nullptr);
            return true;
        }));
    p.add (std::make_unique<TextProp> (tr ("Tempo (BPM)"),
        [this, ctimingOf] { const double v = read<double> ([ctimingOf] (const Cue& c) { return ctimingOf (c).bpm; }); return v > 0 ? num (v, 2) : juce::String (tr ("aus")); },
        [this, timingOf] (const juce::String& t)
        {
            double v = 0.0;
            if (t.trim().isNotEmpty() && t.trim() != "aus" && (! parseNumber (t, v) || v < 20.0 || v > 400.0)) return false;
            write (tr ("Tempo ändern"), [timingOf, v] (Cue& c) { timingOf (c).bpm = v; }, nullptr);
            return true;
        }));
    p.add (std::make_unique<TextProp> (tr ("Schläge je Takt"),
        [this, ctimingOf] { return juce::String (read<int> ([ctimingOf] (const Cue& c) { return ctimingOf (c).beatsPerBar; })); },
        [this, timingOf] (const juce::String& t)
        {
            const int v = t.trim().getIntValue();
            if (v < 1 || v > 16) return false;
            write (tr ("Taktart ändern"), [timingOf, v] (Cue& c) { timingOf (c).beatsPerBar = v; }, nullptr);
            return true;
        }));
    p.add (std::make_unique<TextProp> (tr ("Erster Takt"),
        [this, ctimingOf] { return formatTime (read<double> ([ctimingOf] (const Cue& c) { return ctimingOf (c).firstBar; })); },
        [this, timingOf] (const juce::String& t)
        {
            double v;
            if (! parseTime (t, v) || ! std::isfinite (v) || v < 0) return false;
            write (tr ("Ersten Takt ändern"), [timingOf, v] (Cue& c) { timingOf (c).firstBar = v; }, nullptr);
            return true;
        }));
    p.add (std::make_unique<TextProp> (tr ("Cue-Marker"),
        [this]
        {
            app::ShowController::Guard g (controller.modelLock());
            const auto& w = controller.workspace();
            juce::StringArray a;
            if (const Cue* c = w.find (cueId))
                for (auto& m : c->markers)
                {
                    const Cue* t = w.find (m.target);
                    a.add (formatTime (m.time) + " = " + juce::String::fromUTF8 (t == nullptr ? "?" : t->number.empty() ? t->id.c_str() : t->number.c_str()));
                }
            return a.joinIntoString ("; ");
        },
        [this] (const juce::String& text)
        {
            // „Zeit = Cue-Nummer“, getrennt mit Strichpunkt
            juce::StringArray parts;
            parts.addTokens (text, ";", "");
            std::vector<CueMarker> marks;
            {
                app::ShowController::Guard g (controller.modelLock());
                const auto& w = controller.workspace();
                for (auto& s : parts)
                {
                    if (s.trim().isEmpty()) continue;
                    double v;
                    const auto key = s.fromFirstOccurrenceOf ("=", false, false).trim().toStdString();
                    if (! s.contains ("=") || ! parseTime (s.upToFirstOccurrenceOf ("=", false, false), v) || ! std::isfinite (v) || v < 0) return false;
                    const Cue* t = w.find (key);
                    if (t == nullptr) t = w.findByNumber (key);
                    if (t == nullptr || t->id == cueId) return false;
                    marks.push_back ({ v, t->id });
                }
            }
            std::stable_sort (marks.begin(), marks.end(), [] (const CueMarker& a, const CueMarker& b) { return a.time < b.time; });
            write (tr ("Cue-Marker ändern"), [marks] (Cue& c) { c.markers = marks; }, nullptr);
            return true;
        }));
    p.add (std::make_unique<TextProp> (tr ("Slice-Wiederh."),
        [this, ctimingOf]
        {
            return read<juce::String> ([ctimingOf] (const Cue& c)
            {
                const auto& t = ctimingOf (c);
                if (t.sliceMarkers.empty()) return juce::String (tr ("keine Slices (Doppelklick in die Wellenform)"));
                juce::StringArray a;
                for (size_t i = 0; i <= t.sliceMarkers.size(); ++i) a.add (countText (i < t.sliceCounts.size() ? t.sliceCounts[i] : 1));
                return a.joinIntoString (", ");
            });
        },
        [this, timingOf] (const juce::String& text)
        {
            juce::StringArray parts;
            parts.addTokens (text, ",;", "");
            std::vector<int> counts;
            for (auto& s : parts) { int v; if (! parseCount (s, v)) return false; counts.push_back (v); }
            write (tr ("Slices ändern"), [timingOf, counts] (Cue& c)
            {
                auto& t = timingOf (c);
                t.sliceCounts = counts;
                if (counts.size() == 1) t.sliceCounts.assign (t.sliceMarkers.size() + 1, counts.front()); // ein Wert gilt für alle Slices
                t.sliceCounts.resize (t.sliceMarkers.size() + 1, 1);
            }, nullptr);
            return true;
        }))->withReset (tr ("∞"), juce::String::fromUTF8 ("∞"), tr ("Alle Slices auf endlos (∞) setzen"));
    p.add (std::make_unique<TextProp> (tr ("Slice-Marker"),
        [this, ctimingOf]
        {
            return read<juce::String> ([ctimingOf] (const Cue& c)
            {
                juce::StringArray a;
                for (double m : ctimingOf (c).sliceMarkers) a.add (formatTime (m));
                return a.joinIntoString ("; ");
            });
        },
        [this, timingOf] (const juce::String& text)
        {
            juce::StringArray parts;
            parts.addTokens (text, ";", "");
            std::vector<double> marks;
            for (auto& s : parts) { if (s.trim().isEmpty()) continue; double v; if (! parseTime (s, v) || ! std::isfinite (v)) return false; marks.push_back (v); }
            std::sort (marks.begin(), marks.end());
            write (tr ("Slices ändern"), [timingOf, marks] (Cue& c)
            {
                auto& t = timingOf (c);
                t.sliceMarkers = marks;
                t.sliceCounts.resize (marks.size() + 1, 1);
            }, nullptr);
            return true;
        }));
    if (! video)
        p.add (std::make_unique<BoolProp> (tr ("Tonhöhe"), tr ("bei Rate ≠ 1 erhalten (Time-Stretch)"),
            [this] { return read<bool> ([] (const Cue& c) { return c.audio.preservePitch; }); },
            [this] (bool b) { write (tr ("Tonhöhe erhalten"), [b] (Cue& c) { c.audio.preservePitch = b; }, nullptr); }));
    if (video)
    {
        p.add (std::make_unique<BoolProp> (tr ("Am Ende"), tr ("Letztes Bild halten"),
            [this] { return read<bool> ([] (const Cue& c) { return c.video.holdAtEnd; }); },
            [this] (bool b) { write (tr ("Am Ende halten"), [b] (Cue& c) { c.video.holdAtEnd = b; }, nullptr); }));
        p.add (std::make_unique<TextProp> (tr ("Standbild-Dauer"),
            [this] { return formatTime (read<double> ([] (const Cue& c) { return c.video.imageDuration; })); },
            [this] (const juce::String& t)
            {
                double v;
                if (! parseTime (t, v) || v <= 0) return false;
                write (tr ("Standbild-Dauer ändern"), [v] (Cue& c) { c.video.imageDuration = v; }, nullptr);
                return true;
            }))->withReset (tr ("∞"), juce::String::fromUTF8 ("∞"), tr ("Zurück auf endlos (∞)"));
    }
    buildFadeInOut (p);
    auto validation = std::make_unique<juce::Label>();
    auto* vl = validation.get();
    vl->setColour (juce::Label::textColourId, colours::broken);
    p.add (std::make_unique<CustomProp> (juce::String(), std::move (validation), 24, [this, vl, ctimingOf]
    {
        vl->setText (juce::String::fromUTF8 (read<std::string> ([ctimingOf] (const Cue& c) { return ctimingOf (c).validate(); }).c_str()), juce::dontSendNotification);
    }));
}

void Inspector::buildGeometry (PropPage& p, bool text)
{
    auto geo = [text] (Cue& c) -> Geometry& { return text ? c.text.geometry : c.video.geometry; };
    auto cgeo = [text] (const Cue& c) -> const Geometry& { return text ? c.text.geometry : c.video.geometry; };
    if (! text)
        p.add (std::make_unique<ChoiceProp> (tr ("Füllmodus"), items ({ "Einpassen", "Ausfüllen", "Strecken", "Frei (eigene Geometrie)" }),
            [this] { return (int) read<FillMode> ([] (const Cue& c) { return c.video.geometry.fill; }); },
            [this] (int i) { write (tr ("Füllmodus ändern"), [i] (Cue& c) { c.video.geometry.fill = (FillMode) i; }, nullptr); }));

    auto numProp = [&] (const char* label, double Geometry::*field, int decimals)
    {
        p.add (std::make_unique<TextProp> (tr (label),
            [this, cgeo, field, decimals] { return num (read<double> ([cgeo, field] (const Cue& c) { return cgeo (c).*field; }), decimals); },
            [this, geo, field, label] (const juce::String& t)
            {
                double v;
                if (! parseNumber (t, v)) return false;
                write (tr (label) + tr (" ändern"), [geo, field, v] (Cue& c)
                {
                    auto& g = geo (c);
                    g.*field = v;
                    if (g.lockAspect && field == &Geometry::scaleX) g.scaleY = v;
                    if (g.lockAspect && field == &Geometry::scaleY) g.scaleX = v;
                }, nullptr);
                return true;
            }));
    };
    numProp ("Position X", &Geometry::translateX, 1);
    numProp ("Position Y", &Geometry::translateY, 1);
    numProp ("Skalierung X", &Geometry::scaleX, 3);
    numProp ("Skalierung Y", &Geometry::scaleY, 3);
    p.add (std::make_unique<BoolProp> (tr ("Seitenverhältnis"), tr ("gekoppelt"),
        [this, cgeo] { return read<bool> ([cgeo] (const Cue& c) { return cgeo (c).lockAspect; }); },
        [this, geo] (bool b) { write (tr ("Seitenverhältnis"), [geo, b] (Cue& c) { geo (c).lockAspect = b; }, nullptr); }));
    numProp ("Rotation Z", &Geometry::rotateZ, 1);
    numProp ("Rotation X", &Geometry::rotateX, 1);
    numProp ("Rotation Y", &Geometry::rotateY, 1);
    p.columnBreak();
    numProp ("Anker X", &Geometry::anchorX, 1);
    numProp ("Anker Y", &Geometry::anchorY, 1);
    numProp ("Beschnitt links", &Geometry::cropLeft, 0);
    numProp ("Beschnitt rechts", &Geometry::cropRight, 0);
    numProp ("Beschnitt oben", &Geometry::cropTop, 0);
    numProp ("Beschnitt unten", &Geometry::cropBottom, 0);

    p.add (std::make_unique<TextProp> (tr ("Deckkraft (%)"),
        [this, text] { return num (read<double> ([text] (const Cue& c) { return text ? c.text.opacity : c.video.opacity; }) * 100.0, 1); },
        [this, text] (const juce::String& t)
        {
            double v;
            if (! parseNumber (t.upToFirstOccurrenceOf ("%", false, false), v)) return false;
            v = juce::jlimit (0.0, 1.0, v / 100.0);
            write (tr ("Deckkraft ändern"), [text, v] (Cue& c) { (text ? c.text.opacity : c.video.opacity) = v; }, nullptr);
            return true;
        }));
    p.add (std::make_unique<TextProp> (tr ("Ebene (0–1000)"),
        [this, text] { return juce::String (read<int> ([text] (const Cue& c) { return text ? c.text.layer : c.video.layer; })); },
        [this, text] (const juce::String& t)
        {
            if (! t.trim().containsOnly ("0123456789") || t.trim().isEmpty()) return false;
            const int v = juce::jlimit (0, 1000, t.getIntValue());
            write (tr ("Ebene ändern"), [text, v] (Cue& c) { (text ? c.text.layer : c.video.layer) = v; }, nullptr);
            return true;
        }));
    p.add (std::make_unique<ChoiceProp> (tr ("Blend-Modus"), items ({ "Normal", "Addieren", "Multiplizieren", "Negativ multiplizieren", "Ineinanderkopieren", "Abdunkeln", "Aufhellen", "Differenz", "Farbig abwedeln", "Farbig nachbelichten", "Weiches Licht", "Hartes Licht", "Ausschluss" }),
        [this, text] { return (int) read<BlendMode> ([text] (const Cue& c) { return text ? c.text.blend : c.video.blend; }); },
        [this, text] (int i) { write (tr ("Blend-Modus ändern"), [text, i] (Cue& c) { (text ? c.text.blend : c.video.blend) = (BlendMode) i; }, nullptr); }));
    if (! text)
        p.add (std::make_unique<BoolProp> (tr ("Skalierung"), tr ("geglättet"),
            [this] { return read<bool> ([] (const Cue& c) { return c.video.smooth; }); },
            [this] (bool b) { write (tr ("Glätten"), [b] (Cue& c) { c.video.smooth = b; }, nullptr); }));
}

void Inspector::buildText (PropPage& p)
{
    p.add (std::make_unique<TextProp> (tr ("Text"),
        [this] { return read<juce::String> ([] (const Cue& c) { return juce::String::fromUTF8 (c.text.text.c_str()); }); },
        [this] (const juce::String& t) { const auto s = t.toStdString(); write (tr ("Text ändern"), [s] (Cue& c) { c.text.text = s; }, nullptr); return true; }, true));
    p.add (std::make_unique<TextProp> (tr ("Schrift"),
        [this] { return read<juce::String> ([] (const Cue& c) { return juce::String::fromUTF8 (c.text.fontName.c_str()); }); },
        [this] (const juce::String& t) { const auto s = t.trim().toStdString(); if (s.empty()) return false; write (tr ("Schrift ändern"), [s] (Cue& c) { c.text.fontName = s; }, nullptr); return true; }));
    p.add (std::make_unique<TextProp> (tr ("Größe (px)"),
        [this] { return num (read<double> ([] (const Cue& c) { return c.text.fontSize; }), 1); },
        [this] (const juce::String& t) { double v; if (! parseNumber (t, v) || v < 4 || v > 2000) return false; write (tr ("Schriftgröße ändern"), [v] (Cue& c) { c.text.fontSize = v; }, nullptr); return true; }));
    p.add (std::make_unique<BoolProp> (tr ("Fett"), juce::String(), [this] { return read<bool> ([] (const Cue& c) { return c.text.bold; }); },
        [this] (bool b) { write (tr ("Fett"), [b] (Cue& c) { c.text.bold = b; }, nullptr); }));
    p.add (std::make_unique<BoolProp> (tr ("Kursiv"), juce::String(), [this] { return read<bool> ([] (const Cue& c) { return c.text.italic; }); },
        [this] (bool b) { write (tr ("Kursiv"), [b] (Cue& c) { c.text.italic = b; }, nullptr); }));
    p.columnBreak();
    p.add (std::make_unique<TextProp> (tr ("Farbe (#RRGGBB)"),
        [this] { return colourHex (read<Color> ([] (const Cue& c) { return c.text.color; })); },
        [this] (const juce::String& t) { Color c2; if (! parseHex (t, c2)) return false; write (tr ("Textfarbe ändern"), [c2] (Cue& c) { c.text.color = c2; }, nullptr); return true; }));
    p.add (std::make_unique<TextProp> (tr ("Hintergrund"),
        [this] { return colourHex (read<Color> ([] (const Cue& c) { return c.text.background; })); },
        [this] (const juce::String& t) { Color c2; if (! parseHex (t, c2)) return false; write (tr ("Hintergrund ändern"), [c2] (Cue& c) { c.text.background = c2; }, nullptr); return true; }));
    p.add (std::make_unique<ChoiceProp> (tr ("Ausrichtung"), items ({ "Links", "Mitte", "Rechts" }),
        [this] { return (int) read<TextAlign> ([] (const Cue& c) { return c.text.align; }); },
        [this] (int i) { write (tr ("Ausrichtung ändern"), [i] (Cue& c) { c.text.align = (TextAlign) i; }, nullptr); }));
    p.add (std::make_unique<TextProp> (tr ("Zeilenabstand"),
        [this] { return num (read<double> ([] (const Cue& c) { return c.text.lineSpacing; }), 2); },
        [this] (const juce::String& t) { double v; if (! parseNumber (t, v) || v < 0.5 || v > 5) return false; write (tr ("Zeilenabstand ändern"), [v] (Cue& c) { c.text.lineSpacing = v; }, nullptr); return true; }));
    juce::StringArray stageNames;
    {
        app::ShowController::Guard g (controller.modelLock());
        for (auto& s : controller.workspace().settings.stages) stageNames.add (juce::String::fromUTF8 (s.name.c_str()));
    }
    p.add (std::make_unique<ChoiceProp> (tr ("Stage"), stageNames,
        [this]
        {
            app::ShowController::Guard g (controller.modelLock());
            const Cue* c = controller.workspace().find (cueId);
            auto& ss = controller.workspace().settings.stages;
            for (int i = 0; i < (int) ss.size(); ++i) if (c != nullptr && ss[(size_t) i].id == c->text.stage) return i;
            return 0;
        },
        [this] (int i)
        {
            std::string id;
            { app::ShowController::Guard g (controller.modelLock()); id = controller.workspace().settings.stages[(size_t) i].id; }
            write (tr ("Stage ändern"), [id] (Cue& c) { c.text.stage = id; }, nullptr);
        }));
    p.add (std::make_unique<TextProp> (tr ("Dauer"),
        [this] { return formatTime (read<double> ([] (const Cue& c) { return c.text.duration; })); },
        [this] (const juce::String& t) { double v; if (! parseTime (t, v) || v <= 0) return false; write (tr ("Dauer ändern"), [v] (Cue& c) { c.text.duration = v; }, nullptr); return true; }))->withReset (tr ("∞"), juce::String::fromUTF8 ("∞"), tr ("Zurück auf endlos (∞)"));
}

void Inspector::buildFade (PropPage& p)
{
    p.add (std::make_unique<TextProp> (tr ("Dauer"),
        [this] { return formatTime (read<double> ([] (const Cue& c) { return c.fade.duration; })); },
        [this] (const juce::String& t) { double v; if (! parseTime (t, v) || ! std::isfinite (v) || v < 0) return false; write (tr ("Fade-Dauer ändern"), [v] (Cue& c) { c.fade.duration = v; }, nullptr); return true; }));
    p.add (std::make_unique<ChoiceProp> (tr ("Kurve"), items ({ "Linear", "S-Kurve", "Schnell", "Langsam", "Parametrisch", "Eigene (gezeichnet)" }),
        [this]
        {
            switch (read<FadeCurve> ([] (const Cue& c) { return c.fade.curve; }))
            {
                case FadeCurve::Linear: return 0; case FadeCurve::SCurve: return 1; case FadeCurve::Sharp: return 2; case FadeCurve::Slow: return 3;
                case FadeCurve::Parametric: return 4; case FadeCurve::Custom: return 5;
            }
            return 1;
        },
        [this] (int i)
        {
            static const FadeCurve curves[] = { FadeCurve::Linear, FadeCurve::SCurve, FadeCurve::Sharp, FadeCurve::Slow, FadeCurve::Parametric, FadeCurve::Custom };
            const FadeCurve fc = curves[juce::jlimit (0, 5, i)];
            write (tr ("Kurve ändern"), [fc] (Cue& c) { c.fade.curve = fc; }, nullptr);
        }));
    {
        auto ed = std::make_unique<CurveEditor> (*this);
        auto* raw = ed.get();
        p.add (std::make_unique<CustomProp> (tr ("Verlauf"), std::move (ed), 110, [raw] { raw->reload(); }));
    }
    p.add (std::make_unique<TextProp> (tr ("Kurvenform"),
        [this] { return num (read<double> ([] (const Cue& c) { return c.fade.curveShape; }), 2); },
        [this] (const juce::String& t)
        {
            // −1 = schnell am Anfang, 0 = linear, 1 = langsam am Anfang (nur „Parametrisch“)
            double v;
            if (! parseNumber (t, v)) return false;
            v = juce::jlimit (-1.0, 1.0, v);
            write (tr ("Kurvenform ändern"), [v] (Cue& c) { c.fade.curveShape = v; c.fade.curve = FadeCurve::Parametric; }, nullptr);
            return true;
        }));
    p.add (std::make_unique<BoolProp> (tr ("Modus"), tr ("relativ (Werte addieren)"),
        [this] { return read<bool> ([] (const Cue& c) { return c.fade.relative; }); },
        [this] (bool b) { write (tr ("Fade-Modus"), [b] (Cue& c) { c.fade.relative = b; }, nullptr); }));
    p.add (std::make_unique<BoolProp> (tr ("Danach"), tr ("Ziel stoppen"),
        [this] { return read<bool> ([] (const Cue& c) { return c.fade.stopTargetWhenDone; }); },
        [this] (bool b) { write (tr ("Ziel stoppen"), [b] (Cue& c) { c.fade.stopTargetWhenDone = b; }, nullptr); }));
    auto fadeOut = std::make_unique<juce::TextButton> (tr ("Ausblenden und stoppen"));
    fadeOut->onClick = [this]
    {
        write (tr ("Ausblenden einstellen"), [] (Cue& c)
        {
            c.fade.targets.clear();
            c.fade.targets.push_back ({ { ParamId::Kind::MainLevel }, kSilentDb });
            c.fade.targets.push_back ({ { ParamId::Kind::Opacity }, 0.0 });
            c.fade.stopTargetWhenDone = true;
        }, nullptr);
    };
    p.add (std::make_unique<CustomProp> (tr ("Vorlage"), std::move (fadeOut)));

    // Werte des Ziels übernehmen und laufende Fade-Aktion zurücknehmen (wie QLab „Set … From Target“, „Revert Fade Action“)
    struct ButtonRow : juce::Component
    {
        juce::TextButton levels { juce::String::fromUTF8 ("Pegel vom Ziel") }, geometry { juce::String::fromUTF8 ("Geometrie vom Ziel") },
                         revert { juce::String::fromUTF8 ("Zurücknehmen") };
        ButtonRow () { addAndMakeVisible (levels); addAndMakeVisible (geometry); addAndMakeVisible (revert); }
        void resized () override
        {
            auto r = getLocalBounds();
            const int w = (r.getWidth() - 12) / 3;
            levels.setBounds (r.removeFromLeft (w)); r.removeFromLeft (6);
            geometry.setBounds (r.removeFromLeft (w)); r.removeFromLeft (6);
            revert.setBounds (r);
        }
    };
    auto row = std::make_unique<ButtonRow>();
    row->levels.onClick = [this] { fadeFromTarget (true); };
    row->geometry.onClick = [this] { fadeFromTarget (false); };
    row->revert.onClick = [this] { controller.revertFade (cueId); };
    row->revert.setTooltip (tr ("Setzt die Werte, die dieser Fade ändert, beim laufenden Ziel sofort zurück"));
    p.add (std::make_unique<CustomProp> (tr ("Werkzeuge"), std::move (row)));

    // Anzahl der Ausgänge aus dem Patch des Ziels, Objekte bei Objekt-Audio
    int outputs = 2;
    std::vector<AudioObject> objects;
    bool audioTarget = false;
    CueId targetId;
    std::vector<std::string> effectNames;  // Effektliste des Ziels
    std::vector<ParamId> effectTargets;    // schon überblendete Plugin-Parameter
    {
        app::ShowController::Guard g (controller.modelLock());
        auto& w = controller.workspace();
        if (const Cue* c = w.find (cueId))
            if (const Cue* t = w.find (controller.engine().effectiveTarget (*c)))
            {
                if (const AudioPatch* pa = w.findPatch (t->type == CueType::Video ? t->video.patch : t->audio.patch))
                    outputs = pa->cueOutputs;
                audioTarget = t->type == CueType::Audio || t->type == CueType::Video; // Rate-Fade möglich
                targetId = t->id;
                if (t->type == CueType::Audio)
                    for (auto& e : t->audio.effects) effectNames.push_back (e.name);
                for (auto& ft : c->fade.targets)
                    if (ft.param.kind == ParamId::Kind::EffectParam) effectTargets.push_back (ft.param);
                if (t->type == CueType::Audio && t->audio.objectAudio)
                    objects = t->audio.objects.empty() ? defaultObjects (std::max (1, t->audio.fileChannels)) : t->audio.objects;
            }
    }
    p.columnBreak();
    auto addParam = [&] (const juce::String& label, ParamId id, bool level, double def)
    {
        auto ed = std::make_unique<FadeParamEditor> (*this, id, level, def);
        auto* raw = ed.get();
        p.add (std::make_unique<CustomProp> (label, std::move (ed), 28, [raw] { raw->reload(); }));
    };
    addParam (tr ("Hauptpegel"), { ParamId::Kind::MainLevel }, true, kSilentDb);
    for (int o = 0; o < std::min (outputs, 16); ++o)
        addParam (tr ("Ausgang ") + juce::String (o + 1), { ParamId::Kind::OutputLevel, o }, true, 0.0);
    for (int k = 0; k < (int) objects.size(); ++k)
    {
        const auto name = objects[(size_t) k].name.empty() ? tr ("Objekt ") + juce::String (k + 1) : juce::String::fromUTF8 (objects[(size_t) k].name.c_str());
        addParam (name + " X", { ParamId::Kind::ObjectX, k }, false, objects[(size_t) k].x);
        addParam (name + " Y", { ParamId::Kind::ObjectY, k }, false, objects[(size_t) k].y);
    }
    if (audioTarget) addParam (tr ("Rate"), { ParamId::Kind::Rate }, false, 1.0);
    if (! effectNames.empty())
    {
        // Plugin-Parameter: Namen aus der geladenen Effektkette des Ziels
        auto chain = controller.editorChain (targetId);
        auto paramName = [&] (int slot, int index)
        {
            juce::String n = slot < (int) effectNames.size() ? juce::String::fromUTF8 (effectNames[(size_t) slot].c_str()) : tr ("Effekt");
            if (auto* pl = chain != nullptr ? chain->pluginForSlot (slot) : nullptr)
                if (index < pl->getParameters().size()) return n + ": " + pl->getParameters()[index]->getName (40);
            return n + ": " + tr ("Parameter ") + juce::String (index + 1);
        };
        for (auto& id : effectTargets)
            addParam (paramName (id.a, id.b), id, false, 0.5);
        juce::StringArray names;
        std::vector<ParamId> ids;
        for (int s = 0; s < (int) effectNames.size(); ++s)
            if (auto* pl = chain != nullptr ? chain->pluginForSlot (s) : nullptr)
                for (int k = 0; k < std::min (pl->getParameters().size(), 256); ++k)
                {
                    names.add (paramName (s, k));
                    ids.push_back ({ ParamId::Kind::EffectParam, s, k });
                }
        if (! ids.empty())
            p.add (std::make_unique<ChoiceProp> (tr ("Effekt-Parameter"), names, [] { return -1; },
                [this, ids, chain] (int i)
                {
                    if (i < 0 || i >= (int) ids.size()) return;
                    const ParamId id = ids[(size_t) i];
                    const double cur = chain != nullptr ? chain->getParameter (id.a, id.b) : 0.5;
                    write (tr ("Effekt-Parameter überblenden"), [id, cur] (Cue& c)
                    {
                        for (auto& t : c.fade.targets)
                            if (t.param == id) return;
                        c.fade.targets.push_back ({ id, cur });
                    }, nullptr, false);
                    juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<Inspector> (this)] { if (safe != nullptr) safe->rebuild(); });
                }));
    }
    addParam (tr ("Deckkraft"), { ParamId::Kind::Opacity }, false, 0.0);
    addParam (tr ("Position X"), { ParamId::Kind::TranslateX }, false, 0.0);
    addParam (tr ("Position Y"), { ParamId::Kind::TranslateY }, false, 0.0);
    addParam (tr ("Skalierung X"), { ParamId::Kind::ScaleX }, false, 1.0);
    addParam (tr ("Skalierung Y"), { ParamId::Kind::ScaleY }, false, 1.0);
    addParam (tr ("Rotation Z"), { ParamId::Kind::RotateZ }, false, 0.0);
    addParam (tr ("Rotation X"), { ParamId::Kind::RotateX }, false, 0.0);
    addParam (tr ("Rotation Y"), { ParamId::Kind::RotateY }, false, 0.0);
}

void Inspector::buildFadePath (PropPage& p)
{
    p.add (std::make_unique<BoolProp> (tr ("2D-Pfad"), tr ("zwei Parameter folgen dem Pfad"),
        [this] { return read<bool> ([] (const Cue& c) { return c.fade.usePath; }); },
        [this] (bool b) { write (tr ("Pfad ein/aus"), [b] (Cue& c) { c.fade.usePath = b; }, nullptr); }));
    // Parameterpaare: Position (Video/Text/Kamera) oder Objekt n (Objekt-Audio)
    p.add (std::make_unique<ChoiceProp> (tr ("Parameter"),
        items ({ "Position X/Y", "Objekt 1 X/Y", "Objekt 2 X/Y", "Objekt 3 X/Y", "Objekt 4 X/Y", "Objekt 5 X/Y", "Objekt 6 X/Y", "Objekt 7 X/Y", "Objekt 8 X/Y" }),
        [this]
        {
            const auto px = read<ParamId> ([] (const Cue& c) { return c.fade.pathX; });
            return px.kind == ParamId::Kind::ObjectX ? 1 + std::clamp (px.a, 0, 7) : 0;
        },
        [this] (int i)
        {
            write (tr ("Pfad-Parameter"), [i] (Cue& c)
            {
                const bool obj = i > 0;
                c.fade.pathX = obj ? ParamId { ParamId::Kind::ObjectX, i - 1 } : ParamId { ParamId::Kind::TranslateX };
                c.fade.pathY = obj ? ParamId { ParamId::Kind::ObjectY, i - 1 } : ParamId { ParamId::Kind::TranslateY };
                c.fade.path.clear();
            }, nullptr);
        }));
    auto hint = std::make_unique<juce::Label> (juce::String(), tr ("Klick setzt Punkte, Ziehen verschiebt, Doppelklick löscht. Absolut: der Pfad beginnt nach kurzer Einblendung am ersten Punkt; relativ: Versatz zur aktuellen Lage."));
    hint->setColour (juce::Label::textColourId, colours::textDim);
    hint->setMinimumHorizontalScale (1.0f);
    p.add (std::make_unique<CustomProp> (juce::String(), std::move (hint), 56));
    p.columnBreak();
    auto ed = std::make_unique<PathEditor> (*this);
    auto* raw = ed.get();
    p.add (std::make_unique<CustomProp> (juce::String(), std::move (ed), 300, [raw] { raw->reload(); }));
}

void Inspector::buildGroup (PropPage& p)
{
    p.add (std::make_unique<ChoiceProp> (tr ("Modus"),
        items ({ "Erstes Kind starten und betreten", "Erstes Kind starten", "Zufälliges Kind starten", "Playlist", "Timeline (alle gleichzeitig)" }),
        [this] { return (int) read<GroupMode> ([] (const Cue& c) { return c.group.mode; }); },
        [this] (int i) { write (tr ("Gruppenmodus ändern"), [i] (Cue& c) { c.group.mode = (GroupMode) i; }, nullptr); }));
    p.add (std::make_unique<BoolProp> (tr ("Playlist"), tr ("zufällige Reihenfolge"),
        [this] { return read<bool> ([] (const Cue& c) { return c.group.shuffle; }); },
        [this] (bool b) { write (tr ("Zufällige Reihenfolge"), [b] (Cue& c) { c.group.shuffle = b; }, nullptr); }));
    p.add (std::make_unique<BoolProp> (juce::String(), tr ("wiederholen, bis gestoppt"),
        [this] { return read<bool> ([] (const Cue& c) { return c.group.loop; }); },
        [this] (bool b) { write (tr ("Playlist wiederholen"), [b] (Cue& c) { c.group.loop = b; }, nullptr); }));
    p.add (std::make_unique<BoolProp> (tr ("Playhead halten"), tr ("Playlist: Playhead bleibt in der Gruppe"),
        [this] { return read<bool> ([] (const Cue& c) { return c.group.keepPlayhead; }); },
        [this] (bool b) { write (tr ("Playhead halten"), [b] (Cue& c) { c.group.keepPlayhead = b; }, nullptr); }));
    p.add (std::make_unique<TextProp> (tr ("Crossfade"),
        [this] { return formatTime (read<double> ([] (const Cue& c) { return c.group.crossfade; })); },
        [this] (const juce::String& t) { double v; if (! parseTime (t, v) || ! std::isfinite (v) || v < 0) return false; write (tr ("Crossfade ändern"), [v] (Cue& c) { c.group.crossfade = v; }, nullptr); return true; }));
}

void Inspector::buildControl (PropPage& p)
{
    switch (builtType)
    {
        case CueType::Load:
            p.add (std::make_unique<TextProp> (tr ("Laden bei"),
                [this] { return formatTime (read<double> ([] (const Cue& c) { return c.control.loadTime; })); },
                [this] (const juce::String& t) { double v; if (! parseTime (t, v) || ! std::isfinite (v) || v < 0) return false; write (tr ("Ladezeit ändern"), [v] (Cue& c) { c.control.loadTime = v; }, nullptr); return true; }));
            break;
        case CueType::Devamp:
            p.add (std::make_unique<ChoiceProp> (tr ("Devamp"), items ({ "Zum nächsten Slice", "Nach diesem Slice stoppen", "Cue-Schleife beenden" }),
                [this] { return (int) read<DevampMode> ([] (const Cue& c) { return c.control.devamp; }); },
                [this] (int i) { write (tr ("Devamp ändern"), [i] (Cue& c) { c.control.devamp = (DevampMode) i; }, nullptr); }));
            break;
        case CueType::Target:
        {
            auto ids = std::make_shared<std::vector<CueId>>();
            auto names = cueChoices (*ids, true);
            p.add (std::make_unique<ChoiceProp> (tr ("Neues Ziel"), names,
                [this, ids] { const auto t = read<CueId> ([] (const Cue& c) { return c.control.newTarget; }); for (size_t i = 0; i < ids->size(); ++i) if ((*ids)[i] == t) return (int) i; return 0; },
                [this, ids] (int i) { const CueId t = (*ids)[(size_t) i]; write (tr ("Neues Ziel"), [t] (Cue& c) { c.control.newTarget = t; }, nullptr); }));
            break;
        }
        case CueType::Wait:
            p.add (std::make_unique<TextProp> (tr ("Dauer"),
                [this] { return formatTime (read<double> ([] (const Cue& c) { return c.control.waitDuration; })); },
                [this] (const juce::String& t) { double v; if (! parseTime (t, v) || ! std::isfinite (v) || v < 0) return false; write (tr ("Dauer ändern"), [v] (Cue& c) { c.control.waitDuration = v; }, nullptr); return true; }));
            break;
        case CueType::Stop:
            p.add (std::make_unique<TextProp> (tr ("Ausblenden über"),
                [this] { return formatTime (read<double> ([] (const Cue& c) { return c.control.stopFade; })); },
                [this] (const juce::String& t) { double v; if (! parseTime (t, v) || ! std::isfinite (v) || v < 0) return false; write (tr ("Ausblendzeit ändern"), [v] (Cue& c) { c.control.stopFade = v; }, nullptr); return true; }));
            break;
        default:
            break;
    }
}
} // namespace avc::ui
