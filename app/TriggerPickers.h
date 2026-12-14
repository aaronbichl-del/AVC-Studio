// AVC Studio – Auslöser per Maus wählen: Taste, Uhrzeit, Timecode, MIDI, Wochentage
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Props.h"

#include <functional>
#include <memory>
#include <string>

namespace avc::app { class ShowControl; }

namespace avc::ui
{
// Liefert den Befehl, der eine Taste schon belegt (leer = frei); setzt das Hauptfenster
inline std::function<juce::String (const juce::KeyPress&)>& keyInUse ()
{
    static std::function<juce::String (const juce::KeyPress&)> f;
    return f;
}

// Zeile mit einem Wert-Knopf: Klick öffnet eine Auswahl am Feld, „×“ entfernt den Wert
class PickerProp : public PropRow
{
public:
    using Maker = std::function<std::unique_ptr<juce::Component>()>;
    PickerProp (const juce::String& label, std::function<juce::String()> get, Maker makePicker,
                std::function<void()> clear, const juce::String& placeholder, const juce::String& tooltip);
    void reload () override;
    void setEditable (bool e) override;

private:
    struct ValueButton : juce::Button
    {
        ValueButton() : juce::Button ("Wert") {}
        juce::String text, placeholder;
        void paintButton (juce::Graphics&, bool over, bool down) override;
    };
    void layoutEditor (juce::Rectangle<int>) override;
    void open ();

    std::function<juce::String()> get;
    Maker make;
    std::function<void()> clear;
    ValueButton value;
    juce::TextButton clearButton;
};

// Auswahlfenster (für PickerProp); jedes schließt sich nach der Übernahme selbst
std::unique_ptr<juce::Component> makeKeyPicker (std::function<void (const juce::String& description)> pick);
std::unique_ptr<juce::Component> makeClockPicker (double currentSeconds, std::function<void (double)> pick);
std::unique_ptr<juce::Component> makeTimecodePicker (double currentSeconds, std::function<juce::String()> received,
                                                     std::function<void (double)> pick);
std::unique_ptr<juce::Component> makeMidiPicker (const std::string& current, app::ShowControl& control,
                                                 std::function<void (const std::string&)> pick);

// Wochentage als sieben Schalter plus Vorgaben (direkt in der Zeile)
std::unique_ptr<juce::Component> makeWeekdayRow (std::function<int()> get, std::function<void (int)> set,
                                                 std::function<void()>& reloader);

// Anzeige gespeicherter Werte
juce::String hotkeyText (const std::string& description);
juce::String midiTriggerText (const std::string& trigger);
juce::String clockText (double seconds);
/** Uhrzeit fürs Eingabefeld („19:30“, mit Sekunden nur wenn nötig); negativ = leer. */
juce::String clockInputText (double seconds);
/** Tastatureingabe: „19:30“, „19.30“, „1930“, „19“, „19:30:15“ …; ungültig = nullopt. */
std::optional<double> parseClockInput (juce::String text);
} // namespace avc::ui
