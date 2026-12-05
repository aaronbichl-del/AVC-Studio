// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ToolWindows.h"

#include <avc/CueTools.h>

namespace avc::ui
{
namespace
{
    juce::String u8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

    // =================================================================== Suchen

    class FindContent : public juce::Component, private juce::ListBoxModel
    {
    public:
        FindContent (app::ShowController& c, std::function<void (const CueId&, const CueId&)> revealFn)
            : controller (c), onReveal (std::move (revealFn))
        {
            for (auto* l : { &findLabel, &replaceLabel }) { l->setColour (juce::Label::textColourId, colours::textDim); addAndMakeVisible (*l); }
            search.setTextToShowWhenEmpty (tr ("Nummer, Name, Notizen oder Datei …"), colours::textDim);
            search.onTextChange = [this] { update(); };
            search.onReturnKey = [this] { if (! results.empty()) reveal (0); };
            addAndMakeVisible (search);
            replaceWith.setTextToShowWhenEmpty (tr ("Ersetzen durch …"), colours::textDim);
            addAndMakeVisible (replaceWith);
            for (auto* b : { &byNumber, &byName, &byNotes, &byFile })
            {
                b->setToggleState (true, juce::dontSendNotification);
                b->onClick = [this] { update(); };
                addAndMakeVisible (*b);
            }
            replaceAll.onClick = [this] { doReplace(); };
            addAndMakeVisible (replaceAll);
            list.setModel (this);
            list.setRowHeight (26);
            list.setColour (juce::ListBox::backgroundColourId, colours::panel);
            addAndMakeVisible (list);
            info.setColour (juce::Label::textColourId, colours::textDim);
            addAndMakeVisible (info);
            setSize (560, 460);
        }

        void focus () { search.grabKeyboardFocus(); search.selectAll(); update(); }

        void resized () override
        {
            auto r = getLocalBounds().reduced (12);
            auto row = r.removeFromTop (28);
            findLabel.setBounds (row.removeFromLeft (80));
            search.setBounds (row);
            r.removeFromTop (6);
            row = r.removeFromTop (24);
            row.removeFromLeft (80);
            for (auto* b : { &byNumber, &byName, &byNotes, &byFile }) b->setBounds (row.removeFromLeft (100));
            r.removeFromTop (6);
            row = r.removeFromTop (28);
            replaceLabel.setBounds (row.removeFromLeft (80));
            replaceAll.setBounds (row.removeFromRight (130));
            row.removeFromRight (6);
            replaceWith.setBounds (row);
            r.removeFromTop (10);
            info.setBounds (r.removeFromBottom (22));
            list.setBounds (r);
        }

        void paint (juce::Graphics& g) override { g.fillAll (colours::background); }

    private:
        struct Hit
        {
            CueId list, cue;
            juce::String text;
        };

        unsigned fields () const
        {
            return (byNumber.getToggleState() ? SearchNumber : 0u) | (byName.getToggleState() ? SearchName : 0u)
                   | (byNotes.getToggleState() ? SearchNotes : 0u) | (byFile.getToggleState() ? SearchFile : 0u);
        }

        void update ()
        {
            results.clear();
            const auto needle = search.getText().trim().toStdString();
            {
                app::ShowController::Guard g (controller.modelLock());
                for (auto& l : controller.workspace().lists)
                {
                    std::function<void (Cue&)> walk = [&] (Cue& c)
                    {
                        if (cueMatches (c, needle, fields()))
                            results.push_back ({ l->id, c.id, u8 (c.number).paddedRight (' ', 6) + "  " + u8 (c.name.empty() ? std::string (displayName (c.type)) : c.name)
                                                                 + juce::String::fromUTF8 ("   · ") + u8 (l->name) });
                        for (auto& ch : c.children) walk (*ch);
                    };
                    for (auto& ch : l->children) walk (*ch);
                }
            }
            list.updateContent();
            list.repaint();
            info.setText (needle.empty() ? juce::String() : juce::String ((int) results.size()) + tr (" Treffer – Doppelklick zeigt den Cue"), juce::dontSendNotification);
        }

        void doReplace ()
        {
            const auto find = search.getText().trim().toStdString();
            const auto with = replaceWith.getText().toStdString();
            if (find.empty() || controller.showMode) return;
            const unsigned f = fields() & (SearchName | SearchNotes);
            int count = 0;
            controller.edit (tr ("Ersetzen"), [&] (Workspace& w) { w.forEach ([&] (Cue& c) { count += replaceInCue (c, find, with, f); }); });
            info.setText (juce::String (count) + tr (" Ersetzungen (nur Name und Notizen)"), juce::dontSendNotification);
            update();
        }

        void reveal (int row)
        {
            if (row >= 0 && row < (int) results.size() && onReveal)
                onReveal (results[(size_t) row].list, results[(size_t) row].cue);
        }

        int getNumRows () override { return (int) results.size(); }
        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
        {
            if (row < 0 || row >= (int) results.size()) return;
            if (selected) { g.setColour (colours::accent.withAlpha (0.28f)); g.fillRect (0, 0, w, h); }
            g.setColour (colours::text);
            g.setFont (uiFont (14.0f));
            g.drawText (results[(size_t) row].text, 8, 0, w - 16, h, juce::Justification::centredLeft);
        }
        void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override { reveal (row); }
        void returnKeyPressed (int row) override { reveal (row); }

        app::ShowController& controller;
        std::function<void (const CueId&, const CueId&)> onReveal;
        juce::Label findLabel { {}, tr ("Suchen") }, replaceLabel { {}, tr ("Ersetzen") }, info;
        juce::TextEditor search, replaceWith;
        juce::ToggleButton byNumber { tr ("Nummer") }, byName { tr ("Name") }, byNotes { tr ("Notizen") }, byFile { tr ("Datei") };
        juce::TextButton replaceAll { tr ("Alle ersetzen") };
        juce::ListBox list;
        std::vector<Hit> results;
    };

    // =================================================================== Launcher

    class LauncherContent : public juce::Component
    {
    public:
        LauncherContent (app::ShowController& c, std::function<void (const CueId&, const CueId&, bool)> launchFn)
            : controller (c), onLaunch (std::move (launchFn))
        {
            input.setFont (monoFont (26.0f));
            input.setJustification (juce::Justification::centred);
            input.setTextToShowWhenEmpty (tr ("Cue-Nummer"), colours::textDim);
            input.onReturnKey = [this] { launch (juce::ModifierKeys::currentModifiers.isShiftDown()); };
            input.onEscapeKey = [this] { if (auto* w = findParentComponentOfClass<juce::DocumentWindow>()) w->setVisible (false); };
            input.onTextChange = [this] { lookup (); };
            addAndMakeVisible (input);
            hint.setJustificationType (juce::Justification::centred);
            hint.setColour (juce::Label::textColourId, colours::textDim);
            addAndMakeVisible (hint);
            setSize (360, 110);
            lookup();
        }

        void focus () { input.grabKeyboardFocus(); input.selectAll(); }
        void resized () override
        {
            auto r = getLocalBounds().reduced (12);
            input.setBounds (r.removeFromTop (48));
            hint.setBounds (r);
        }
        void paint (juce::Graphics& g) override { g.fillAll (colours::background); }

    private:
        bool find (CueId& list, CueId& cue)
        {
            const auto number = input.getText().trim().toStdString();
            if (number.empty()) return false;
            app::ShowController::Guard g (controller.modelLock());
            for (auto& l : controller.workspace().lists)
            {
                std::function<bool (Cue&)> walk = [&] (Cue& c)
                {
                    if (c.number == number) { list = l->id; cue = c.id; return true; }
                    for (auto& ch : c.children) if (walk (*ch)) return true;
                    return false;
                };
                for (auto& ch : l->children) if (walk (*ch)) return true;
            }
            return false;
        }

        void lookup ()
        {
            CueId l, c;
            juce::String text = tr ("Enter = Standby setzen · Umschalt+Enter = starten");
            if (find (l, c))
            {
                app::ShowController::Guard g (controller.modelLock());
                if (const Cue* cue = controller.workspace().find (c))
                    text = u8 (cue->name.empty() ? std::string (displayName (cue->type)) : cue->name);
            }
            else if (input.getText().trim().isNotEmpty())
                text = tr ("Keine Cue mit dieser Nummer");
            hint.setText (text, juce::dontSendNotification);
        }

        void launch (bool start)
        {
            CueId l, c;
            if (! find (l, c)) return;
            onLaunch (l, c, start);
            if (auto* w = findParentComponentOfClass<juce::DocumentWindow>()) w->setVisible (false);
        }

        app::ShowController& controller;
        std::function<void (const CueId&, const CueId&, bool)> onLaunch;
        juce::TextEditor input;
        juce::Label hint;
    };

    // =================================================================== Eigenschaften einfügen

    class PastePropsContent : public juce::Component
    {
    public:
        explicit PastePropsContent (std::function<void (unsigned)> d) : done (std::move (d))
        {
            const std::pair<const char*, unsigned> groups[] = {
                { "Grundlagen (Pre-/Post-Wait, Continue, Farbe)", PropBasics },
                { "Auslöser (Taste, MIDI, Timecode, Uhrzeit)", PropTriggers },
                { "Pegel und Matrix (inkl. Objekt-Audio)", PropLevels },
                { "Zeit und Schleifen (Start/Ende, Slices, Rate)", PropTiming },
                { "Ein-/Ausblenden im Cue", PropFades },
                { "Geometrie, Deckkraft, Stage, Ebene", PropGeometry },
                { "Video-Effekte", PropVideoFx },
                { "Fade-Form (Dauer, Kurve, Modus)", PropFadeShape },
            };
            for (auto& [label, bit] : groups)
            {
                auto b = std::make_unique<juce::ToggleButton> (tr (label));
                b->getProperties().set ("bit", (int) bit);
                b->setToggleState (bit == PropLevels, juce::dontSendNotification);
                addAndMakeVisible (*b);
                toggles.push_back (std::move (b));
            }
            ok.onClick = [this]
            {
                unsigned mask = 0;
                for (auto& t : toggles) if (t->getToggleState()) mask |= (unsigned) (int) t->getProperties()["bit"];
                close();
                if (mask != 0) done (mask);
            };
            cancel.onClick = [this] { close(); };
            addAndMakeVisible (ok);
            addAndMakeVisible (cancel);
            setSize (420, 40 + 28 * (int) toggles.size() + 50);
        }
        void resized () override
        {
            auto r = getLocalBounds().reduced (14);
            for (auto& t : toggles) t->setBounds (r.removeFromTop (28));
            auto buttons = r.removeFromBottom (32);
            ok.setBounds (buttons.removeFromRight (110));
            buttons.removeFromRight (8);
            cancel.setBounds (buttons.removeFromRight (110));
        }
        void paint (juce::Graphics& g) override { g.fillAll (colours::background); }

    private:
        void close () { if (auto* d = findParentComponentOfClass<juce::DialogWindow>()) d->exitModalState (0); }
        std::function<void (unsigned)> done;
        std::vector<std::unique_ptr<juce::ToggleButton>> toggles;
        juce::TextButton ok { tr ("Einfügen") }, cancel { tr ("Abbrechen") };
    };
} // namespace

FindWindow::FindWindow (app::ShowController& c, std::function<void (const CueId&, const CueId&)> onReveal)
    : juce::DocumentWindow (tr ("Suchen und Ersetzen"), colours::background, juce::DocumentWindow::closeButton)
{
    setUsingNativeTitleBar (true);
    setContentOwned (new FindContent (c, std::move (onReveal)), true);
    setResizable (true, false);
    centreWithSize (getWidth(), getHeight());
}

void FindWindow::focusSearch ()
{
    if (auto* c = dynamic_cast<FindContent*> (getContentComponent())) c->focus();
}

LauncherWindow::LauncherWindow (app::ShowController& c, std::function<void (const CueId&, const CueId&, bool)> onLaunch)
    : juce::DocumentWindow (tr ("Launcher"), colours::background, juce::DocumentWindow::closeButton)
{
    setUsingNativeTitleBar (true);
    setContentOwned (new LauncherContent (c, std::move (onLaunch)), true);
    setAlwaysOnTop (true);
    centreWithSize (getWidth(), getHeight());
}

void LauncherWindow::focusInput ()
{
    if (auto* c = dynamic_cast<LauncherContent*> (getContentComponent())) c->focus();
}

void showPastePropertiesDialog (juce::Component* parent, std::function<void (unsigned)> done)
{
    juce::DialogWindow::LaunchOptions o;
    o.dialogTitle = tr ("Cue-Eigenschaften einfügen");
    o.content.setOwned (new PastePropsContent (std::move (done)));
    o.componentToCentreAround = parent;
    o.dialogBackgroundColour = colours::background;
    o.useNativeTitleBar = true;
    o.resizable = false;
    o.launchAsync();
}
void askPasscode (app::ShowController& controller, const juce::String& why, std::function<void()> onOk)
{
    {
        app::ShowController::Guard g (controller.modelLock());
        if (! controller.workspace().settings.lock.isLocked()) { onOk(); return; }
    }
    auto* w = new juce::AlertWindow (tr ("Kennwort"), why, juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("code", {}, tr ("Kennwort"), true);
    w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (tr ("Abbrechen"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([&controller, w, why, onOk] (int res)
    {
        if (res != 1) return;
        bool ok;
        {
            app::ShowController::Guard g (controller.modelLock());
            ok = controller.workspace().checkPasscode (w->getTextEditorContents ("code").toStdString());
        }
        if (ok) onOk();
        else
        {
            controller.log (tr ("Falsches Kennwort eingegeben"));
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("Kennwort"), tr ("Das Kennwort ist falsch."));
        }
    }), true);
}

void showSetPasscodeDialog (app::ShowController& controller)
{
    askPasscode (controller, tr ("Bisheriges Kennwort eingeben"), [&controller]
    {
        auto* w = new juce::AlertWindow (tr ("Kennwort festlegen"),
                                         tr ("Mit Kennwort öffnet der Workspace im Show-Modus; Verlassen des Show-Modus und (wählbar) die Einstellungen "
                                             "verlangen das Kennwort. Leer lassen = Schutz entfernen."),
                                         juce::MessageBoxIconType::NoIcon);
        w->addTextEditor ("a", {}, tr ("Neues Kennwort"), true);
        w->addTextEditor ("b", {}, tr ("Wiederholen"), true);
        w->addButton ("OK", 1, juce::KeyPress (juce::KeyPress::returnKey));
        w->addButton (tr ("Abbrechen"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
        w->enterModalState (true, juce::ModalCallbackFunction::create ([&controller, w] (int res)
        {
            if (res != 1) return;
            const auto a = w->getTextEditorContents ("a"), b = w->getTextEditorContents ("b");
            if (a != b)
            {
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, tr ("Kennwort"), tr ("Die beiden Eingaben stimmen nicht überein."));
                return;
            }
            const std::string hash = a.isEmpty() ? std::string() : Workspace::hashPasscode (a.toStdString());
            controller.edit (a.isEmpty() ? tr ("Kennwortschutz entfernen") : tr ("Kennwort festlegen"),
                             [hash] (Workspace& ws) { ws.settings.lock.passcodeHash = hash; });
        }), true);
    });
}
} // namespace avc::ui
