// AVC Studio – Licht: Dashboard (Fader je Scheinwerfer) und Patch-Editor
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <avc/Gel.h>
#include <avc/LightCapture.h>
#include "ShowController.h"
#include "Theme.h"

namespace avc::ui
{
// Fader je Scheinwerfer und Parameter, live auf der DMX-Ausgabe
// Menü mit den Farbfiltern (Farbfeld + Name)
void showGelMenu (juce::Component& anchor, std::function<void (const Gel&)> chosen);

class LightDashboard : public juce::Component, private juce::Timer, private juce::ChangeListener
{
public:
    explicit LightDashboard (app::ShowController& controller);
    ~LightDashboard() override;
    void paint (juce::Graphics&) override;
    void resized () override;

private:
    void rebuild ();
    void timerCallback () override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override { rebuild(); }
    void storeAsCue ();
    void addLightCue (const juce::String& undoName, std::vector<LightLevel> levels);
    void applyGelToDashboard (const Gel& gel);
    void startCapture ();
    void pollCapture ();

    struct Strip
    {
        std::string fixture, param;
        juce::String label;
        std::unique_ptr<juce::Slider> slider;
        std::unique_ptr<juce::Label> name;
    };
    app::ShowController& controller;
    std::vector<Strip> strips;
    juce::TextButton storeButton, blackoutButton, gelButton, captureButton;
    juce::Label status;
    std::unique_ptr<juce::DatagramSocket> input; // Art-Net-Aufnahme
    CapturedUniverses captured;
    double captureUntil = 0.0;
    juce::Viewport viewport;
    juce::Component content;
    size_t fixtureCount = (size_t) -1;
};

class LightDashboardWindow : public juce::DocumentWindow
{
public:
    explicit LightDashboardWindow (app::ShowController& controller);
    void closeButtonPressed () override { setVisible (false); }
};

// Einstellungen: Art-Net/sACN, Ziel, Scheinwerfer (eine Zeile je Scheinwerfer)
class LightPatchEditor : public juce::Component
{
public:
    explicit LightPatchEditor (app::ShowController& controller);
    void resized () override;
    void paint (juce::Graphics& g) override { g.fillAll (colours::panel); }

private:
    void load ();
    void apply ();
    app::ShowController& controller;
    juce::ToggleButton artnet, sacn;
    juce::Label hostLabel, help, groupHelp, typeHelp, status;
    juce::TextEditor host, fixtures, groups, types;
    juce::ComboBox library;              // Gerätetypen (eigene und eingebaute): Auswahl fügt eine Patch-Zeile ein
    std::vector<LightDefinition> libraryItems;
    juce::TextButton applyButton;
    juce::TextButton importButton;       // Gerätedatei (GDTF, Open Fixture Library) als eigene Gerätetypen einlesen
    std::unique_ptr<juce::FileChooser> chooser;
    void importFixtures ();
};
} // namespace avc::ui
