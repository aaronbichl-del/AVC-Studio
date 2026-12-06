// AVC Studio – Vorab-Prüfung vor Einlass: alles, was in der Vorstellung schiefgehen kann, auf einen Blick
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <vector>

namespace avc::app
{
class ShowController;

struct PreflightItem
{
    enum class Level { Ok, Warning, Error };
    Level level = Level::Ok;
    juce::String area;   // „Audio“, „Medien“, „Video“ …
    juce::String text;
};

// Prüft Audiogeräte, Mediendateien, Ziele, Bildschirme, Licht, MIDI, Backup-Rechner, NDI/Spout, Speicherstand.
// Kurz blockierend (Backup-Verbindung höchstens ~0,5 s); im Nachrichtenthread aufrufen.
std::vector<PreflightItem> runPreflight (ShowController& controller);
// schlechteste Stufe
PreflightItem::Level worstLevel (const std::vector<PreflightItem>& items);
} // namespace avc::app

namespace avc::ui
{
// Fenster mit Ampel und Liste; „Erneut prüfen“
class PreflightWindow : public juce::DocumentWindow
{
public:
    explicit PreflightWindow (app::ShowController& controller);
    void closeButtonPressed () override { setVisible (false); }
    void recheck ();

private:
    class Content;
    Content* content = nullptr;
};
} // namespace avc::ui
