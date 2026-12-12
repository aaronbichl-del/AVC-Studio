// AVC Studio – Absturzschutz: Bericht (und unter Windows ein Minidump) beim Absturz, Sitzungsmarker für die Wiederherstellung
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <avc/SessionState.h>

#include <juce_core/juce_core.h>

namespace avc::app::crash
{
// Ordner der Absturzberichte: Dokumente/AVC Studio/Absturzberichte
juce::File reportFolder ();
// Sitzungsmarker: existiert nur, solange das Programm läuft; bleibt er liegen, ist die Sitzung abgestürzt
juce::File sessionFile ();

// Abfang für Abstürze (Zugriffsfehler, unbehandelte C++-Ausnahmen) einrichten
void install ();

// Letzten Zustand für den Bericht merken (wird beim Absturz ausgegeben; darf jederzeit aufgerufen werden)
void setContext (const juce::String& stateJson, const juce::String& recentLog);

// Sitzungsmarker schreiben bzw. beim sauberen Beenden entfernen
void writeSession (const SessionState& state);
void markCleanExit ();

struct Previous
{
    bool crashed = false;      // die letzte Sitzung ist nicht sauber beendet worden
    SessionState state;        // letzter gesicherter Zustand
    juce::File report;         // neuester Absturzbericht nach dem letzten Zustand (kann fehlen, z. B. bei Stromausfall)
};
// Beim Start aufrufen, bevor die neue Sitzung den Marker überschreibt; räumt alte Berichte auf (die letzten 20 bleiben)
Previous readPrevious ();
} // namespace avc::app::crash
