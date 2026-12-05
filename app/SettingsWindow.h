// AVC Studio – Einstellungen (Audiogerät, Patches, Stages, Workspace) und Statusfenster
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ShowController.h"
#include "Theme.h"

namespace avc::ui
{
class SettingsComponent : public juce::Component
{
public:
    explicit SettingsComponent (app::ShowController& controller, juce::ApplicationCommandManager* commands = nullptr);
    void resized () override;
    void showTab (int index) { tabs.setCurrentTabIndex (index); }

private:
    juce::TabbedComponent tabs { juce::TabbedButtonBar::TabsAtTop };
};

class SettingsWindow : public juce::DocumentWindow
{
public:
    explicit SettingsWindow (app::ShowController& controller, juce::ApplicationCommandManager* commands = nullptr);
    void closeButtonPressed () override { setVisible (false); }
    SettingsComponent& content () { return *static_cast<SettingsComponent*> (getContentComponent()); }
};

class StatusComponent : public juce::Component, private juce::Timer
{
public:
    explicit StatusComponent (app::ShowController& controller);
    void resized () override;
    void paint (juce::Graphics& g) override { g.fillAll (colours::panel); }

private:
    void timerCallback () override;
    void relink ();
    void collect ();
    app::ShowController& controller;
    juce::TextEditor problems, logView;
    juce::TextButton relinkButton, collectButton;
    juce::Label problemsLabel, logLabel;
    std::unique_ptr<juce::FileChooser> chooser;
    std::unique_ptr<juce::ThreadWithProgressWindow> progress;
    size_t lastLogCount = (size_t) -1;
};

class StatusWindow : public juce::DocumentWindow
{
public:
    explicit StatusWindow (app::ShowController& controller);
    void closeButtonPressed () override { setVisible (false); }
};
} // namespace avc::ui
