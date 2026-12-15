// SPDX-License-Identifier: AGPL-3.0-or-later
#include "LightViews.h"
#include "light/FixtureImport.h"

#include <avc/LightLibrary.h>

#include <avc/LightCommand.h>

namespace avc::ui
{
// ===================================================================== Farbfilter

void showGelMenu (juce::Component& anchor, std::function<void (const Gel&)> chosen)
{
    juce::PopupMenu m;
    for (size_t i = 0; i < kGels.size(); ++i)
    {
        const auto& gel = kGels[i];
        auto swatch = std::make_unique<juce::DrawableRectangle>();
        swatch->setRectangle (juce::Parallelogram<float> (juce::Rectangle<float> (0.0f, 0.0f, 16.0f, 16.0f)));
        swatch->setFill (juce::Colour ((juce::uint8) gel.r, (juce::uint8) gel.g, (juce::uint8) gel.b));
        juce::PopupMenu::Item item (juce::String::fromUTF8 (gel.name));
        item.itemID = (int) i + 1;
        item.image = std::move (swatch);
        m.addItem (std::move (item));
    }
    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&anchor), [chosen] (int r)
    {
        if (r > 0 && r <= (int) kGels.size()) chosen (kGels[(size_t) r - 1]);
    });
}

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
    gelButton.setButtonText (tr ("Farbfilter …"));
    gelButton.onClick = [this]
    {
        juce::Component::SafePointer<LightDashboard> safe (this);
        showGelMenu (gelButton, [safe] (const Gel& gel) { if (safe != nullptr) safe->applyGelToDashboard (gel); });
    };
    captureButton.setButtonText (tr ("Vom Lichtpult aufnehmen"));
    captureButton.setTooltip (tr ("Liest kurz die Art-Net-Werte eines externen Pults und legt daraus einen Licht-Cue an"));
    captureButton.onClick = [this] { startCapture(); };
    status.setColour (juce::Label::textColourId, colours::textDim);
    addAndMakeVisible (storeButton);
    addAndMakeVisible (blackoutButton);
    addAndMakeVisible (gelButton);
    addAndMakeVisible (captureButton);
    addAndMakeVisible (status);
    viewport.setWantsKeyboardFocus (false);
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
    pollCapture();
    const bool previewing = controller.lightAuditionActive();
    for (auto& s : strips)
    {
        if (! s.slider->isMouseButtonDown())
            s.slider->setValue (std::round (controller.dmx().levelOf (s.fixture, s.param)), juce::dontSendNotification);
        // Licht-Vorhören: berechnete Werte des Cues unter dem Namen zeigen (es geht nichts ans Netzwerk)
        const juce::String text = previewing ? s.label + "\n" + juce::String::fromUTF8 ("\xe2\x86\x92 ") + juce::String ((int) std::round (controller.previewDmx().levelOf (s.fixture, s.param))) + " %" : s.label;
        if (s.name->getText() != text)
        {
            s.name->setText (text, juce::dontSendNotification);
            s.name->setColour (juce::Label::textColourId, previewing ? colours::accent : colours::textDim);
        }
    }
}

void LightDashboard::storeAsCue ()
{
    std::vector<LightLevel> levels;
    for (auto& s : strips)
        levels.push_back ({ s.fixture, s.param, s.slider->getValue() });
    addLightCue (tr ("Licht-Cue aus Dashboard"), std::move (levels));
}

void LightDashboard::addLightCue (const juce::String& undoName, std::vector<LightLevel> levels)
{
    controller.edit (undoName, [&] (Workspace& w)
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

void LightDashboard::applyGelToDashboard (const Gel& gel)
{
    std::vector<Fixture> fx;
    {
        app::ShowController::Guard g (controller.modelLock());
        fx = controller.workspace().settings.light.fixtures;
    }
    // nur Geräte, die gerade leuchten; sind alle aus, dann alle RGB-Geräte
    std::vector<LightLevel> levels;
    for (auto& s : strips)
        if (const double v = controller.dmx().levelOf (s.fixture, s.param); v > 0.0)
            levels.push_back ({ s.fixture, s.param, v });
    if (applyGel (levels, fx, gel) == 0)
    {
        status.setText (tr ("Kein RGB-Scheinwerfer gepatcht."), juce::dontSendNotification);
        return;
    }
    for (auto& l : levels)
        controller.dmx().setLevel (l.fixture, l.param, l.value);
}

void LightDashboard::startCapture ()
{
    if (input != nullptr) return;
    auto socket = std::make_unique<juce::DatagramSocket> (true);
    socket->setEnablePortReuse (true);
    if (! socket->bindToPort (6454))
    {
        status.setText (tr ("Art-Net-Port 6454 ist belegt."), juce::dontSendNotification);
        return;
    }
    input = std::move (socket);
    captured.clear();
    captureUntil = juce::Time::getMillisecondCounterHiRes() + 1500.0;
    captureButton.setEnabled (false);
    status.setText (tr ("Warte auf Art-Net …"), juce::dontSendNotification);
}

void LightDashboard::pollCapture ()
{
    if (input == nullptr) return;
    const int ownPort = controller.dmx().sourcePort();
    const auto ownAddresses = juce::IPAddress::getAllAddresses (false);
    std::uint8_t buffer[600];
    for (int i = 0; i < 2000 && input->waitUntilReady (true, 0) == 1; ++i)
    {
        juce::String ip;
        int port = 0;
        const int n = input->read (buffer, sizeof buffer, false, ip, port);
        if (n <= 0) break;
        // die eigene Ausgabe nicht wieder aufnehmen
        if (port == ownPort && ownAddresses.contains (juce::IPAddress (ip))) continue;
        readArtDmx (buffer, (size_t) n, captured);
    }
    if (juce::Time::getMillisecondCounterHiRes() < captureUntil) return;

    input = nullptr;
    captureButton.setEnabled (true);
    std::vector<Fixture> fx;
    {
        app::ShowController::Guard g (controller.modelLock());
        fx = controller.workspace().settings.light.fixtures;
    }
    auto levels = levelsFromUniverses (fx, captured);
    if (levels.empty())
    {
        status.setText (tr (captured.empty() ? "Kein Art-Net empfangen." : "Empfangene Universen passen nicht zum Patch."), juce::dontSendNotification);
        return;
    }
    addLightCue (tr ("Licht-Cue vom Pult"), std::move (levels));
    status.setText (tr ("Licht-Cue angelegt."), juce::dontSendNotification);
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
    blackoutButton.setBounds (bar.removeFromLeft (120));
    bar.removeFromLeft (8);
    gelButton.setBounds (bar.removeFromLeft (130));
    bar.removeFromLeft (8);
    captureButton.setBounds (bar.removeFromLeft (210));
    bar.removeFromLeft (8);
    status.setBounds (bar);
    r.removeFromBottom (8);
    viewport.setBounds (r);
    const int w = 64;
    content.setSize (std::max (r.getWidth(), (int) strips.size() * w), r.getHeight() - 12);
    for (size_t i = 0; i < strips.size(); ++i)
    {
        strips[i].name->setBounds ((int) i * w, 0, w, 48);
        strips[i].slider->setBounds ((int) i * w + 6, 50, w - 12, content.getHeight() - 50);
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
    centreWithSize (1100, 420);
}

// ===================================================================== Patch-Editor

LightPatchEditor::LightPatchEditor (app::ShowController& c) : controller (c)
{
    artnet.setButtonText (tr ("Art-Net senden"));
    sacn.setButtonText (tr ("sACN (E1.31) senden"));
    hostLabel.setText (tr ("Art-Net-Ziel (IP oder Broadcast)"), juce::dontSendNotification);
    hostLabel.setColour (juce::Label::textColourId, colours::textDim);
    help.setText (tr ("Scheinwerfer, eine Zeile je Eintrag:  Name; Universum; Adresse; Typ oder Kanäle; Anzahl\n"
                      "z. B.  1; 0; 1; Dimmer   ·   11; 0; 20; Dimmer RGBW; 8   ·   Spot; 1; 1; pan, tilt, intensity"),
                  juce::dontSendNotification);
    groupHelp.setText (tr ("Gruppen:  Name = Scheinwerfer (z. B.  Front = 1-4, 7)"), juce::dontSendNotification);
    typeHelp.setText (tr ("Eigene Typen"), juce::dontSendNotification);
    for (auto* l : { &help, &groupHelp, &typeHelp }) l->setColour (juce::Label::textColourId, colours::textDim);
    host.setFont (uiFont (15.0f));
    for (auto* ed : { &fixtures, &groups, &types })
    {
        ed->setMultiLine (true, false);
        ed->setReturnKeyStartsNewLine (true);
        ed->setFont (monoFont (14.0f));
    }
    library.setTextWhenNothingSelected (tr ("Gerätetyp aus der Bibliothek einfügen …"));
    library.onChange = [this]
    {
        const int k = library.getSelectedId() - 1;
        if (k < 0 || k >= (int) libraryItems.size()) return;
        const auto& d = libraryItems[(size_t) k];
        auto text = fixtures.getText();
        if (text.isNotEmpty() && ! text.endsWithChar ('\n')) text << "\n";
        text << tr ("Name") << "; 0; 1; " << juce::String::fromUTF8 (d.name.c_str()) << "; 1\n";
        fixtures.setText (text, false);
        fixtures.moveCaretToEnd();
        library.setSelectedId (0, juce::dontSendNotification);
    };
    importButton.setButtonText (tr ("Gerätedatei importieren …"));
    importButton.setTooltip (tr ("GDTF-Datei (.gdtf) oder Gerät der Open Fixture Library (.json); jeder DMX-Modus wird ein Gerätetyp"));
    importButton.onClick = [this] { importFixtures(); };
    applyButton.setButtonText (tr ("Übernehmen"));
    applyButton.onClick = [this] { apply(); };
    status.setColour (juce::Label::textColourId, colours::textDim);
    for (juce::Component* comp : std::initializer_list<juce::Component*> { &artnet, &sacn, &hostLabel, &help, &groupHelp, &typeHelp, &status,
                                                                            &host, &fixtures, &groups, &types, &library, &applyButton, &importButton })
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
        juce::String what;
        const auto* def = f.type.empty() ? nullptr : findLightDefinition (f.type, l.definitions);
        if (def != nullptr && def->channels == f.channels) what = juce::String::fromUTF8 (f.type.c_str());
        else
        {
            juce::StringArray ch;
            for (auto& c : f.channels) ch.add (juce::String::fromUTF8 (c.c_str()));
            what = ch.joinIntoString (", ");
        }
        t << juce::String::fromUTF8 (f.name.c_str()) << "; " << f.universe << "; " << f.address << "; " << what << "\n";
    }
    fixtures.setText (t, false);
    juce::String gt;
    for (auto& gr : l.groups)
    {
        juce::StringArray m;
        for (auto& n : gr.members) m.add (juce::String::fromUTF8 (n.c_str()));
        gt << juce::String::fromUTF8 (gr.name.c_str()) << " = " << m.joinIntoString (", ") << "\n";
    }
    groups.setText (gt, false);
    // Auswahlliste: eigene (auch importierte) Typen zuerst, dann die eingebauten
    library.clear (juce::dontSendNotification);
    libraryItems = l.definitions;
    libraryItems.insert (libraryItems.end(), builtinLightDefinitions().begin(), builtinLightDefinitions().end());
    for (size_t i = 0; i < libraryItems.size(); ++i)
    {
        if (i == l.definitions.size() && i > 0) library.addSeparator();
        library.addItem (juce::String::fromUTF8 (libraryItems[i].name.c_str()) + "  (" + juce::String ((int) libraryItems[i].channels.size()) + tr (" Kanäle)"), (int) i + 1);
    }
    juce::String tt;
    for (auto& d : l.definitions)
    {
        juce::StringArray ch;
        for (auto& c : d.channels) ch.add (juce::String::fromUTF8 (c.c_str()));
        tt << juce::String::fromUTF8 (d.name.c_str()) << ": " << ch.joinIntoString (", ") << "\n";
    }
    types.setText (tt, false);
}

void LightPatchEditor::apply ()
{
    auto fail = [this] (const juce::String& msg)
    {
        status.setText (msg, juce::dontSendNotification);
        status.setColour (juce::Label::textColourId, colours::broken);
    };
    auto channelList = [] (const juce::String& text)
    {
        std::vector<std::string> out;
        for (auto& c : juce::StringArray::fromTokens (text, ",", ""))
            if (c.trim().isNotEmpty()) out.push_back (c.trim().toLowerCase().toStdString());
        return out;
    };

    // eigene Gerätetypen
    std::vector<LightDefinition> defs;
    {
        juce::StringArray lines;
        lines.addLines (types.getText());
        int n = 0;
        for (auto& line : lines)
        {
            ++n;
            if (line.trim().isEmpty()) continue;
            const int colon = line.indexOfChar (':');
            LightDefinition d;
            d.name = line.substring (0, colon).trim().toStdString();
            d.channels = colon < 0 ? std::vector<std::string> {} : channelList (line.substring (colon + 1));
            if (colon < 0 || d.name.empty() || d.channels.empty())
                return fail (tr ("Gerätetypen, Zeile ") + juce::String (n) + tr (": Name: Kanal, Kanal erwartet"));
            defs.push_back (d);
        }
    }

    // Scheinwerfer (mit Anzahl = Auto-Patch)
    std::vector<Fixture> list, old;
    {
        app::ShowController::Guard g (controller.modelLock());
        old = controller.workspace().settings.light.fixtures;
    }
    juce::StringArray lines;
    lines.addLines (fixtures.getText());
    int n = 0;
    for (auto& line : lines)
    {
        ++n;
        if (line.trim().isEmpty()) continue;
        juce::StringArray parts;
        parts.addTokens (line, ";", "");
        if (parts.size() < 3)
            return fail (tr ("Zeile ") + juce::String (n) + tr (": Name; Universum; Adresse; Typ oder Kanäle; Anzahl erwartet"));
        const auto what = parts.size() > 3 ? parts[3].trim() : juce::String ("Dimmer");
        std::vector<std::string> channels;
        std::string type;
        if (const auto* d = findLightDefinition (what.toStdString(), defs))
        {
            channels = d->channels;
            type = d->name;
        }
        else
            channels = channelList (what);
        if (channels.empty()) channels.push_back ("intensity");
        const int count = parts.size() > 4 && parts[4].trim().isNotEmpty() ? parts[4].trim().getIntValue() : 1;
        std::string err;
        auto made = autoPatch (parts[0].trim().toStdString(), juce::jlimit (0, 32767, parts[1].trim().getIntValue()),
                               parts[2].trim().getIntValue(), channels, type, count, err);
        if (! err.empty()) return fail (tr ("Zeile ") + juce::String (n) + ": " + juce::String::fromUTF8 (err.c_str()));
        for (auto& f : made)
        {
            for (auto& o : old) if (o.name == f.name) f.id = o.id; // Kennung behalten, damit Cues gültig bleiben
            for (auto& x : list)
                if (x.name == f.name) return fail (tr ("Zeile ") + juce::String (n) + tr (": Name doppelt: ") + juce::String::fromUTF8 (f.name.c_str()));
            list.push_back (f);
        }
    }

    // Gruppen: Namen und Bereiche numerischer Namen („1-4“)
    std::vector<LightGroup> grps;
    {
        juce::StringArray glines;
        glines.addLines (groups.getText());
        int k = 0;
        for (auto& line : glines)
        {
            ++k;
            if (line.trim().isEmpty()) continue;
            const int eq = line.indexOfChar ('=');
            if (eq <= 0) return fail (tr ("Gruppen, Zeile ") + juce::String (k) + tr (": Name = Scheinwerfer erwartet"));
            LightGroup gr;
            gr.name = line.substring (0, eq).trim().toStdString();
            for (auto tok : juce::StringArray::fromTokens (line.substring (eq + 1), ",", ""))
            {
                tok = tok.trim();
                if (tok.isEmpty()) continue;
                const int dash = tok.indexOfChar ('-');
                if (dash > 0 && tok.substring (0, dash).trim().containsOnly ("0123456789") && tok.substring (dash + 1).trim().containsOnly ("0123456789"))
                {
                    const int a = tok.substring (0, dash).getIntValue(), b = tok.substring (dash + 1).getIntValue();
                    for (auto& f : list)
                        if (juce::String (f.name).containsOnly ("0123456789") && juce::String (f.name).isNotEmpty())
                        {
                            const int v = juce::String (f.name).getIntValue();
                            if (v >= std::min (a, b) && v <= std::max (a, b)) gr.members.push_back (f.name);
                        }
                    continue;
                }
                bool found = false;
                for (auto& f : list) if (juce::String::fromUTF8 (f.name.c_str()).equalsIgnoreCase (tok)) { gr.members.push_back (f.name); found = true; }
                if (! found) return fail (tr ("Gruppen, Zeile ") + juce::String (k) + tr (": unbekannter Scheinwerfer ") + tok);
            }
            grps.push_back (gr);
        }
    }

    const bool a = artnet.getToggleState(), s = sacn.getToggleState();
    const auto h = host.getText().trim().toStdString();
    controller.edit (tr ("Licht-Patch ändern"), [&] (Workspace& w)
    {
        w.settings.light.artnet = a;
        w.settings.light.sacn = s;
        w.settings.light.artnetHost = h.empty() ? "255.255.255.255" : h;
        w.settings.light.fixtures = list;
        w.settings.light.groups = grps;
        w.settings.light.definitions = defs;
        app::ShowController::refreshLightLevels (w);
    });
    controller.applyPatchesAndStages();
    load(); // Auto-Patch ausgeschrieben anzeigen
    status.setText (juce::String ((int) list.size()) + tr (" Scheinwerfer, ") + juce::String ((int) grps.size()) + tr (" Gruppen übernommen."),
                    juce::dontSendNotification);
    status.setColour (juce::Label::textColourId, colours::textDim);
}

void LightPatchEditor::importFixtures ()
{
    chooser = std::make_unique<juce::FileChooser> (tr ("Lichtgeräte-Datei importieren"), juce::File(), "*.gdtf;*.json");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::canSelectMultipleItems,
        [this, safe = juce::Component::SafePointer<LightPatchEditor> (this)] (const juce::FileChooser& fc)
        {
            if (safe == nullptr) return;
            juce::String added, errors;
            int count = 0;
            for (auto& file : fc.getResults())
            {
                std::string err;
                for (auto& d : media::importFixtureFile (file, err))
                {
                    juce::StringArray ch;
                    for (auto& c : d.channels) ch.add (juce::String::fromUTF8 (c.c_str()));
                    // „:“ und „;“ trennen in den Textfeldern – im Namen ersetzen
                    const auto name = juce::String::fromUTF8 (d.name.c_str()).replaceCharacter (':', '-').replaceCharacter (';', ',');
                    added << name << ": " << ch.joinIntoString (", ") << "\n";
                    ++count;
                }
                if (! err.empty()) errors << file.getFileName() << ": " << juce::String::fromUTF8 (err.c_str()) << "  ";
            }
            if (count > 0)
            {
                auto text = types.getText();
                if (text.isNotEmpty() && ! text.endsWithChar ('\n')) text << "\n";
                types.setText (text + added, false);
            }
            status.setText (count > 0 ? juce::String (count) + tr (" Gerätetypen eingelesen – mit „Übernehmen“ speichern. ") + errors
                                      : errors.isEmpty() ? juce::String() : errors,
                            juce::dontSendNotification);
            status.setColour (juce::Label::textColourId, count > 0 ? colours::textDim : colours::broken);
        });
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
    row.removeFromLeft (12);
    library.setBounds (row);
    r.removeFromTop (8);
    auto bottom = r.removeFromBottom (32);
    applyButton.setBounds (bottom.removeFromLeft (140));
    status.setBounds (bottom.withTrimmedLeft (10));
    r.removeFromBottom (8);
    auto right = r.removeFromRight (juce::jmax (260, r.getWidth() / 3));
    r.removeFromRight (10);
    help.setBounds (r.removeFromTop (40));
    fixtures.setBounds (r);
    groupHelp.setBounds (right.removeFromTop (40));
    auto half = right.removeFromTop (right.getHeight() / 2);
    groups.setBounds (half.withTrimmedBottom (6));
    auto typeRow = right.removeFromTop (30);
    importButton.setBounds (typeRow.removeFromRight (200).reduced (0, 2));
    typeHelp.setBounds (typeRow);
    types.setBounds (right);
}
} // namespace avc::ui
