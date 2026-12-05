// AVC Studio – weitere Audiogeräte neben dem Hauptgerät (je Audio-Patch wählbar)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "audio/AudioEngine.h"
#include "audio/ExternalOutput.h"

#include <avc/Workspace.h>

#include <juce_audio_devices/juce_audio_devices.h>

#include <functional>
#include <map>
#include <memory>

namespace avc::app
{
// Öffnet für jedes in den Patches genannte Zusatzgerät einen eigenen Gerätemanager. Die AudioEngine
// schreibt im Takt des Hauptgeräts, das Zusatzgerät liest mit Drift-Ausgleich (ExternalOutput).
class ExtraAudioDevices
{
public:
    ExtraAudioDevices (media::AudioEngine& engine, std::function<void (const juce::String&)> log);
    ~ExtraAudioDevices();

    // Geräte öffnen/schließen und Patches zuordnen; rebuild: auch unveränderte Geräte neu aufbauen
    // (nach Wechsel von Abtastrate oder Blockgröße des Hauptgeräts)
    void apply (const std::vector<AudioPatch>& patches, double mainRate, int mainBlock, bool rebuild);
    void closeAll ();

    // Alle Ausgabegeräte als „Typ: Name“ (für die Auswahl im Patch)
    static juce::StringArray availableOutputs (juce::AudioDeviceManager& main);
    // Kanäle eines geöffneten Zusatzgeräts (0, wenn nicht offen)
    int outputChannels (const std::string& device) const;
    // Zustand für die Anzeige („läuft, 48 kHz“, Fehlermeldung …)
    juce::String status (const std::string& device) const;

private:
    struct Device;
    media::AudioEngine& engine;
    std::function<void (const juce::String&)> log;
    std::map<std::string, std::unique_ptr<Device>> devices;
};
} // namespace avc::app
