// SPDX-License-Identifier: AGPL-3.0-or-later
#include "LightViews.h"

#include <avc/LightCommand.h>

namespace avc::ui
{
// ===================================================================== Dashboard

LightDashboard::LightDashboard (app::ShowController& c) : controller (c)
{
    storeButton.setButtonText (tr ("Als Licht-Cue speichern"));
    storeButton.onClick = [this] { storeAsCue(); };
    blackoutButton.setButtonText (tr ("Alles auf 0"));
    blackoutButton.onClick = [this]
    {
        for (auto& s : strips) controller.dmx().setLevel (s.fixture, s.param, 0.0);
    };
    addAndMakeVisible (storeButton);
    addAndMakeVisible (blackoutButton);
    viewport.setViewedComponent (&content, false);
    viewport.setScrollBarsShown (false, true);
    addAndMakeVisible (viewport);
    controller.addChangeListener (this);
    rebuild();
    startTimerHz (15);
}

LightDashboard::~LightDashboard()
{
    controller.removeChangeListener (this);
}

void LightDashboard::rebuild ()
{
    std::vector<Fixture> fx;
    {
        app::ShowController::Guard g (controller.modelLock());
        fx = controller.workspace().settings.light.fixtures;
    }
    strips.clear();
    for (auto& f : fx)
        for (auto& p : f.channels)
        {
            Strip s;
            s.fixture = f.id;
            s.param = p;
            s.label = juce::String::fromUTF8 (f.name.c_str()) + "\n" + juce::String::fromUTF8 (p.c_str());
            s.slider = std::make_unique<juce::Slider> (juce::Slider::LinearBarVertical, juce::Slider::TextBoxBelow);
            s.slider->setRange (0.0, 100.0, 1.0);
            s.slider->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 56, 20);
            s.slider->setColour (juce::Slider::trackColourId, colours::accent.withAlpha (0.75f));
            s.slider->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            const std::string fid = f.id, param = p;
            s.slider->onValueChange = [this, fid, param, sl = s.slider.get()] { controller.dmx().setLevel (fid, param, sl->getValue()); };
            content.addAndMakeVisible (*s.slider);
            s.name = std::make_unique<juce::Label> (juce::String(), s.label);
            s.name->setFont (uiFont (12.0f, Weight::Medium));
            s.name->setJustificationType (juce::Justification::centred);
            s.name->setColour (juce::Label::textColourId, colours::textDim);
            content.addAndMakeVisible (*s.name);
            strips.push_back (std::move (s));
        }
    fixtureCount = fx.size();
    resized();
    repaint();
}

void LightDashboard::timerCallback ()
{
    for (auto& s : strips)
        if (! s.slider->isMouseButtonDown())
            s.slider->setValue (std::round (controller.dmx().levelOf (s.fixture, s.param)), juce::dontSendNotification);
}

void LightDashboard::storeAsCue ()
{
    std::vector<LightLevel> levels;
    for (auto& s : strips)
        levels.push_back ({ s.fixture, s.param, s.slider->getValue() });
    controller.edit (tr ("Licht-Cue aus Dashboard"), [&] (Workspace& w)
    {
        Cue* list = nullptr;
        for (auto& l : w.lists) if (l->type == CueType::CueList) { list = l.get(); break; }
        if (list == nullptr) return;
        auto c = makeCue (CueType::Light);
        c->number = w.nextNumber (list->children.empty() ? nullptr : list->children.back().get());
        c->light.levels = levels;
        c->light.command = lightLevelsToCommand (levels, w.settings.light.fixtures);
        list->addChild (std::move (c));
    });
}

void LightDashboard::paint (juce::Graphics& g)
{
    g.fillAll (colours::panel);
    if (strips.empty())
    {
        g.setColour (colours::textDim);
        g.setFont (uiFont (15.0f));
        g.drawFittedText (tr ("Noch keine Scheinwerfer angelegt.\nEinstellungen → Licht"), getLocalBounds(), juce::Justification::centred, 2);
    }
}

void LightDashboard::resized ()
{
    auto r = getLocalBounds().reduced (10);
    auto bar = r.removeFromBottom (32);
    storeButton.setBounds (bar.removeFromLeft (220));
    bar.removeFromLeft (8);
    blackoutButton.setBounds (bar.removeFromLeft (140));
    r.removeFromBottom (8);
    viewport.setBounds (r);
    const int w = 64;
    content.setSize (std::max (r.getWidth(), (int) strips.size() * w), r.getHeight() - 12);
    for (size_t i = 0; i < strips.size(); ++i)
    {
        strips[i].name->setBounds ((int) i * w, 0, w, 32);
        strips[i].slider->setBounds ((int) i * w + 6, 34, w - 12, content.getHeight() - 34);
    }
}

LightDashboardWindow::LightDashboardWindow (app::ShowController& c)
    : juce::DocumentWindow (tr ("Licht-Dashboard"), colours::panel, juce::DocumentWindow::closeButton)
{
    setUsingNativeTitleBar (true);
    struct Content : juce::Component
    {
        explicit Content (app::ShowController& ctl) : dash (ctl) { addAndMakeVisible (dash); }
        void resized () override { dash.setBounds (getLocalBounds()); }
        LightDashboard dash;
    };
    setContentOwned (new Content (c), false);
    setResizable (true, false);
    centreWithSize (900, 420);
}

// ===================================================================== Patch-Editor

LightPatchEditor::LightPatchEditor (app::ShowController& c) : controller (c)
{
    artnet.setButtonText (tr ("Art-Net senden"));
    sacn.setButtonText (tr ("sACN (E1.31) senden"));
    hostLabel.setText (tr ("Art-Net-Ziel (IP oder Broadcast)"), juce::dontSendNotification);
    hostLabel.setColour (juce::Label::textColourId, colours::textDim);
    help.setText (tr ("Eine Zeile je Scheinwerfer:  Name; Universum; Startadresse; Kanäle\n"
                      "Beispiel:  1; 0; 1; intensity      oder      Front; 0; 10; intensity, red, green, blue"),
                  juce::dontSendNotification);
    help.setColour (juce::Label::textColourId, colours::textDim);
    host.setFont (uiFont (15.0f));
    fixtures.setMultiLine (true, false);
    fixtures.setReturnKeyStartsNewLine (true);
    fixtures.setFont (monoFont (14.0f));
    applyButton.setButtonText (tr ("Übernehmen"));
    applyButton.onClick = [this] { apply(); };
    status.setColour (juce::Label::textColourId, colours::textDim);
    for (juce::Component* comp : std::initializer_list<juce::Component*> { &artnet, &sacn, &hostLabel, &help, &status, &host, &fixtures, &applyButton })
        addAndMakeVisible (*comp);
    load();
}

void LightPatchEditor::load ()
{
    app::ShowController::Guard g (controller.modelLock());
    const auto& l = controller.workspace().settings.light;
    artnet.setToggleState (l.artnet, juce::dontSendNotification);
    sacn.setToggleState (l.sacn, juce::dontSendNotification);
    host.setText (juce::String::fromUTF8 (l.artnetHost.c_str()), false);
    juce::String t;
    for (auto& f : l.fixtures)
    {
        juce::StringArray ch;
        for (auto& c : f.channels) ch.add (juce::String::fromUTF8 (c.c_str()));
        t << juce::String::fromUTF8 (f.name.c_str()) << "; " << f.universe << "; " << f.address << "; " << ch.joinIntoString (", ") << "\n";
    }
    fixtures.setText (t, false);
}

void LightPatchEditor::apply ()
{
    std::vector<Fixture> list;
    juce::StringArray lines;
    lines.addLines (fixtures.getText());
    int n = 0;
    std::vector<Fixture> old;
    {
        app::ShowController::Guard g (controller.modelLock());
        old = controller.workspace().settings.light.fixtures;
    }
    for (auto& line : lines)
    {
        ++n;
        if (line.trim().isEmpty()) continue;
        juce::StringArray parts;
        parts.addTokens (line, ";", "");
        if (parts.size() < 3)
        {
            status.setText (tr ("Zeile ") + juce::String (n) + tr (": Name; Universum; Adresse; Kanäle erwartet"), juce::dontSendNotification);
            status.setColour (juce::Label::textColourId, colours::broken);
            return;
        }
        Fixture f;
        f.name = parts[0].trim().toStdString();
        for (auto& o : old) if (o.name == f.name) f.id = o.id; // Kennung behalten, damit Cues gültig bleiben
        f.universe = juce::jlimit (0, 32767, parts[1].trim().getIntValue());
        f.address = juce::jlimit (1, 512, parts[2].trim().getIntValue());
        f.channels.clear();
        juce::StringArray ch;
        ch.addTokens (parts.size() > 3 ? parts[3] : juce::String ("intensity"), ",", "");
        for (auto& c : ch) if (c.trim().isNotEmpty()) f.channels.push_back (c.trim().toLowerCase().toStdString());
        if (f.channels.empty()) f.channels.push_back ("intensity");
        list.push_back (f);
    }
    const bool a = artnet.getToggleState(), s = sacn.getToggleState();
    const auto h = host.getText().trim().toStdString();
    controller.edit (tr ("Licht-Patch ändern"), [&] (Workspace& w)
    {
        w.settings.light.artnet = a;
        w.settings.light.sacn = s;
        w.settings.light.artnetHost = h.empty() ? "255.255.255.255" : h;
        w.settings.light.fixtures = list;
        app::ShowController::refreshLightLevels (w);
    });
    controller.applyPatchesAndStages();
    status.setText (juce::String ((int) list.size()) + tr (" Scheinwerfer übernommen."), juce::dontSendNotification);
    status.setColour (juce::Label::textColourId, colours::textDim);
}

void LightPatchEditor::resized ()
{
    auto r = getLocalBounds().reduced (12);
    auto row = r.removeFromTop (30);
    artnet.setBounds (row.removeFromLeft (200));
    sacn.setBounds (row.removeFromLeft (240));
    r.removeFromTop (6);
    row = r.removeFromTop (30);
    hostLabel.setBounds (row.removeFromLeft (240));
    host.setBounds (row.removeFromLeft (220));
    r.removeFromTop (8);
    help.setBounds (r.removeFromTop (40));
    auto bottom = r.removeFromBottom (32);
    applyButton.setBounds (bottom.removeFromLeft (140));
    status.setBounds (bottom.withTrimmedLeft (10));
    r.removeFromBottom (8);
    fixtures.setBounds (r);
}
} // namespace avc::ui
