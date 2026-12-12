// SPDX-License-Identifier: AGPL-3.0-or-later
#include "MacroWindow.h"

#include "Props.h"
#include "Selection.h"
#include "ShowController.h"
#include "Theme.h"

#include <algorithm>

namespace avc::ui
{
namespace
{
juce::String utf (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
} // namespace

class MacroWindow::Content : public juce::Component, private juce::ChangeListener, private juce::ListBoxModel
{
public:
    Content (app::ShowController& c, Selection& s) : controller (c), selection (s), steps (*this)
    {
        list.setModel (this);
        list.setRowHeight (44);
        list.setColour (juce::ListBox::backgroundColourId, colours::panel);
        addAndMakeVisible (list);

        auto button = [this] (juce::TextButton& b, const juce::String& text, const juce::String& tip, std::function<void()> fn)
        {
            b.setButtonText (text);
            b.setTooltip (tip);
            b.setWantsKeyboardFocus (false);
            b.onClick = std::move (fn);
            addAndMakeVisible (b);
        };
        button (addButton, tr ("+ Macro"), tr ("Neues Macro anlegen"), [this] { addMacro (false); });
        button (duplicateButton, tr ("Duplizieren"), tr ("Gewähltes Macro kopieren"), [this] { addMacro (true); });
        button (removeButton, tr ("Entfernen"), tr ("Gewähltes Macro löschen (Spielplan-Termine verlieren es)"), [this] { removeMacro(); });
        button (addSelected, tr ("+ Ausgewählte Cues"),
                tr ("Die in der Cue-Liste ausgewählten Cues hinzufügen (zunächst „Auslassen“)"), [this] { addSelectedCues(); });
        button (applyButton, tr ("Jetzt anwenden"),
                tr ("Macro sofort anwenden: Cues ein- bzw. ausschalten (rückgängig machbar). Der Spielplan macht das beim Showstart automatisch."),
                [this] { if (! selectedId.empty()) controller.applyMacro (selectedId); });

        nameProp = page.add (std::make_unique<TextProp> (tr ("Name"),
            [this] { auto* m = current(); return m ? utf (m->name) : juce::String(); },
            [this] (const juce::String& t)
            {
                const auto name = t.trim().toStdString();
                change (tr ("Macro umbenennen"), [name] (Macro& m) { m.name = name; });
                return true;
            }));
        addAndMakeVisible (page);
        addAndMakeVisible (steps);

        hint.setFont (uiFont (13.0f));
        hint.setColour (juce::Label::textColourId, colours::textDim);
        hint.setJustificationType (juce::Justification::topLeft);
        hint.setText (tr ("Ein Macro legt fest, welche Cues an einem Tag gespielt oder ausgelassen werden – ohne die Liste umzubauen. "
                          "Ausgelassene Cues werden deaktiviert, der Playhead springt nach GO über sie hinweg.\n"
                          "Beim Anwenden werden zuerst alle Cues, die in irgendeinem Macro vorkommen, wieder eingeschaltet. "
                          "Ein leeres Macro (z. B. „Normal“) spielt also alles. Im Spielplan wählst du das Macro je Termin "
                          "oder per Rechtsklick für einzelne Tage."),
                      juce::dontSendNotification);
        addAndMakeVisible (hint);

        controller.addChangeListener (this);
        refresh();
        if (! macros.empty()) select (macros.front().id);
        setSize (1000, 680);
    }

    ~Content () override { controller.removeChangeListener (this); }

    // --------------------------------------------------------- Daten

    const Macro* current () const
    {
        for (auto& m : macros)
            if (m.id == selectedId) return &m;
        return nullptr;
    }

    juce::String cueLabel (const CueId& id) const
    {
        for (auto& [cid, text] : cueNames)
            if (cid == id) return text;
        return tr ("(gelöschter Cue)");
    }

    void change (const juce::String& label, std::function<void (Macro&)> fn)
    {
        if (controller.showMode || selectedId.empty()) return;
        const auto id = selectedId;
        controller.edit (label, [id, fn] (Workspace& w)
        {
            for (auto& m : w.settings.macros)
                if (m.id == id) fn (m);
        });
        refresh();
    }

    void refresh ()
    {
        {
            app::ShowController::Guard g (controller.modelLock());
            macros = controller.workspace().settings.macros;
            cueNames.clear();
            controller.workspace().forEach ([&] (Cue& c)
            {
                if (c.type == CueType::CueList || c.type == CueType::CueCart) return;
                const auto n = utf (c.number);
                cueNames.push_back ({ c.id, (n.isEmpty() ? juce::String() : n + "  ") + utf (c.displayName()) });
            });
        }
        if (current() == nullptr) selectedId.clear();
        list.updateContent();
        list.repaint();
        page.reloadAll();
        const bool editable = current() != nullptr && ! controller.showMode;
        page.setEditable (editable);
        for (auto* b : { &duplicateButton, &removeButton, &addSelected }) b->setEnabled (editable);
        applyButton.setEnabled (current() != nullptr);
        addButton.setEnabled (! controller.showMode);
        steps.refresh();
        resized();
        repaint();
    }

    void select (const std::string& id)
    {
        selectedId = id;
        for (int i = 0; i < (int) macros.size(); ++i)
            if (macros[(size_t) i].id == id) list.selectRow (i, false, true);
        refresh();
    }

    void addMacro (bool duplicate)
    {
        if (controller.showMode) return;
        Macro m;
        if (duplicate && current() != nullptr)
        {
            m = *current();
            m.name += " (Kopie)";
        }
        else
            m.name = (macros.empty() ? tr ("Normal") : tr ("Macro ") + juce::String ((int) macros.size() + 1)).toStdString();
        m.id = makeId();
        const auto id = m.id;
        controller.edit (tr ("Macro anlegen"), [m] (Workspace& w) { w.settings.macros.push_back (m); });
        refresh();
        select (id);
    }

    void removeMacro ()
    {
        if (controller.showMode || selectedId.empty()) return;
        const auto id = selectedId;
        controller.edit (tr ("Macro entfernen"), [id] (Workspace& w)
        {
            auto& ms = w.settings.macros;
            std::vector<Macro> keep;
            for (auto& m : ms) if (m.id != id) keep.push_back (m);
            ms = keep;
            // Spielplan-Verweise lösen
            for (auto& e : w.settings.schedule)
            {
                if (e.macro == id) e.macro.clear();
                for (auto& [d, mid] : e.dayMacros)
                    if (mid == id) mid.clear();
            }
        });
        selectedId.clear();
        refresh();
        if (! macros.empty()) select (macros.front().id);
    }

    void addSelectedCues ()
    {
        std::vector<CueId> ids;
        {
            app::ShowController::Guard g (controller.modelLock());
            for (auto& id : selection.cues())
                if (const Cue* c = controller.workspace().find (id))
                    if (c->type != CueType::CueList && c->type != CueType::CueCart) ids.push_back (id);
        }
        if (ids.empty())
        {
            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, tr ("Keine Cues ausgewählt"),
                                                    tr ("Wähle zuerst in der Cue-Liste die Cues aus, die an diesem Tag anders laufen sollen."));
            return;
        }
        change (tr ("Cues zum Macro hinzufügen"), [ids] (Macro& m)
        {
            for (auto& id : ids)
            {
                bool known = false;
                for (auto& st : m.steps) known = known || st.cue == id;
                if (! known) m.steps.push_back ({ id, false });
            }
        });
    }

    // --------------------------------------------------------- Darstellung

    void paint (juce::Graphics& g) override
    {
        g.fillAll (colours::background);
        drawCard (g, listCard.toFloat(), 10.0f);
        drawCard (g, editCard.toFloat(), 10.0f);
        drawCaption (g, tr ("Macros"), listCard.withHeight (34).reduced (14, 0));
        if (current() != nullptr) drawCaption (g, tr ("Cues in diesem Macro"), stepsCaption);
        if (current() == nullptr)
        {
            g.setColour (colours::textDim);
            g.setFont (uiFont (15.0f));
            g.drawText (tr ("Links ein Macro wählen oder mit „+ Macro“ anlegen"), editCard.reduced (20), juce::Justification::centred);
        }
    }

    void resized () override
    {
        auto r = getLocalBounds().reduced (10);
        listCard = r.removeFromLeft (290);
        r.removeFromLeft (10);
        editCard = r;

        auto l = listCard.reduced (10).withTrimmedTop (28);
        auto b = l.removeFromBottom (30);
        addButton.setBounds (b.removeFromLeft (86));
        b.removeFromLeft (6);
        duplicateButton.setBounds (b.removeFromLeft (92));
        b.removeFromLeft (6);
        removeButton.setBounds (b);
        list.setBounds (l.withTrimmedBottom (8));

        auto e = editCard.reduced (14);
        page.setBounds (e.removeFromTop (page.requiredHeight()));
        e.removeFromTop (8);
        hint.setBounds (e.removeFromBottom (92));
        e.removeFromBottom (8);
        auto buttons = e.removeFromBottom (32);
        addSelected.setBounds (buttons.removeFromLeft (180));
        applyButton.setBounds (buttons.removeFromRight (150));
        e.removeFromBottom (8);
        stepsCaption = e.removeFromTop (26).withTrimmedLeft (4);
        steps.setBounds (e);

        const bool has = current() != nullptr;
        for (juce::Component* c : { (juce::Component*) &page, (juce::Component*) &steps, (juce::Component*) &hint,
                                    (juce::Component*) &addSelected, (juce::Component*) &applyButton })
            c->setVisible (has);
    }

    // --------------------------------------------------------- Liste der Macros

    int getNumRows () override { return (int) macros.size(); }

    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool selected) override
    {
        if (row < 0 || row >= (int) macros.size()) return;
        const auto& m = macros[(size_t) row];
        auto r = juce::Rectangle<int> (0, 0, w, h).reduced (2, 2);
        g.setColour (selected ? colours::standbyRow : colours::panelLight);
        g.fillRoundedRectangle (r.toFloat(), 6.0f);
        if (selected)
        {
            g.setColour (colours::accent);
            g.drawRoundedRectangle (r.toFloat().reduced (0.5f), 6.0f, 1.0f);
        }
        r.reduce (12, 4);
        g.setColour (colours::text);
        g.setFont (uiFont (15.0f, Weight::Medium));
        g.drawText (m.name.empty() ? tr ("(ohne Namen)") : utf (m.name), r.removeFromTop (r.getHeight() / 2 + 2), juce::Justification::bottomLeft, true);
        const auto skip = std::count_if (m.steps.begin(), m.steps.end(), [] (const MacroStep& s) { return ! s.play; });
        g.setColour (colours::textDim);
        g.setFont (uiFont (12.5f));
        g.drawText (m.steps.empty() ? tr ("alles spielen")
                                    : juce::String ((int) skip) + tr (" ausgelassen, ") + juce::String ((int) m.steps.size() - (int) skip) + tr (" gespielt"),
                    r, juce::Justification::topLeft, true);
    }

    void selectedRowsChanged (int row) override
    {
        if (row >= 0 && row < (int) macros.size() && macros[(size_t) row].id != selectedId)
            select (macros[(size_t) row].id);
    }

    void changeListenerCallback (juce::ChangeBroadcaster*) override { refresh(); }

    // --------------------------------------------------------- Cues im Macro

    class Steps : public juce::Component, private juce::ListBoxModel
    {
    public:
        explicit Steps (Content& o) : owner (o)
        {
            box.setModel (this);
            box.setRowHeight (36);
            box.setColour (juce::ListBox::backgroundColourId, colours::panel);
            box.setWantsKeyboardFocus (false);
            addAndMakeVisible (box);
        }
        void refresh () { box.updateContent(); box.repaint(); box.setVisible (getNumRows() > 0); repaint(); }
        void resized () override { box.setBounds (getLocalBounds()); }
        void paint (juce::Graphics& g) override
        {
            const auto* m = owner.current();
            if (m != nullptr && m->steps.empty())
            {
                g.setColour (colours::textFaint);
                g.setFont (uiFont (14.0f));
                g.drawText (tr ("Noch keine Cues – in der Cue-Liste auswählen und „+ Ausgewählte Cues“ drücken"),
                            getLocalBounds().reduced (12), juce::Justification::centred);
            }
        }

        int getNumRows () override { auto* m = owner.current(); return m ? (int) m->steps.size() : 0; }

        void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool) override
        {
            auto* m = owner.current();
            if (m == nullptr || row < 0 || row >= (int) m->steps.size()) return;
            const auto& s = m->steps[(size_t) row];
            auto r = juce::Rectangle<int> (0, 0, w, h).reduced (2, 2);
            g.setColour (colours::panelLight);
            g.fillRoundedRectangle (r.toFloat(), 5.0f);
            r.reduce (10, 3);
            auto del = r.removeFromRight (28);
            r.removeFromRight (8);
            auto skipBox = r.removeFromRight (96);
            auto playBox = r.removeFromRight (96);
            auto pill = [&] (juce::Rectangle<int> b, const juce::String& text, bool on, juce::Colour c)
            {
                g.setColour (on ? c : colours::panel);
                g.fillRoundedRectangle (b.toFloat().reduced (2.0f, 2.0f), 5.0f);
                g.setColour (on ? juce::Colour (0xff15110a) : colours::textDim);
                g.setFont (uiFont (13.0f, on ? Weight::Bold : Weight::Regular));
                g.drawText (text, b, juce::Justification::centred);
            };
            pill (playBox, tr ("Spielen"), s.play, juce::Colour (0xff4ade80));
            pill (skipBox, tr ("Auslassen"), ! s.play, colours::panic.withAlpha (0.9f));
            g.setColour (colours::textDim);
            g.setFont (uiFont (16.0f));
            g.drawText (juce::String::fromUTF8 ("×"), del, juce::Justification::centred);
            g.setColour (s.play ? colours::text : colours::textDim);
            g.setFont (uiFont (14.5f));
            g.drawText (owner.cueLabel (s.cue), r, juce::Justification::centredLeft, true);
        }

        void listBoxItemClicked (int row, const juce::MouseEvent& e) override
        {
            auto* m = owner.current();
            if (m == nullptr || row < 0 || row >= (int) m->steps.size()) return;
            const int w = box.getVisibleRowWidth();
            const int x = e.x;
            const int delLeft = w - 12 - 28, skipLeft = delLeft - 8 - 96, playLeft = skipLeft - 96;
            const auto id = m->steps[(size_t) row].cue;
            if (x >= delLeft)
                owner.change (tr ("Cue aus Macro entfernen"), [id] (Macro& mm)
                {
                    std::vector<MacroStep> keep;
                    for (auto& st : mm.steps) if (st.cue != id) keep.push_back (st);
                    mm.steps = keep;
                });
            else if (x >= skipLeft)
                owner.change (tr ("Cue auslassen"), [id] (Macro& mm) { for (auto& s : mm.steps) if (s.cue == id) s.play = false; });
            else if (x >= playLeft)
                owner.change (tr ("Cue spielen"), [id] (Macro& mm) { for (auto& s : mm.steps) if (s.cue == id) s.play = true; });
        }

    private:
        Content& owner;
        juce::ListBox box;
    };

    app::ShowController& controller;
    Selection& selection;
    std::vector<Macro> macros;
    std::vector<std::pair<CueId, juce::String>> cueNames;
    std::string selectedId;
    juce::ListBox list;
    juce::TextButton addButton, duplicateButton, removeButton, addSelected, applyButton;
    PropPage page { 1 };
    TextProp* nameProp = nullptr;
    Steps steps;
    juce::Label hint;
    juce::Rectangle<int> listCard, editCard, stepsCaption;
};

MacroWindow::MacroWindow (app::ShowController& c, Selection& s)
    : juce::DocumentWindow (tr ("Macros"), colours::background, juce::DocumentWindow::closeButton)
{
    setUsingNativeTitleBar (true);
    setContentOwned (new Content (c, s), true);
    setResizable (true, false);
    setResizeLimits (860, 560, 3000, 2000);
    centreWithSize (getWidth(), getHeight());
}
} // namespace avc::ui
