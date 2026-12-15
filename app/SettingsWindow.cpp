// SPDX-License-Identifier: AGPL-3.0-or-later
#include "SettingsWindow.h"
#include "PluginViews.h"
#include "ExtraAudioDevices.h"
#include "video/Ndi.h"
#include "video/Spout.h"

#include "LightViews.h"
#include "Props.h"
#include "ToolWindows.h"
#include "ShowControl.h"
#include <avc/Avantis.h>

#include <juce_audio_utils/juce_audio_utils.h>

namespace avc::ui
{
namespace
{
    // ----------------------------------------------------------- Audiogerät
    class DevicePage : public juce::Component
    {
    public:
        explicit DevicePage (app::ShowController& c)
            : controller (c), selector (c.devices(), 0, 128, 1, 128, false, false, false, false)
        {
            addAndMakeVisible (selector);
            store.setButtonText (tr ("Gerät im Workspace speichern"));
            store.setTooltip (tr ("Beim Öffnen des Workspaces wird dieses Gerät mit diesen Kanälen gewählt"));
            store.onClick = [this] { controller.storeAudioDevice(); info.setText (tr ("Gespeichert."), juce::dontSendNotification); };
            addAndMakeVisible (store);
            info.setText (tr ("Für ASIO-Geräte den Typ „ASIO“ wählen. Kleinere Puffer = weniger Verzögerung."), juce::dontSendNotification);
            info.setColour (juce::Label::textColourId, colours::textDim);
            addAndMakeVisible (info);
            controller.setChoosingDevice (true);
        }
        ~DevicePage () override { controller.setChoosingDevice (false); }
        void resized () override
        {
            auto r = getLocalBounds().reduced (10);
            auto bottom = r.removeFromBottom (32);
            store.setBounds (bottom.removeFromLeft (240));
            info.setBounds (bottom.withTrimmedLeft (10));
            selector.setBounds (r);
        }

    private:
        app::ShowController& controller;
        juce::AudioDeviceSelectorComponent selector;
        juce::TextButton store;
        juce::Label info;
    };

    // Zeile mit mehreren Bedienelementen: ordnet sie bei jeder Größenänderung neu an
    struct LayoutBox : juce::Component
    {
        std::function<void (juce::Rectangle<int>)> layout;
        void resized () override { if (layout) layout (getLocalBounds()); }
    };

    // ----------------------------------------------------------- Patches
    class PatchPage : public juce::Component, private juce::ListBoxModel, private juce::ChangeListener
    {
    public:
        explicit PatchPage (app::ShowController& c) : controller (c)
        {
            list.setModel (this);
            list.setRowHeight (26);
            addAndMakeVisible (list);
            add.setButtonText (tr ("Neuer Patch"));
            add.onClick = [this]
            {
                controller.edit (tr ("Patch hinzufügen"), [] (Workspace& w)
                {
                    AudioPatch p;
                    p.name = "Patch " + std::to_string (w.settings.patches.size() + 1);
                    w.settings.patches.push_back (p);
                });
                controller.applyPatchesAndStages();
                list.selectRow (getNumRows() - 1);
            };
            remove.setButtonText (tr ("Löschen"));
            remove.onClick = [this]
            {
                const int r = list.getSelectedRow();
                if (r < 0 || getNumRows() <= 1) return;
                controller.edit (tr ("Patch löschen"), [r] (Workspace& w) { w.settings.patches.erase (w.settings.patches.begin() + r); });
                controller.applyPatchesAndStages();
            };
            addAndMakeVisible (add);
            addAndMakeVisible (remove);
            addAndMakeVisible (props);
            props.add (std::make_unique<TextProp> (tr ("Name"),
                [this] { return withPatch<juce::String> ([] (AudioPatch& p) { return juce::String::fromUTF8 (p.name.c_str()); }); },
                [this] (const juce::String& t) { const auto s = t.toStdString(); return change (tr ("Patch umbenennen"), [s] (AudioPatch& p) { p.name = s; }); }));
            // Ausgabegerät des Patches: Hauptgerät oder ein weiteres Gerät (mit Drift-Ausgleich)
            outputDevices.add (tr ("Hauptgerät"));
            outputDevices.addArray (app::ExtraAudioDevices::availableOutputs (controller.devices()));
            props.add (std::make_unique<ChoiceProp> (tr ("Audiogerät"), outputDevices,
                [this]
                {
                    const auto d = withPatch<std::string> ([] (AudioPatch& p) { return p.device; });
                    if (d.empty()) return 0;
                    const int k = outputDevices.indexOf (juce::String::fromUTF8 (d.c_str()));
                    if (k < 0) { outputDevices.add (juce::String::fromUTF8 (d.c_str())); return outputDevices.size() - 1; } // gerade nicht vorhanden
                    return k;
                },
                [this] (int i)
                {
                    const std::string d = i <= 0 ? std::string() : outputDevices[i].toStdString();
                    change (tr ("Audiogerät des Patches"), [d] (AudioPatch& p) { p.device = d; });
                }));
            props.add (std::make_unique<TextProp> (tr ("Cue-Ausgänge"),
                [this] { return juce::String (withPatch<int> ([] (AudioPatch& p) { return p.cueOutputs; })); },
                [this] (const juce::String& t)
                {
                    if (! t.trim().containsOnly ("0123456789") || t.trim().isEmpty()) return false;
                    const int n = juce::jlimit (1, 64, t.getIntValue());
                    return change (tr ("Ausgänge ändern"), [n] (AudioPatch& p) { p.cueOutputs = n; });
                }));
            props.add (std::make_unique<TextProp> (tr ("Gesamtpegel (dB)"),
                [this] { return formatDb (withPatch<double> ([] (AudioPatch& p) { return p.masterDb; })); },
                [this] (const juce::String& t) { double v; if (! parseDb (t, v)) return false; return change (tr ("Patch-Pegel"), [v] (AudioPatch& p) { p.masterDb = v; }); }));
            props.add (std::make_unique<TextProp> (tr ("Ausgangsnamen"),
                [this] { return withPatch<juce::String> ([] (AudioPatch& p) { juce::StringArray a; for (auto& n : p.outputNames) a.add (juce::String::fromUTF8 (n.c_str())); return a.joinIntoString (", "); }); },
                [this] (const juce::String& t)
                {
                    juce::StringArray a;
                    a.addTokens (t, ",", "");
                    std::vector<std::string> names;
                    for (auto& s : a) names.push_back (s.trim().toStdString());
                    return change (tr ("Ausgangsnamen"), [names] (AudioPatch& p) { p.outputNames = names; });
                }));
            props.add (std::make_unique<TextProp> (tr ("Lautsprecher (x/y)"),
                [this]
                {
                    return withPatch<juce::String> ([] (AudioPatch& p)
                    {
                        if (p.speakers.empty()) return tr ("Standard");
                        juce::StringArray a;
                        for (auto& sp : p.speakers) a.add (juce::String (sp.x, 2) + "/" + juce::String (sp.y, 2));
                        return a.joinIntoString (", ");
                    });
                },
                [this] (const juce::String& t)
                {
                    // „-1/1, 1/1, 1/-1, -1/-1“ – Position je Cue-Ausgang im Raum (−1 … 1, y = 1 vorn); leer = Standard
                    std::vector<SpeakerPos> spk;
                    const auto v = t.trim();
                    if (v.isNotEmpty() && v != tr ("Standard"))
                        for (auto part : juce::StringArray::fromTokens (v, ",", ""))
                        {
                            auto xy = juce::StringArray::fromTokens (part.trim(), "/", "");
                            if (xy.size() != 2 || ! xy[0].trim().containsOnly ("-+0123456789.") || ! xy[1].trim().containsOnly ("-+0123456789.")) return false;
                            spk.push_back ({ juce::jlimit (-1.0, 1.0, xy[0].getDoubleValue()), juce::jlimit (-1.0, 1.0, xy[1].getDoubleValue()) });
                        }
                    return change (tr ("Lautsprecher"), [spk] (AudioPatch& p) { p.speakers = spk; });
                }));
            hint.setText (tr ("Routing: Zeilen = Cue-Ausgänge, Spalten = Kanäle des Audiogeräts. Klick schaltet 0 dB / aus."), juce::dontSendNotification);
            hint.setColour (juce::Label::textColourId, colours::textDim);
            addAndMakeVisible (hint);
            fxLabel.setColour (juce::Label::textColourId, colours::textDim);
            addAndMakeVisible (fxLabel);
            controller.addChangeListener (this);
            list.selectRow (0);
            makeEffects();
        }
        ~PatchPage() override { controller.removeChangeListener (this); list.setModel (nullptr); }

        // Effekte auf den Cue-Ausgängen des gewählten Patches
        void makeEffects ()
        {
            const std::string id = withPatch<std::string> ([] (AudioPatch& p) { return p.id; });
            fx = std::make_unique<EffectsEditor> (controller,
                [this] { return withPatch<std::vector<EffectSlot>> ([] (AudioPatch& p) { return p.effects; }); },
                [this] (const std::vector<EffectSlot>& s, const juce::String& label) { change (label, [s] (AudioPatch& p) { p.effects = s; }); },
                app::ShowController::patchEffectsKey (id));
            addAndMakeVisible (*fx);
            fx->reload();
            resized();
        }

        void resized () override
        {
            auto r = getLocalBounds().reduced (10);
            auto left = r.removeFromLeft (200);
            auto buttons = left.removeFromBottom (30);
            add.setBounds (buttons.removeFromLeft (110));
            remove.setBounds (buttons.withTrimmedLeft (6));
            list.setBounds (left.withTrimmedBottom (6));
            r.removeFromLeft (12);
            props.setBounds (r.removeFromTop (210)); // sechs Zeilen
            if (fx != nullptr)
            {
                fxLabel.setBounds (r.removeFromTop (20));
                fx->setBounds (r.removeFromTop (std::min (fx->preferredHeight(), 140)));
            }
            hint.setBounds (r.removeFromTop (24));
            grid = r;
        }

        void paint (juce::Graphics& g) override
        {
            g.fillAll (colours::panel);
            int outs = 2, devOuts = 2;
            std::vector<PatchRoute> routes;
            {
                app::ShowController::Guard gl (controller.modelLock());
                auto& ps = controller.workspace().settings.patches;
                const int r = list.getSelectedRow();
                if (r < 0 || r >= (int) ps.size()) return;
                outs = ps[(size_t) r].cueOutputs;
                routes = ps[(size_t) r].routes;
                devOuts = deviceOutputs();
                if (routes.empty())
                    for (int o = 0; o < outs; ++o) routes.push_back ({ o, o, 0.0 });
            }
            const int cw = 28, ch = 22;
            g.setFont (uiFont (11.0f));
            for (int d = 0; d < devOuts; ++d)
            {
                g.setColour (colours::textDim);
                g.drawText (juce::String (d + 1), grid.getX() + 60 + d * cw, grid.getY(), cw, ch, juce::Justification::centred);
            }
            for (int o = 0; o < outs; ++o)
            {
                g.setColour (colours::textDim);
                g.drawText (tr ("Ausg. ") + juce::String (o + 1), grid.getX(), grid.getY() + (o + 1) * ch, 58, ch, juce::Justification::centredRight);
                for (int d = 0; d < devOuts; ++d)
                {
                    juce::Rectangle<int> cell (grid.getX() + 60 + d * cw, grid.getY() + (o + 1) * ch, cw - 3, ch - 3);
                    bool on = false;
                    for (auto& rt : routes) if (rt.cueOutput == o && rt.deviceOutput == d) on = true;
                    g.setColour (on ? colours::go : colours::background);
                    g.fillRect (cell);
                    g.setColour (colours::outline);
                    g.drawRect (cell);
                }
            }
        }

        void mouseDown (const juce::MouseEvent& e) override
        {
            const int cw = 28, ch = 22;
            const int d = (e.x - grid.getX() - 60) / cw, o = (e.y - grid.getY()) / ch - 1;
            if (e.x < grid.getX() + 60 || o < 0 || d < 0 || d >= deviceOutputs()) return;
            change (tr ("Routing ändern"), [o, d] (AudioPatch& p)
            {
                if (o >= p.cueOutputs) return;
                if (p.routes.empty())
                    for (int k = 0; k < p.cueOutputs; ++k) p.routes.push_back ({ k, k, 0.0 });
                auto it = std::find_if (p.routes.begin(), p.routes.end(), [&] (const PatchRoute& r) { return r.cueOutput == o && r.deviceOutput == d; });
                if (it != p.routes.end()) p.routes.erase (it);
                else p.routes.push_back ({ o, d, 0.0 });
                if (p.routes.empty()) p.routes.push_back ({ 0, 0, kSilentDb }); // „alles aus“ bleibt ausdrücklich
            });
            repaint();
        }

    private:
        int deviceOutputs () const
        {
            // Zusatzgerät: dessen Kanäle; sonst die des Hauptgeräts
            std::string extra;
            {
                app::ShowController::Guard g (controller.modelLock());
                const auto& ps = controller.workspace().settings.patches;
                const int r = list.getSelectedRow();
                if (r >= 0 && r < (int) ps.size()) extra = ps[(size_t) r].device;
            }
            if (! extra.empty())
                return juce::jlimit (1, 64, std::max (2, controller.extraAudio().outputChannels (extra)));
            if (auto* dev = controller.devices().getCurrentAudioDevice())
                return juce::jlimit (1, 64, dev->getActiveOutputChannels().getHighestBit() + 1);
            return juce::jlimit (1, 64, controller.workspace().settings.deviceOutputs);
        }
        template <typename T>
        T withPatch (const std::function<T (AudioPatch&)>& fn)
        {
            app::ShowController::Guard g (controller.modelLock());
            auto& ps = controller.workspace().settings.patches;
            const int r = list.getSelectedRow();
            if (r < 0 || r >= (int) ps.size()) return T {};
            return fn (ps[(size_t) r]);
        }
        bool change (const juce::String& label, const std::function<void (AudioPatch&)>& fn)
        {
            const int r = list.getSelectedRow();
            if (r < 0) return false;
            controller.edit (label, [r, fn] (Workspace& w) { if (r < (int) w.settings.patches.size()) fn (w.settings.patches[(size_t) r]); });
            controller.applyPatchesAndStages();
            return true;
        }
        int getNumRows () override { app::ShowController::Guard g (controller.modelLock()); return (int) controller.workspace().settings.patches.size(); }
        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool sel) override
        {
            app::ShowController::Guard gl (controller.modelLock());
            auto& ps = controller.workspace().settings.patches;
            if (row >= (int) ps.size()) return;
            if (sel) g.fillAll (colours::accent.withAlpha (0.5f));
            g.setColour (colours::text);
            g.drawText (juce::String::fromUTF8 (ps[(size_t) row].name.c_str()), 8, 0, w - 8, h, juce::Justification::centredLeft);
        }
        void selectedRowsChanged (int) override { props.reloadAll(); if (fx != nullptr) makeEffects(); repaint(); }
        void changeListenerCallback (juce::ChangeBroadcaster*) override
        {
            list.updateContent();
            props.reloadAll();
            if (fx != nullptr) { const int h = fx->preferredHeight(); fx->reload(); if (h != fx->preferredHeight()) resized(); }
            repaint();
        }

        app::ShowController& controller;
        juce::ListBox list;
        juce::TextButton add, remove;
        PropPage props { 1 };
        std::unique_ptr<EffectsEditor> fx;
        juce::StringArray outputDevices;
        juce::Label fxLabel { {}, juce::String::fromUTF8 ("Effekte auf den Patch-Ausgängen (Summe aller Cues dieses Patches)") };
        juce::Label hint;
        juce::Rectangle<int> grid;
    };

    // ----------------------------------------------------------- Stages
    class StagePage : public juce::Component, private juce::ListBoxModel, private juce::ChangeListener
    {
    public:
        explicit StagePage (app::ShowController& c) : controller (c)
        {
            list.setModel (this);
            list.setRowHeight (26);
            addAndMakeVisible (list);
            add.setButtonText (tr ("Neue Stage"));
            add.onClick = [this]
            {
                controller.edit (tr ("Stage hinzufügen"), [] (Workspace& w)
                {
                    VideoStage s;
                    s.name = "Stage " + std::to_string (w.settings.stages.size() + 1);
                    s.outputs.front().displayIndex = -1;
                    w.settings.stages.push_back (s);
                });
                controller.applyPatchesAndStages();
                list.selectRow (getNumRows() - 1);
            };
            remove.setButtonText (tr ("Löschen"));
            remove.onClick = [this]
            {
                const int r = list.getSelectedRow();
                if (r < 0 || getNumRows() <= 1) return;
                controller.edit (tr ("Stage löschen"), [r] (Workspace& w) { w.settings.stages.erase (w.settings.stages.begin() + r); });
                controller.applyPatchesAndStages();
            };
            addAndMakeVisible (add);
            addAndMakeVisible (remove);
            addAndMakeVisible (props);
            props.add (std::make_unique<TextProp> (tr ("Name"),
                [this] { return withStage<juce::String> ([] (VideoStage& s) { return juce::String::fromUTF8 (s.name.c_str()); }); },
                [this] (const juce::String& t) { const auto s = t.toStdString(); return change (tr ("Stage umbenennen"), [s] (VideoStage& st) { st.name = s; }); }));
            auto sizeProp = [this] (const char* label, int VideoStage::*field)
            {
                return std::make_unique<TextProp> (tr (label),
                    [this, field] { return juce::String (withStage<int> ([field] (VideoStage& s) { return s.*field; })); },
                    [this, field] (const juce::String& t)
                    {
                        if (! t.trim().containsOnly ("0123456789") || t.trim().isEmpty()) return false;
                        const int v = juce::jlimit (16, 16384, t.getIntValue());
                        return change (tr ("Stage-Größe"), [field, v] (VideoStage& s) { s.*field = v; });
                    });
            };
            props.add (sizeProp ("Breite (px)", &VideoStage::width));
            props.add (sizeProp ("Höhe (px)", &VideoStage::height));
            // NDI-Ausgang der ganzen Stage (benötigt die kostenlose NDI-Laufzeit)
            props.add (std::make_unique<TextProp> (tr ("NDI-Ausgang"),
                [this] { return juce::String::fromUTF8 (withStage<std::string> ([] (VideoStage& st) { return st.ndiName; }).c_str()); },
                [this] (const juce::String& t)
                {
                    const auto n = t.trim().toStdString();
                    if (! n.empty() && ! media::ndi::available())
                        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("NDI"),
                            juce::String::fromUTF8 (media::ndi::unavailableReason().c_str()) + tr ("\nDer Name bleibt gespeichert und gilt, sobald NDI verfügbar ist."));
                    return change (tr ("NDI-Ausgang"), [n] (VideoStage& st) { st.ndiName = n; });
                }));
            // Spout-Ausgang (Windows): andere Programme auf diesem Rechner übernehmen das Stage-Bild
            props.add (std::make_unique<TextProp> (tr ("Spout-Ausgang"),
                [this] { return juce::String::fromUTF8 (withStage<std::string> ([] (VideoStage& st) { return st.spoutName; }).c_str()); },
                [this] (const juce::String& t)
                {
                    const auto n = t.trim().toStdString();
                    if (! n.empty() && ! media::spout::available())
                        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("Spout"),
                            juce::String::fromUTF8 (media::spout::unavailableReason().c_str()) + tr ("\nDer Name bleibt gespeichert."));
                    return change (tr ("Spout-Ausgang"), [n] (VideoStage& st) { st.spoutName = n; });
                }));
            // Ausgänge der Stage (z. B. zwei Projektoren mit weicher Kante): Auswahl, hinzufügen, entfernen, Testbild
            {
                auto row = std::make_unique<LayoutBox>();
                auto* rr = row.get();
                for (juce::Component* b : std::initializer_list<juce::Component*> { &outPick, &outAdd, &outRemove, &testPattern }) rr->addAndMakeVisible (*b);
                outAdd.setButtonText (tr ("+ Ausgang"));
                outRemove.setButtonText (tr ("− Ausgang"));
                testPattern.setButtonText (tr ("Testbild"));
                testPattern.setClickingTogglesState (true);
                testPattern.setToggleState (media::StageView::testPattern.load(), juce::dontSendNotification);
                testPattern.onClick = [this] { media::StageView::testPattern = testPattern.getToggleState(); };
                outPick.onChange = [this] { selectedOutput = std::max (0, outPick.getSelectedItemIndex()); props.reloadAll(); };
                outAdd.onClick = [this]
                {
                    change (tr ("Ausgang hinzufügen"), [] (VideoStage& st) { StageOutput o; o.displayIndex = -1; st.outputs.push_back (o); });
                    selectedOutput = 1 << 20; // neuer, letzter Ausgang (wird beim Neuladen begrenzt)
                    props.reloadAll();
                };
                outRemove.onClick = [this]
                {
                    const int k = selectedOutput;
                    change (tr ("Ausgang entfernen"), [k] (VideoStage& st) { if (st.outputs.size() > 1 && k < (int) st.outputs.size()) st.outputs.erase (st.outputs.begin() + k); });
                    selectedOutput = 0;
                    props.reloadAll();
                };
                rr->layout = [this] (juce::Rectangle<int> b)
                {
                    outPick.setBounds (b.removeFromLeft (140));
                    b.removeFromLeft (6);
                    outAdd.setBounds (b.removeFromLeft (100));
                    b.removeFromLeft (6);
                    outRemove.setBounds (b.removeFromLeft (100));
                    b.removeFromLeft (6);
                    testPattern.setBounds (b.removeFromLeft (100));
                };
                props.add (std::make_unique<CustomProp> (tr ("Ausgang"), std::move (row), 28, [this]
                {
                    const int n = withStage<int> ([] (VideoStage& st) { return (int) st.outputs.size(); });
                    selectedOutput = juce::jlimit (0, std::max (0, n - 1), selectedOutput);
                    outPick.clear (juce::dontSendNotification);
                    for (int k = 0; k < n; ++k) outPick.addItem (tr ("Ausgang ") + juce::String (k + 1), k + 1);
                    outPick.setSelectedItemIndex (selectedOutput, juce::dontSendNotification);
                    outRemove.setEnabled (n > 1);
                }));
            }
            juce::StringArray displays;
            displays.add (tr ("Nur Vorschau (kein Bildschirm)"));
            for (auto& d : media::StageManager::displayNames()) displays.add (d);
            props.add (std::make_unique<ChoiceProp> (tr ("Ausgabe auf"), displays,
                [this] { return withOutput<int> ([] (StageOutput& o) { return o.displayIndex + 1; }); },
                [this] (int i) { changeOutput (tr ("Bildschirm wählen"), [i] (StageOutput& o) { o.displayIndex = i - 1; }); }));
            props.add (std::make_unique<BoolProp> (tr ("Vollbild"), tr ("ganzen Bildschirm füllen"),
                [this] { return withOutput<bool> ([] (StageOutput& o) { return o.fullscreen; }); },
                [this] (bool b) { changeOutput (tr ("Vollbild"), [b] (StageOutput& o) { o.fullscreen = b; }); }));
            props.add (std::make_unique<TextProp> (tr ("Ausschnitt (px)"),
                [this]
                {
                    return withOutput<juce::String> ([] (StageOutput& o)
                    {
                        if (o.width <= 0 || o.height <= 0) return tr ("ganze Stage");
                        return juce::String (o.x) + ", " + juce::String (o.y) + ", " + juce::String (o.width) + ", " + juce::String (o.height);
                    });
                },
                [this] (const juce::String& t)
                {
                    // „x, y, Breite, Höhe“ der Stage, die dieser Ausgang zeigt; leer = ganze Stage
                    std::array<int, 4> v { 0, 0, 0, 0 };
                    const auto txt = t.trim();
                    if (txt.isNotEmpty() && txt != tr ("ganze Stage"))
                    {
                        auto parts = juce::StringArray::fromTokens (txt, ",", "");
                        if (parts.size() != 4) return false;
                        for (int k = 0; k < 4; ++k)
                        {
                            if (! parts[k].trim().containsOnly ("0123456789")) return false;
                            v[(size_t) k] = parts[k].trim().getIntValue();
                        }
                    }
                    return changeOutput (tr ("Ausschnitt"), [v] (StageOutput& o) { o.x = v[0]; o.y = v[1]; o.width = v[2]; o.height = v[3]; });
                }));
            props.add (std::make_unique<BoolProp> (tr ("Eckpunkte"), tr ("Bild entzerren (Corner Pin)"),
                [this] { return withOutput<bool> ([] (StageOutput& o) { return o.cornerPin; }); },
                [this] (bool b) { changeOutput (tr ("Entzerrung"), [b] (StageOutput& o) { o.cornerPin = b; }); }));
            props.add (std::make_unique<TextProp> (tr ("Ecken (x/y, 0–1)"),
                [this]
                {
                    return withOutput<juce::String> ([] (StageOutput& o)
                    {
                        juce::StringArray a;
                        for (int k = 0; k < 4; ++k)
                            a.add (juce::String (o.corners[(size_t) (2 * k)], 3) + "/" + juce::String (o.corners[(size_t) (2 * k + 1)], 3));
                        return a.joinIntoString (", ");
                    });
                },
                [this] (const juce::String& t)
                {
                    // oben links, oben rechts, unten rechts, unten links – Anteil der Fensterbreite/-höhe
                    auto parts = juce::StringArray::fromTokens (t, ",", "");
                    if (parts.size() != 4) return false;
                    std::array<double, 8> c {};
                    for (int k = 0; k < 4; ++k)
                    {
                        auto xy = juce::StringArray::fromTokens (parts[k].trim(), "/", "");
                        if (xy.size() != 2 || ! xy[0].trim().containsOnly ("-+0123456789.") || ! xy[1].trim().containsOnly ("-+0123456789.")) return false;
                        c[(size_t) (2 * k)] = juce::jlimit (-1.0, 2.0, xy[0].getDoubleValue());
                        c[(size_t) (2 * k + 1)] = juce::jlimit (-1.0, 2.0, xy[1].getDoubleValue());
                    }
                    return changeOutput (tr ("Ecken"), [c] (StageOutput& o) { o.corners = c; o.cornerPin = true; });
                }));
            props.add (std::make_unique<TextProp> (tr ("Weiche Kanten (px)"),
                [this]
                {
                    return withOutput<juce::String> ([] (StageOutput& o)
                    {
                        return juce::String (o.blendLeft) + ", " + juce::String (o.blendRight) + ", " + juce::String (o.blendTop) + ", " + juce::String (o.blendBottom);
                    });
                },
                [this] (const juce::String& t)
                {
                    // links, rechts, oben, unten – Breite der Überblendzone in Stage-Pixeln
                    auto parts = juce::StringArray::fromTokens (t, ",", "");
                    if (parts.size() != 4) return false;
                    std::array<int, 4> v {};
                    for (int k = 0; k < 4; ++k)
                    {
                        if (! parts[k].trim().containsOnly ("0123456789") || parts[k].trim().isEmpty()) return false;
                        v[(size_t) k] = juce::jlimit (0, 16384, parts[k].trim().getIntValue());
                    }
                    return changeOutput (tr ("Weiche Kanten"), [v] (StageOutput& o) { o.blendLeft = v[0]; o.blendRight = v[1]; o.blendTop = v[2]; o.blendBottom = v[3]; });
                }));
            props.add (std::make_unique<TextProp> (tr ("Kanten-Gamma"),
                [this] { return juce::String (withOutput<double> ([] (StageOutput& o) { return o.blendGamma; }), 2); },
                [this] (const juce::String& t)
                {
                    const auto s = t.trim().replaceCharacter (',', '.');
                    if (s.isEmpty() || ! s.containsOnly ("0123456789.")) return false;
                    const double v = juce::jlimit (0.5, 4.0, s.getDoubleValue());
                    return changeOutput (tr ("Kanten-Gamma"), [v] (StageOutput& o) { o.blendGamma = v; });
                }));
            {
                auto row = std::make_unique<LayoutBox>();
                auto* rr = row.get();
                rr->layout = [this] (juce::Rectangle<int> b)
                {
                    maskClear.setBounds (b.removeFromRight (100));
                    b.removeFromRight (6);
                    maskPick.setBounds (b);
                };
                rr->addAndMakeVisible (maskPick);
                rr->addAndMakeVisible (maskClear);
                maskPick.onClick = [this]
                {
                    chooser = std::make_unique<juce::FileChooser> (tr ("Maske wählen (Helligkeit = durchlässig)"), juce::File(), "*.png;*.jpg;*.jpeg;*.tif;*.tiff;*.bmp");
                    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [this] (const juce::FileChooser& fc)
                    {
                        const auto f = fc.getResult();
                        if (f == juce::File()) return;
                        const auto path = f.getFullPathName().toStdString();
                        changeOutput (tr ("Maske"), [path] (StageOutput& o) { o.mask = path; });
                    });
                };
                maskClear.setButtonText (tr ("Entfernen"));
                maskClear.onClick = [this] { changeOutput (tr ("Maske entfernen"), [] (StageOutput& o) { o.mask.clear(); }); };
                props.add (std::make_unique<CustomProp> (tr ("Maske"), std::move (row), 28, [this]
                {
                    const auto m = withOutput<std::string> ([] (StageOutput& o) { return o.mask; });
                    maskPick.setButtonText (m.empty() ? tr ("Bilddatei wählen …") : juce::File (juce::String::fromUTF8 (m.c_str())).getFileName());
                    maskClear.setEnabled (! m.empty());
                }));
            }
            controller.addChangeListener (this);
            list.selectRow (0);
        }
        ~StagePage() override { controller.removeChangeListener (this); list.setModel (nullptr); }

        void resized () override
        {
            auto r = getLocalBounds().reduced (10);
            auto left = r.removeFromLeft (200);
            auto buttons = left.removeFromBottom (30);
            add.setBounds (buttons.removeFromLeft (110));
            remove.setBounds (buttons.withTrimmedLeft (6));
            list.setBounds (left.withTrimmedBottom (6));
            r.removeFromLeft (12);
            props.setBounds (r.removeFromTop (508));
            if (monitor != nullptr) monitor->setBounds (r.reduced (0, 6));
        }
        void paint (juce::Graphics& g) override { g.fillAll (colours::panel); }

    private:
        template <typename T>
        T withStage (const std::function<T (VideoStage&)>& fn)
        {
            app::ShowController::Guard g (controller.modelLock());
            auto& ss = controller.workspace().settings.stages;
            const int r = list.getSelectedRow();
            if (r < 0 || r >= (int) ss.size()) return T {};
            return fn (ss[(size_t) r]);
        }
        bool change (const juce::String& label, const std::function<void (VideoStage&)>& fn)
        {
            const int r = list.getSelectedRow();
            if (r < 0) return false;
            controller.edit (label, [r, fn] (Workspace& w) { if (r < (int) w.settings.stages.size()) fn (w.settings.stages[(size_t) r]); });
            controller.applyPatchesAndStages();
            return true;
        }
        // gewählter Ausgang der gewählten Stage
        template <typename T>
        T withOutput (const std::function<T (StageOutput&)>& fn)
        {
            const int k = selectedOutput;
            return withStage<T> ([&] (VideoStage& st) { return k >= 0 && k < (int) st.outputs.size() ? fn (st.outputs[(size_t) k]) : T {}; });
        }
        bool changeOutput (const juce::String& label, const std::function<void (StageOutput&)>& fn)
        {
            const int k = selectedOutput;
            return change (label, [k, fn] (VideoStage& st) { if (k >= 0 && k < (int) st.outputs.size()) fn (st.outputs[(size_t) k]); });
        }
        int getNumRows () override { app::ShowController::Guard g (controller.modelLock()); return (int) controller.workspace().settings.stages.size(); }
        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool sel) override
        {
            app::ShowController::Guard gl (controller.modelLock());
            auto& ss = controller.workspace().settings.stages;
            if (row >= (int) ss.size()) return;
            if (sel) g.fillAll (colours::accent.withAlpha (0.5f));
            g.setColour (colours::text);
            g.drawText (juce::String::fromUTF8 (ss[(size_t) row].name.c_str()), 8, 0, w - 8, h, juce::Justification::centredLeft);
        }
        void selectedRowsChanged (int) override
        {
            props.reloadAll();
            std::string id = withStage<std::string> ([] (VideoStage& s) { return s.id; });
            monitor.reset (id.empty() ? nullptr : controller.stages().createMonitor (id));
            if (monitor != nullptr) addAndMakeVisible (*monitor);
            resized();
        }
        void changeListenerCallback (juce::ChangeBroadcaster*) override { list.updateContent(); props.reloadAll(); }

        app::ShowController& controller;
        juce::ListBox list;
        juce::TextButton add, remove;
        PropPage props { 1 };
        std::unique_ptr<juce::Component> monitor;
        int selectedOutput = 0;
        juce::ComboBox outPick;
        juce::TextButton outAdd, outRemove, testPattern, maskPick, maskClear;
        std::unique_ptr<juce::FileChooser> chooser;
    };

    // ----------------------------------------------------------- Workspace
    class WorkspacePage : public juce::Component, private juce::ChangeListener
    {
    public:
        ~WorkspacePage () override { controller.removeChangeListener (this); }
        explicit WorkspacePage (app::ShowController& c) : controller (c)
        {
            addAndMakeVisible (props);
            auto timeProp = [this] (const char* label, double WorkspaceSettings::*field)
            {
                return std::make_unique<TextProp> (tr (label),
                    [this, field] { app::ShowController::Guard g (controller.modelLock()); return formatTime (controller.workspace().settings.*field); },
                    [this, field, label] (const juce::String& t)
                    {
                        double v;
                        if (! parseTime (t, v) || ! std::isfinite (v) || v < 0) return false;
                        controller.edit (tr (label), [field, v] (Workspace& w) { w.settings.*field = v; });
                        return true;
                    });
            };
            props.add (timeProp ("Stop-Ausblendzeit", &WorkspaceSettings::panicDuration));
            props.add (timeProp ("Standard-Fade-Dauer", &WorkspaceSettings::defaultFadeDuration));
            props.add (timeProp ("Doppel-GO-Schutz", &WorkspaceSettings::minimumGoInterval));
            juce::StringArray patches;
            patches.add (tr ("– kein Vorhören –"));
            {
                app::ShowController::Guard g (controller.modelLock());
                for (auto& p : controller.workspace().settings.patches) patches.add (juce::String::fromUTF8 (p.name.c_str()));
            }
            props.add (std::make_unique<ChoiceProp> (tr ("Vorhören über"), patches,
                [this]
                {
                    app::ShowController::Guard g (controller.modelLock());
                    auto& s = controller.workspace().settings;
                    for (int i = 0; i < (int) s.patches.size(); ++i) if (s.patches[(size_t) i].id == s.auditionPatch) return i + 1;
                    return 0;
                },
                [this] (int i)
                {
                    controller.edit (tr ("Vorhör-Patch"), [i] (Workspace& w) { w.settings.auditionPatch = i == 0 ? std::string() : w.settings.patches[(size_t) i - 1].id; });
                }));
            // Talkback: Ansagen (Cue → „Ansage“) beim Standby-Wechsel über diesen Patch
            juce::StringArray talk (patches);
            talk.set (0, tr ("– keine Ansagen –"));
            props.add (std::make_unique<ChoiceProp> (tr ("Ansagen über"), talk,
                [this]
                {
                    app::ShowController::Guard g (controller.modelLock());
                    auto& s = controller.workspace().settings;
                    for (int i = 0; i < (int) s.patches.size(); ++i) if (s.patches[(size_t) i].id == s.talkbackPatch) return i + 1;
                    return 0;
                },
                [this] (int i)
                {
                    controller.edit (tr ("Talkback-Patch"), [i] (Workspace& w) { w.settings.talkbackPatch = i == 0 ? std::string() : w.settings.patches[(size_t) i - 1].id; });
                }));

            // Kennwortschutz
            auto lockButton = std::make_unique<juce::TextButton>();
            auto* lb = lockButton.get();
            lb->onClick = [this] { showSetPasscodeDialog (controller); };
            props.add (std::make_unique<CustomProp> (tr ("Kennwortschutz"), std::move (lockButton), 28, [this, lb]
            {
                app::ShowController::Guard g (controller.modelLock());
                lb->setButtonText (controller.workspace().settings.lock.isLocked() ? tr ("Aktiv – Kennwort ändern oder entfernen …")
                                                                                     : tr ("Aus – Kennwort festlegen …"));
            }));
            props.add (std::make_unique<BoolProp> (tr ("Einfache Bedienung"), tr ("beim Öffnen nur Play/Pause/Stop zeigen (für Laien)"),
                [this] { app::ShowController::Guard g (controller.modelLock()); return controller.workspace().settings.startSimple; },
                [this] (bool v) { controller.edit (tr ("Einfache Bedienung"), [v] (Workspace& w) { w.settings.startSimple = v; }); }));
            props.add (std::make_unique<BoolProp> (tr ("Einstellungen"), tr ("nur mit Kennwort öffnen"),
                [this] { app::ShowController::Guard g (controller.modelLock()); return controller.workspace().settings.lock.protectSettings; },
                [this] (bool v) { controller.edit (tr ("Einstellungen schützen"), [v] (Workspace& w) { w.settings.lock.protectSettings = v; }); }));

            // Cue-Vorlagen
            auto tmplButton = std::make_unique<juce::TextButton> (tr ("Alle Vorlagen entfernen"));
            auto* tb = tmplButton.get();
            tb->onClick = [this] { controller.edit (tr ("Cue-Vorlagen entfernen"), [] (Workspace& w) { w.settings.cueTemplates.clear(); }); };
            props.add (std::make_unique<CustomProp> (tr ("Cue-Vorlagen"), std::move (tmplButton), 28, [this, tb]
            {
                app::ShowController::Guard g (controller.modelLock());
                juce::StringArray names;
                for (auto& [type, text] : controller.workspace().settings.cueTemplates)
                    names.add (juce::String::fromUTF8 (displayName (type)));
                tb->setButtonText (names.isEmpty() ? tr ("keine (Werkzeuge → Auswahl als Vorlage)") : names.joinIntoString (", ") + tr ("  – entfernen"));
                tb->setEnabled (! names.isEmpty());
            }));
            controller.addChangeListener (this);
            props.reloadAll();
        }
        void resized () override { props.setBounds (getLocalBounds().reduced (10).withHeight (props.requiredHeight())); }
        void paint (juce::Graphics& g) override { g.fillAll (colours::panel); }

    private:
        void changeListenerCallback (juce::ChangeBroadcaster*) override { props.reloadAll(); }
        app::ShowController& controller;
        PropPage props { 1 };
    };
    // ----------------------------------------------------------- Show Control
    class ControlPage : public juce::Component, private juce::Timer
    {
    public:
        explicit ControlPage (app::ShowController& c) : controller (c)
        {
            addAndMakeVisible (props);
            auto change = [this] (const char* label, std::function<void (ControlSettings&)> fn)
            {
                controller.edit (tr (label), [fn] (Workspace& w) { fn (w.settings.control); });
                controller.applyPatchesAndStages();
            };
            auto get = [this] { app::ShowController::Guard g (controller.modelLock()); return controller.workspace().settings.control; };
            props.add (std::make_unique<BoolProp> (tr ("OSC"), tr ("Befehle per OSC empfangen (/go, /cue/1/start …)"),
                [get] { return get().oscEnabled; }, [change] (bool b) { change ("OSC", [b] (ControlSettings& s) { s.oscEnabled = b; }); }));
            props.add (std::make_unique<TextProp> (tr ("OSC-Port"),
                [get] { return juce::String (get().oscPort); },
                [change] (const juce::String& t)
                {
                    if (! t.trim().containsOnly ("0123456789") || t.trim().isEmpty()) return false;
                    const int port = juce::jlimit (1, 65535, t.getIntValue());
                    change ("OSC-Port", [port] (ControlSettings& s) { s.oscPort = port; });
                    return true;
                }));
            juce::StringArray ins { tr ("Alle Eingänge") }, outs { tr ("Erster verfügbarer") };
            ins.addArray (app::ShowControl::midiInputNames());
            outs.addArray (app::ShowControl::midiOutputNames());
            props.add (std::make_unique<ChoiceProp> (tr ("MIDI-Eingang"), ins,
                [get, ins] { auto n = juce::String::fromUTF8 (get().midiInput.c_str()); return n.isEmpty() ? 0 : std::max (0, ins.indexOf (n)); },
                [change, ins] (int i) { const auto n = i == 0 ? std::string() : ins[i].toStdString(); change ("MIDI-Eingang", [n] (ControlSettings& s) { s.midiInput = n; }); }));
            props.add (std::make_unique<ChoiceProp> (tr ("MIDI-Ausgang"), outs,
                [get, outs] { auto n = juce::String::fromUTF8 (get().midiOutput.c_str()); return n.isEmpty() ? 0 : std::max (0, outs.indexOf (n)); },
                [change, outs] (int i) { const auto n = i == 0 ? std::string() : outs[i].toStdString(); change ("MIDI-Ausgang", [n] (ControlSettings& s) { s.midiOutput = n; }); }));
            props.add (std::make_unique<BoolProp> (tr ("MSC"), tr ("MIDI Show Control empfangen"),
                [get] { return get().mscReceive; }, [change] (bool b) { change ("MSC", [b] (ControlSettings& s) { s.mscReceive = b; }); }));
            props.add (std::make_unique<TextProp> (tr ("MSC-Geräte-ID"),
                [get] { return juce::String (get().mscDeviceId); },
                [change] (const juce::String& t)
                {
                    if (! t.trim().containsOnly ("0123456789") || t.trim().isEmpty()) return false;
                    const int id = juce::jlimit (0, 127, t.getIntValue());
                    change ("MSC-Geräte-ID", [id] (ControlSettings& s) { s.mscDeviceId = id; });
                    return true;
                }));
            props.add (std::make_unique<BoolProp> (tr ("MSC senden"), tr ("Broadcast: GO mit Cue-Nummer, ALL_OFF bei Stopp/Panik"),
                [get] { return get().mscBroadcast; }, [change] (bool b) { change ("MSC-Broadcast", [b] (ControlSettings& s) { s.mscBroadcast = b; }); }));
            props.add (std::make_unique<ChoiceProp> (tr ("MSC-Format"), juce::StringArray { tr ("Licht (01)"), tr ("Ton (10)"), tr ("Video (30)"), tr ("Alle (7F)") },
                [get] { const int f = get().mscBroadcastFormat; return f == 0x01 ? 0 : f == 0x10 ? 1 : f == 0x30 ? 2 : 3; },
                [change] (int i) { const int f = i == 0 ? 0x01 : i == 1 ? 0x10 : i == 2 ? 0x30 : 0x7F; change ("MSC-Format", [f] (ControlSettings& s) { s.mscBroadcastFormat = f; }); }));
            props.add (std::make_unique<TextProp> (tr ("MSC-Ziel-ID"),
                [get] { return juce::String (get().mscBroadcastDevice); },
                [change] (const juce::String& t)
                {
                    if (! t.trim().containsOnly ("0123456789") || t.trim().isEmpty()) return false;
                    const int id = juce::jlimit (0, 127, t.getIntValue());
                    change ("MSC-Ziel-ID", [id] (ControlSettings& s) { s.mscBroadcastDevice = id; });
                    return true;
                }));
            props.add (std::make_unique<BoolProp> (tr ("Fernbedienung"), tr ("Im Browser bedienen (Tablet/Handy im selben Netz)"),
                [get] { return get().remoteEnabled; }, [change] (bool b) { change ("Fernbedienung", [b] (ControlSettings& s) { s.remoteEnabled = b; }); }));
            props.add (std::make_unique<TextProp> (tr ("Fernbedienungs-Port"),
                [get] { return juce::String (get().remotePort); },
                [change] (const juce::String& t)
                {
                    if (! t.trim().containsOnly ("0123456789") || t.trim().isEmpty()) return false;
                    const int port = juce::jlimit (1, 65535, t.getIntValue());
                    change ("Fernbedienungs-Port", [port] (ControlSettings& s) { s.remotePort = port; });
                    return true;
                }));
            props.add (std::make_unique<TextProp> (tr ("Kennwort"),
                [get] { return juce::String::fromUTF8 (get().remotePin.c_str()); },
                [change] (const juce::String& t)
                {
                    const auto pin = t.trim().toStdString();
                    change ("Kennwort der Fernbedienung", [pin] (ControlSettings& s) { s.remotePin = pin; });
                    return true;
                }));
            props.add (std::make_unique<TextProp> (tr ("Weitere Zugangscodes"),
                [get] { return juce::String::fromUTF8 (accessCodesText (get().accessCodes).c_str()); },
                [change] (const juce::String& t)
                {
                    std::string err;
                    auto codes = parseAccessCodes (t.toStdString(), &err);
                    if (! err.empty()) return false; // z. B. 1234=ansehen, 5678=steuern, 9999=bearbeiten
                    change ("Zugangscodes", [codes] (ControlSettings& s) { s.accessCodes = codes; });
                    return true;
                }));
            auto addr = std::make_unique<juce::Label>();
            auto* addrRaw = addr.get();
            props.add (std::make_unique<CustomProp> (tr ("Adresse"), std::move (addr), 24, [this, addrRaw]
            {
                const auto a = controller.control().remoteAddress();
                addrRaw->setText (a.isEmpty() ? tr ("aus") : a + tr ("   ·   Countdown für die Bühne: ") + a + "/countdown", juce::dontSendNotification);
                addrRaw->setColour (juce::Label::textColourId, a.isEmpty() ? colours::textDim : colours::accent);
            }));
            // Backup-Rechner: alle Bedienbefehle per OSC spiegeln (gleicher Workspace auf beiden Rechnern)
            props.add (std::make_unique<BoolProp> (tr ("Backup-Rechner"), tr ("GO, Stop, Pause … per OSC spiegeln"),
                [get] { return get().backupEnabled; }, [change] (bool b) { change ("Backup-Rechner", [b] (ControlSettings& s) { s.backupEnabled = b; }); }));
            props.add (std::make_unique<TextProp> (tr ("Backup-Adresse"),
                [get] { return juce::String::fromUTF8 (get().backupHost.c_str()) + ":" + juce::String (get().backupPort); },
                [change] (const juce::String& t)
                {
                    // „Host:Port“ oder nur „Host“ (Port 53000)
                    const auto host = t.upToLastOccurrenceOf (":", false, false).trim();
                    const auto portText = t.containsChar (':') ? t.fromLastOccurrenceOf (":", false, false).trim() : juce::String ("53000");
                    const auto h = (t.containsChar (':') ? host : t.trim()).toStdString();
                    if (h.empty() || ! portText.containsOnly ("0123456789") || portText.isEmpty()) return false;
                    const int port = juce::jlimit (1, 65535, portText.getIntValue());
                    change ("Backup-Adresse", [h, port] (ControlSettings& s) { s.backupHost = h; s.backupPort = port; });
                    return true;
                }));
            props.add (std::make_unique<BoolProp> (tr ("Workspace abgleichen"), tr ("Jede Änderung an den Backup-Rechner übertragen (TCP, Port + 1)"),
                [get] { return get().backupSync; }, [change] (bool b) { change ("Workspace abgleichen", [b] (ControlSettings& s) { s.backupSync = b; }); }));
            props.add (std::make_unique<BoolProp> (tr ("Dieser Rechner ist Backup"), tr ("Workspace vom Hauptrechner übernehmen (OSC-Port + 1)"),
                [get] { return get().backupReceive; }, [change] (bool b) { change ("Backup-Rolle", [b] (ControlSettings& s) { s.backupReceive = b; }); }));
            props.add (std::make_unique<BoolProp> (tr ("Automatisch übernehmen"), tr ("Backup: Ton und Licht stumm, bis der Hauptrechner ausfällt"),
                [get] { return get().backupTakeover; }, [change] (bool b) { change ("Automatische Übernahme", [b] (ControlSettings& s) { s.backupTakeover = b; }); }));
            props.add (std::make_unique<TextProp> (tr ("Übernahme nach (s)"),
                [get] { return juce::String (get().backupTimeout, 1); },
                [change] (const juce::String& t)
                {
                    const double v = t.replaceCharacter (',', '.').getDoubleValue();
                    if (v < 0.3 || v > 30.0) return false;
                    change ("Übernahmezeit", [v] (ControlSettings& s) { s.backupTimeout = v; });
                    return true;
                }));
            props.add (std::make_unique<BoolProp> (tr ("Timecode"), tr ("MTC/LTC empfangen und Timecode-Auslöser auswerten"),
                [get] { return get().timecodeEnabled; }, [change] (bool b) { change ("Timecode", [b] (ControlSettings& s) { s.timecodeEnabled = b; }); }));
            props.add (std::make_unique<BoolProp> (tr ("Timecode: Nachlaufen"), tr ("Nach einem Sprung oder beim Start laufen Audio und Video an der passenden Stelle mit"),
                [get] { return get().timecodeChase; }, [change] (bool b) { change ("Timecode-Nachlauf", [b] (ControlSettings& s) { s.timecodeChase = b; }); }));
            props.add (std::make_unique<BoolProp> (tr ("Timecode: Freewheel"), tr ("Fällt der Timecode aus, läuft die Zeit mit der Uhr weiter und die Auslöser feuern weiter"),
                [get] { return get().timecodeFreewheel; }, [change] (bool b) { change ("Timecode-Freewheel", [b] (ControlSettings& s) { s.timecodeFreewheel = b; }); }));
            props.add (std::make_unique<TextProp> (tr ("LTC-Eingang"),
                [get] { return get().ltcInput < 0 ? tr ("aus") : juce::String (get().ltcInput + 1); },
                [change] (const juce::String& t)
                {
                    const auto v = t.trim();
                    int ch = -1;
                    if (v.isNotEmpty() && v.containsOnly ("0123456789") && v.getIntValue() >= 1) ch = std::min (v.getIntValue(), 256) - 1;
                    else if (v.isNotEmpty() && v != tr ("aus") && v != "0") return false;
                    change ("LTC-Eingang", [ch] (ControlSettings& s) { s.ltcInput = ch; });
                    return true;
                }));
            props.add (std::make_unique<ChoiceProp> (tr ("LTC-Format"), juce::StringArray { "24 fps", "25 fps", tr ("29,97 Drop-Frame"), "30 fps" },
                [get] { return (int) get().ltcFormat; },
                [change] (int i) { change ("LTC-Format", [i] (ControlSettings& s) { s.ltcFormat = (TimecodeFormat) i; }); }));
            info.setColour (juce::Label::textColourId, colours::textDim);
            info.setFont (monoFont (13.0f));
            addAndMakeVisible (info);
            props.reloadAll();
            startTimerHz (5);
        }
        void timerCallback () override
        {
            info.setText (tr ("Empfangener Timecode: ") + controller.control().receivedTimecode() + "\n" + tr ("Zuletzt empfangen: ")
                          + controller.control().lastIncoming(), juce::dontSendNotification);
        }
        void resized () override
        {
            auto r = getLocalBounds().reduced (10);
            props.setBounds (r.removeFromTop (props.requiredHeight()));
            info.setBounds (r.removeFromTop (50));
        }
        void paint (juce::Graphics& g) override { g.fillAll (colours::panel); }

    private:
        app::ShowController& controller;
        PropPage props { 1 };
        juce::Label info;
    };

    // ----------------------------------------------------------- Netzwerk-Patches
    class NetworkPage : public juce::Component, private juce::ChangeListener
    {
    public:
        ~NetworkPage() override { controller.removeChangeListener (this); }
        explicit NetworkPage (app::ShowController& c) : controller (c)
        {
            activeLabel.setText (tr ("Aktiv (sofort, auch per OSC /networkPatch/<Name>/enabled 0|1):"), juce::dontSendNotification);
            activeLabel.setColour (juce::Label::textColourId, colours::textDim);
            addAndMakeVisible (activeLabel);
            controller.addChangeListener (this);
            help.setText (tr ("Je Zeile:  Name; Host; Port; osc|text; udp|tcp      Pult:  Name; IP; Port; avantis|dlive|sq|m32|yamaha-cl|yamaha-tf|dm7; MIDI-Kanal (nur A&H)"),
                          juce::dontSendNotification);
            help.setColour (juce::Label::textColourId, colours::textDim);
            editor.setMultiLine (true, false);
            editor.setReturnKeyStartsNewLine (true);
            editor.setFont (monoFont (14.0f));
            apply.setButtonText (tr ("Übernehmen"));
            apply.onClick = [this] { store(); };
            status.setColour (juce::Label::textColourId, colours::textDim);
            for (juce::Component* comp : std::initializer_list<juce::Component*> { &help, &editor, &apply, &status }) addAndMakeVisible (*comp);
            app::ShowController::Guard g (controller.modelLock());
            juce::String t;
            for (auto& n : controller.workspace().settings.networkPatches)
                t << juce::String::fromUTF8 (n.name.c_str()) << "; " << juce::String::fromUTF8 (n.host.c_str()) << "; " << n.port << "; "
                  << (n.avantis ? juce::String (avantisConsoleKey (avantisConsoleFromInt (n.console))) + "; " + juce::String (n.midiChannel)
                                : juce::String (n.osc ? "osc" : "text") + "; " + (n.tcp ? "tcp" : "udp")) << "\n";
            editor.setText (t, false);
            refreshToggles();
        }
        // Häkchen je Netzwerk-Ziel: schaltet sofort (rückgängig machbar), ohne „Übernehmen“
        void refreshToggles ()
        {
            std::vector<std::pair<std::string, bool>> now;
            {
                app::ShowController::Guard g (controller.modelLock());
                for (auto& n : controller.workspace().settings.networkPatches) now.push_back ({ n.name, n.enabled });
            }
            if (now == shown) return;
            bool sameNames = now.size() == shown.size() && (int) now.size() == toggles.size();
            for (size_t k = 0; sameNames && k < now.size(); ++k) sameNames = now[k].first == shown[k].first;
            shown = now;
            if (sameNames) // nur Zustände nachführen (Knopf nicht löschen, während er gerade klickt)
            {
                for (size_t k = 0; k < now.size(); ++k) toggles[(int) k]->setToggleState (now[k].second, juce::dontSendNotification);
                return;
            }
            toggles.clear();
            for (auto& [name, on] : now)
            {
                auto* b = toggles.add (new juce::ToggleButton (juce::String::fromUTF8 (name.c_str())));
                b->setToggleState (on, juce::dontSendNotification);
                const std::string n = name;
                b->onClick = [this, n, b] { controller.setNetworkPatchEnabled (n, b->getToggleState()); };
                addAndMakeVisible (b);
            }
            resized();
        }
        void changeListenerCallback (juce::ChangeBroadcaster*) override { refreshToggles(); }
        void store ()
        {
            std::vector<NetworkPatch> old, list;
            { app::ShowController::Guard g (controller.modelLock()); old = controller.workspace().settings.networkPatches; }
            juce::StringArray lines;
            lines.addLines (editor.getText());
            int n = 0;
            for (auto& line : lines)
            {
                ++n;
                if (line.trim().isEmpty()) continue;
                juce::StringArray p;
                p.addTokens (line, ";", "");
                if (p.size() < 3 || ! p[2].trim().containsOnly ("0123456789"))
                {
                    status.setText (tr ("Zeile ") + juce::String (n) + tr (": Name; Host; Port; osc|text; udp|tcp erwartet"), juce::dontSendNotification);
                    status.setColour (juce::Label::textColourId, colours::broken);
                    return;
                }
                NetworkPatch np;
                np.name = p[0].trim().toStdString();
                for (auto& o : old) if (o.name == np.name) np.id = o.id;
                np.host = p[1].trim().toStdString();
                np.port = juce::jlimit (1, 65535, p[2].trim().getIntValue());
                // 4. Feld: osc oder text („udp“ = Text, frühere Schreibweise); 5. Feld: udp oder tcp
                np.osc = p.size() < 4 || p[3].trim().equalsIgnoreCase ("osc") || p[3].trim().isEmpty();
                np.tcp = p.size() >= 5 && p[4].trim().equalsIgnoreCase ("tcp");
                // Pult: „Name; IP; Port; <Pultname>; Basis-MIDI-Kanal“ (A&H: avantis, dlive, sq; Midas: m32; Yamaha: yamaha-cl, yamaha-tf, dm7)
                AvantisConsole deskType;
                if (p.size() >= 4 && avantisConsoleFromKey (p[3].trim().toLowerCase().toStdString(), deskType))
                {
                    np.avantis = true;
                    np.console = (int) deskType;
                    np.osc = false;
                    np.tcp = ! avantisIsUdp (deskType); // M32 und DM7 sprechen OSC über UDP, alle anderen TCP
                    np.midiChannel = deskType == AvantisConsole::Avantis ? 12 : 1;
                    if (avantisIsAH (deskType) && p.size() >= 5 && p[4].trim().isNotEmpty())
                        np.midiChannel = juce::jlimit (1, avantisMaxBaseChannel (deskType), p[4].trim().getIntValue());
                }
                for (auto& o : old) if (o.name == np.name) np.enabled = o.enabled; // Ein/Aus bleibt erhalten
                list.push_back (np);
            }
            controller.edit (tr ("Netzwerk-Patches ändern"), [&] (Workspace& w) { w.settings.networkPatches = list; });
            controller.applyPatchesAndStages();
            status.setText (juce::String ((int) list.size()) + tr (" Ziele übernommen."), juce::dontSendNotification);
            status.setColour (juce::Label::textColourId, colours::textDim);
        }
        void resized () override
        {
            auto r = getLocalBounds().reduced (12);
            help.setBounds (r.removeFromTop (28));
            activeLabel.setBounds (r.removeFromTop (24));
            auto row = r.removeFromTop (28);
            for (auto* b : toggles)
            {
                const int w = 40 + b->getButtonText().length() * 8;
                if (row.getWidth() < w) row = r.removeFromTop (28);
                b->setBounds (row.removeFromLeft (w));
            }
            r.removeFromTop (6);
            auto bottom = r.removeFromBottom (32);
            apply.setBounds (bottom.removeFromLeft (140));
            status.setBounds (bottom.withTrimmedLeft (10));
            r.removeFromBottom (8);
            editor.setBounds (r);
        }
        void paint (juce::Graphics& g) override { g.fillAll (colours::panel); }

    private:
        app::ShowController& controller;
        juce::Label help, status, activeLabel;
        juce::TextEditor editor;
        juce::TextButton apply;
        juce::OwnedArray<juce::ToggleButton> toggles;
        std::vector<std::pair<std::string, bool>> shown;
    };
} // namespace

SettingsComponent::SettingsComponent (app::ShowController& c, juce::ApplicationCommandManager* commands)
{
    tabs.addTab (tr ("Audiogerät"), colours::panel, new DevicePage (c), true);
    tabs.addTab (tr ("Audio-Patches"), colours::panel, new PatchPage (c), true);
    tabs.addTab (tr ("Video-Stages"), colours::panel, new StagePage (c), true);
    tabs.addTab (tr ("Show Control"), colours::panel, new ControlPage (c), true);
    tabs.addTab (tr ("Netzwerk"), colours::panel, new NetworkPage (c), true);
    tabs.addTab (tr ("Licht"), colours::panel, new LightPatchEditor (c), true);
    tabs.addTab (tr ("Plugins"), colours::panel, makePluginListPage (c).release(), true);
    tabs.addTab (tr ("Workspace"), colours::panel, new WorkspacePage (c), true);
    if (commands != nullptr) // Tastenbelegung ändern (wie die Key Map in QLab); gespeichert je Benutzer
        tabs.addTab (tr ("Tastenbelegung"), colours::panel, new juce::KeyMappingEditorComponent (*commands->getKeyMappings(), true), true);
    addAndMakeVisible (tabs);
    setSize (900, 620);
}

void SettingsComponent::resized () { tabs.setBounds (getLocalBounds()); }

SettingsWindow::SettingsWindow (app::ShowController& c, juce::ApplicationCommandManager* commands)
    : juce::DocumentWindow (tr ("Einstellungen"), colours::panel, juce::DocumentWindow::closeButton)
{
    setUsingNativeTitleBar (true);
    setContentOwned (new SettingsComponent (c, commands), true);
    setResizable (true, false);
    centreWithSize (900, 620);
}

// ===================================================================== Status

StatusComponent::StatusComponent (app::ShowController& c) : controller (c)
{
    for (auto* e : { &problems, &logView })
    {
        e->setMultiLine (true);
        e->setReadOnly (true);
        e->setFont (monoFont (13.0f));
        addAndMakeVisible (*e);
    }
    problemsLabel.setText (tr ("Probleme im Workspace"), juce::dontSendNotification);
    logLabel.setText (tr ("Protokoll"), juce::dontSendNotification);
    addAndMakeVisible (problemsLabel);
    addAndMakeVisible (logLabel);
    relinkButton.setButtonText (tr ("Fehlende Dateien suchen …"));
    relinkButton.onClick = [this] { relink(); };
    collectButton.setButtonText (tr ("Workspace mit Medien sammeln …"));
    collectButton.onClick = [this] { collect(); };
    addAndMakeVisible (relinkButton);
    addAndMakeVisible (collectButton);
    startTimer (1000);
    timerCallback();
}

void StatusComponent::resized ()
{
    auto r = getLocalBounds().reduced (10);
    auto buttons = r.removeFromBottom (30);
    relinkButton.setBounds (buttons.removeFromLeft (220));
    buttons.removeFromLeft (8);
    collectButton.setBounds (buttons.removeFromLeft (260));
    r.removeFromBottom (8);
    problemsLabel.setBounds (r.removeFromTop (22));
    problems.setBounds (r.removeFromTop (r.getHeight() / 2 - 14));
    r.removeFromTop (6);
    logLabel.setBounds (r.removeFromTop (22));
    logView.setBounds (r);
}

void StatusComponent::timerCallback ()
{
    juce::StringArray lines;
    {
        app::ShowController::Guard g (controller.modelLock());
        auto& w = controller.workspace();
        controller.workspace().forEach ([&] (Cue& c)
        {
            std::string why;
            if (isMediaCue (c.type)) why = controller.host().brokenReason (c);
            else if (needsCueTarget (c.type) && w.find (controller.engine().effectiveTarget (c)) == nullptr) why = "Kein Ziel";
            if (! why.empty())
                lines.add (tr ("Cue ") + juce::String::fromUTF8 ((c.number.empty() ? c.displayName() : c.number).c_str()) + ": "
                           + juce::String::fromUTF8 (why.c_str()));
        });
    }
    const auto text = lines.isEmpty() ? tr ("Keine Probleme gefunden.") : lines.joinIntoString ("\n");
    if (problems.getText() != text) problems.setText (text, false);

    const auto logs = controller.logLines();
    if (logs.size() != lastLogCount)
    {
        lastLogCount = logs.size();
        juce::String t;
        for (auto& l : logs)
            t << l.time.formatted ("%H:%M:%S  ") << l.text << "\n";
        logView.setText (t, false);
        logView.moveCaretToEnd();
    }
}

void StatusComponent::relink ()
{
    chooser = std::make_unique<juce::FileChooser> (tr ("Ordner mit den Mediendateien wählen"));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& fc)
    {
        const auto dir = fc.getResult();
        if (! dir.isDirectory()) return;
        std::map<juce::String, juce::File> found;
        for (const auto& entry : juce::RangedDirectoryIterator (dir, true, "*", juce::File::findFiles))
            found.emplace (entry.getFile().getFileName().toLowerCase(), entry.getFile());
        int fixed = 0;
        auto& host = controller.host();
        controller.edit (tr ("Dateien neu verknüpfen"), [&] (Workspace& w)
        {
            w.forEach ([&] (Cue& c)
            {
                std::string* path = c.type == CueType::Audio ? &c.audio.file : c.type == CueType::Video ? &c.video.file : c.type == CueType::MidiFile ? &c.midiFile.file : nullptr;
                if (path == nullptr || path->empty()) return;
                const juce::File f (juce::String::fromUTF8 (path->c_str()));
                if (f.existsAsFile()) return;
                auto it = found.find (f.getFileName().toLowerCase());
                if (it == found.end()) return;
                *path = it->second.getFullPathName().toStdString();
                host.refreshMediaInfo (c);
                ++fixed;
            });
        });
        controller.log (juce::String (fixed) + tr (" Datei(en) neu verknüpft."));
    });
}

void StatusComponent::collect ()
{
    chooser = std::make_unique<juce::FileChooser> (tr ("Zielordner für den gesammelten Workspace"));
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [this] (const juce::FileChooser& fc)
    {
        const auto dir = fc.getResult();
        if (! dir.isDirectory()) return;
        const auto name = controller.currentFile() == juce::File() ? tr ("Workspace") : controller.currentFile().getFileNameWithoutExtension();
        const auto root = dir.getChildFile (name);
        const auto media = root.getChildFile ("Medien");
        media.createDirectory();

        // Dateien sammeln (ohne Doppelte), dann kopieren – mit Fortschrittsfenster
        std::map<std::string, juce::File> mapping;
        {
            app::ShowController::Guard g (controller.modelLock());
            controller.workspace().forEach ([&] (Cue& c)
            {
                const std::string& p = c.type == CueType::Audio ? c.audio.file : c.type == CueType::Video ? c.video.file : c.type == CueType::MidiFile ? c.midiFile.file : std::string();
                if (p.empty() || mapping.count (p)) return;
                const juce::File src (juce::String::fromUTF8 (p.c_str()));
                if (! src.existsAsFile()) return;
                mapping[p] = media.getNonexistentChildFile (src.getFileNameWithoutExtension(), src.getFileExtension(), false);
            });
            // Masken der Video-Ausgänge gehören auch dazu
            for (auto& st : controller.workspace().settings.stages)
                for (auto& o : st.outputs)
                {
                    const juce::File src (juce::String::fromUTF8 (o.mask.c_str()));
                    if (o.mask.empty() || mapping.count (o.mask) || ! src.existsAsFile()) continue;
                    mapping[o.mask] = media.getNonexistentChildFile (src.getFileNameWithoutExtension(), src.getFileExtension(), false);
                }
        }
        struct Copier : juce::ThreadWithProgressWindow
        {
            std::map<std::string, juce::File> m;
            int failed = 0;
            std::function<void (Copier&, bool)> done;
            Copier() : juce::ThreadWithProgressWindow (tr ("Medien werden kopiert …"), true, true) {}
            void run () override
            {
                int i = 0;
                for (auto& [src, dst] : m)
                {
                    if (threadShouldExit()) return;
                    setProgress ((double) i++ / (double) std::max<size_t> (1, m.size()));
                    setStatusMessage (dst.getFileName());
                    if (! juce::File (juce::String::fromUTF8 (src.c_str())).copyFileTo (dst)) ++failed;
                }
            }
            void threadComplete (bool cancelled) override { if (done) done (*this, cancelled); }
        };
        auto copier = std::make_unique<Copier>();
        copier->m = mapping;
        copier->done = [this, root, name] (Copier& cp, bool cancelled)
        {
            if (cancelled) return;
            auto map = cp.m;
            const int failed = cp.failed;
            controller.edit (tr ("Workspace sammeln"), [&map] (Workspace& w)
            {
                w.forEach ([&] (Cue& c)
                {
                    std::string* path = c.type == CueType::Audio ? &c.audio.file : c.type == CueType::Video ? &c.video.file : c.type == CueType::MidiFile ? &c.midiFile.file : nullptr;
                    if (path == nullptr) return;
                    auto it = map.find (*path);
                    if (it != map.end()) *path = it->second.getFullPathName().toStdString();
                });
                for (auto& st : w.settings.stages)
                    for (auto& o : st.outputs)
                        if (auto it = map.find (o.mask); it != map.end()) o.mask = it->second.getFullPathName().toStdString();
            });
            juce::String err;
            if (! controller.saveAs (root.getChildFile (name + ".avcs"), err))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("Speichern fehlgeschlagen"), err);
            controller.log (tr ("Workspace gesammelt: ") + root.getFullPathName() + " (" + juce::String ((int) map.size()) + tr (" Dateien, ")
                            + juce::String (failed) + tr (" Fehler)"));
        };
        copier->launchThread();
        progress = std::move (copier);
    });
}

StatusWindow::StatusWindow (app::ShowController& c)
    : juce::DocumentWindow (tr ("Status"), colours::panel, juce::DocumentWindow::closeButton)
{
    setUsingNativeTitleBar (true);
    setContentOwned (new StatusComponent (c), true);
    setResizable (true, false);
    centreWithSize (760, 560);
}
} // namespace avc::ui
