// AVC Studio – Werkzeuge: Suchen/Ersetzen, Launcher, Cue-Eigenschaften einfügen
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "ShowController.h"
#include "Theme.h"

#include <functional>

namespace avc::ui
{
// Suchen in allen Listen (Nummer, Name, Notizen, Datei) und Ersetzen in Name/Notizen
class FindWindow : public juce::DocumentWindow
{
public:
    // onReveal: Liste und Cue anzeigen und auswählen
    FindWindow (app::ShowController& controller, std::function<void (const CueId& list, const CueId& cue)> onReveal);
    void closeButtonPressed () override { setVisible (false); }
    void focusSearch ();
};

// Launcher: Cue-Nummer eintippen, Enter = Playhead dorthin, Umschalt+Enter = sofort starten
class LauncherWindow : public juce::DocumentWindow
{
public:
    LauncherWindow (app::ShowController& controller, std::function<void (const CueId& list, const CueId& cue, bool start)> onLaunch);
    void closeButtonPressed () override { setVisible (false); }
    void focusInput ();
};

// Auswahl der Eigenschaftsgruppen für „Cue-Eigenschaften einfügen“; ruft done (Bitmaske) bei OK
void showPastePropertiesDialog (juce::Component* parent, std::function<void (unsigned groups)> done);

// Kennwortschutz: ruft onOk sofort, wenn der Workspace nicht geschützt ist, sonst nach richtiger Eingabe
void askPasscode (app::ShowController& controller, const juce::String& why, std::function<void()> onOk);
// Neues Kennwort festlegen (zweimal eingeben); leer = Schutz entfernen
void showSetPasscodeDialog (app::ShowController& controller);
} // namespace avc::ui
