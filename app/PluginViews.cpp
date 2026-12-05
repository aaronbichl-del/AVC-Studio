// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginViews.h"

namespace avc::ui
{
namespace
{
    juce::String u8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }

    // Fenster mit der Oberfläche eines Plugins; beim Schließen wird der Zustand gespeichert
    class PluginEditorWindow : public juce::DocumentWindow
    {
    public:
        PluginEditorWindow (std::shared_ptr<app::PluginChain> c, size_t i, std::function<void (std::string)> onClose)
            : juce::DocumentWindow (u8 (c->config.size() > i ? c->config[i].name : std::string()), colours::background, juce::DocumentWindow::closeButton),
              chain (std::move (c)), index (i), closed (std::move (onClose))
        {
            setUsingNativeTitleBar (true);
            auto& p = *chain->pluginForSlot ((int) index);
            juce::AudioProcessorEditor* ed = p.hasEditor() ? p.createEditorIfNeeded() : nullptr;
            if (ed != nullptr) setContentOwned (ed, true);
            else setContentOwned (new juce::GenericAudioProcessorEditor (p), true);
            setResizable (true, false);
            centreWithSize (getWidth(), getHeight());
            setVisible (true);
        }
        ~PluginEditorWindow() override { clearContentComponent(); }
        void closeButtonPressed () override
        {
            const auto state = chain->stateOf (index);
            clearContentComponent(); // Editor vor dem Plugin schließen
            auto cb = std::move (closed);
            delete this;              // Fenster gehört sich selbst
            if (cb) cb (state);
        }

    private:
        std::shared_ptr<app::PluginChain> chain;
        size_t index;
        std::function<void (std::string)> closed;
    };
}

struct EffectsEditor::Row : juce::Component
{
    juce::Label name;
    juce::ToggleButton bypass { juce::String::fromUTF8 ("umgehen") };
    juce::TextButton edit { juce::String::fromUTF8 ("Bearbeiten") }, up { juce::String::fromUTF8 ("▲") }, remove { juce::String::fromUTF8 ("Entfernen") };
    Row ()
    {
        name.setColour (juce::Label::textColourId, colours::text);
        for (juce::Component* c : { (juce::Component*) &name, (juce::Component*) &bypass, (juce::Component*) &edit, (juce::Component*) &up, (juce::Component*) &remove })
            addAndMakeVisible (c);
    }
    void resized () override
    {
        auto r = getLocalBounds().reduced (0, 2);
        remove.setBounds (r.removeFromRight (90)); r.removeFromRight (4);
        up.setBounds (r.removeFromRight (30)); r.removeFromRight (4);
        edit.setBounds (r.removeFromRight (96)); r.removeFromRight (8);
        bypass.setBounds (r.removeFromRight (96));
        name.setBounds (r);
    }
};

EffectsEditor::EffectsEditor (app::ShowController& c, GetFn g, SetFn s, CueId id)
    : controller (c), get (std::move (g)), set (std::move (s)), cue (std::move (id))
{
    add.onClick = [this] { addEffect(); };
    addAndMakeVisible (add);
    empty.setText (tr ("Keine Effekte"), juce::dontSendNotification);
    empty.setColour (juce::Label::textColourId, colours::textDim);
    addAndMakeVisible (empty);
}

EffectsEditor::~EffectsEditor() = default;

int EffectsEditor::preferredHeight () const { return 36 + std::max (1, (int) slots.size()) * 32; }

void EffectsEditor::reload ()
{
    auto now = get();
    if (now == slots && rows.size() == slots.size() && ! (rows.empty() && ! empty.isVisible()))
    {
        for (auto& r : rows) r->setEnabled (! controller.showMode);
        add.setEnabled (! controller.showMode);
        return; // unverändert: Zeilen behalten (auch während ein Knopf gerade klickt)
    }
    slots = std::move (now);
    rows.clear();
    for (size_t i = 0; i < slots.size(); ++i)
    {
        auto r = std::make_unique<Row>();
        r->name.setText (juce::String ((int) i + 1) + ".  " + u8 (slots[i].name), juce::dontSendNotification);
        r->bypass.setToggleState (slots[i].bypass, juce::dontSendNotification);
        r->bypass.onClick = [this, i, b = &r->bypass]
        {
            auto s = slots;
            s[i].bypass = b->getToggleState();
            set (s, tr ("Effekt umgehen"));
        };
        r->edit.onClick = [this, i] { openEditor (i); };
        r->up.setEnabled (i > 0);
        r->up.onClick = [this, i]
        {
            auto s = slots;
            std::swap (s[i], s[i - 1]);
            set (s, tr ("Effekt verschieben"));
        };
        r->remove.onClick = [this, i]
        {
            auto s = slots;
            s.erase (s.begin() + (long) i);
            set (s, tr ("Effekt entfernen"));
        };
        r->setEnabled (! controller.showMode);
        addAndMakeVisible (*r);
        rows.push_back (std::move (r));
    }
    empty.setVisible (slots.empty());
    add.setEnabled (! controller.showMode);
    setSize (getWidth(), preferredHeight());
    resized();
}

void EffectsEditor::resized ()
{
    auto r = getLocalBounds();
    add.setBounds (r.removeFromBottom (30).removeFromLeft (200));
    r.removeFromBottom (6);
    empty.setBounds (r.removeFromTop (28));
    for (auto& row : rows) row->setBounds (r.removeFromTop (32));
}

void EffectsEditor::paint (juce::Graphics&) {}

void EffectsEditor::addEffect ()
{
    const auto list = controller.plugins().effects();
    if (list.empty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, tr ("Effekt hinzufügen"),
            tr ("Noch keine Plugins bekannt. Unter Einstellungen → Plugins nach VST3-Effekten suchen."));
        return;
    }
    juce::PopupMenu m;
    std::map<juce::String, juce::PopupMenu> byMaker;
    for (size_t i = 0; i < list.size(); ++i)
        byMaker[list[i].manufacturerName.isEmpty() ? tr ("Unbekannt") : list[i].manufacturerName].addItem ((int) i + 1, list[i].name);
    for (auto& [maker, sub] : byMaker) m.addSubMenu (maker, sub);
    m.showMenuAsync ({}, [this, list] (int r)
    {
        if (r <= 0) return;
        const auto& d = list[(size_t) r - 1];
        auto s = slots;
        s.push_back ({ d.createIdentifierString().toStdString(), d.name.toStdString(), {}, false });
        set (s, tr ("Effekt hinzufügen"));
    });
}

void EffectsEditor::openEditor (size_t index)
{
    auto chain = controller.editorChain (cue);
    if (chain == nullptr || chain->config != slots || chain->pluginForSlot ((int) index) == nullptr)
    {
        // Kette wird gerade (neu) gebaut oder ein Plugin fehlt
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, tr ("Effekt"),
            tr ("Das Plugin ist nicht geladen (fehlt es auf diesem Rechner?). Siehe Status und Protokoll."));
        return;
    }
    const auto expected = slots;
    new PluginEditorWindow (chain, index, [this, index, expected, safe = juce::Component::SafePointer<EffectsEditor> (this)] (std::string state)
    {
        if (safe == nullptr) return;
        auto s = get();
        if (s.size() != expected.size() || index >= s.size()) return; // inzwischen geändert
        s[index].state = state;
        set (s, tr ("Effekt einstellen"));
    });
}

// ------------------------------------------------------------------------- Plugin-Suche

std::unique_ptr<juce::Component> makePluginListPage (app::ShowController& controller)
{
    struct Page : juce::Component, juce::ChangeListener
    {
        ~Page() override { controller.removeChangeListener (this); }
        void changeListenerCallback (juce::ChangeBroadcaster*) override { master->reload(); resized(); }
        explicit Page (app::ShowController& c)
            : controller (c),
              list (c.plugins().formats, c.plugins().known,
                    c.plugins().listFile().getSiblingFile ("plugin-scan-absturz.txt"), nullptr, false)
        {
            addAndMakeVisible (list);
            hint.setText (tr ("„Optionen“ → „Nach neuen Plugins suchen“ durchsucht die VST3-Ordner. Ausgangs-Effekte gelten für alle Geräteausgänge."),
                          juce::dontSendNotification);
            hint.setColour (juce::Label::textColourId, colours::textDim);
            addAndMakeVisible (hint);
            caption.setText (tr ("Ausgangs-Effekte (alle Geräteausgänge)"), juce::dontSendNotification);
            addAndMakeVisible (caption);
            master = std::make_unique<EffectsEditor> (c,
                [&c] { app::ShowController::Guard g (c.modelLock()); return c.workspace().settings.masterEffects; },
                [&c] (const std::vector<EffectSlot>& s, const juce::String& label) { c.edit (label, [s] (Workspace& w) { w.settings.masterEffects = s; }); },
                CueId {});
            addAndMakeVisible (*master);
            master->reload();
            c.addChangeListener (this);
        }
        void resized () override
        {
            auto r = getLocalBounds().reduced (12);
            hint.setBounds (r.removeFromTop (24));
            auto bottom = r.removeFromBottom (master->preferredHeight() + 30);
            caption.setBounds (bottom.removeFromTop (26));
            master->setBounds (bottom);
            r.removeFromBottom (8);
            list.setBounds (r);
        }
        void visibilityChanged () override { if (isVisible()) { master->reload(); resized(); } }

        app::ShowController& controller;
        juce::PluginListComponent list;
        juce::Label hint, caption;
        std::unique_ptr<EffectsEditor> master;
    };
    return std::make_unique<Page> (controller);
}
} // namespace avc::ui
