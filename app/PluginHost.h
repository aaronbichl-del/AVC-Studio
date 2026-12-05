// AVC Studio – Audio-Effekte (VST3): Plugin-Liste, Effektketten für Cues und Ausgänge
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <avc/Cue.h>
#include <audio/AudioEngine.h>

#include <juce_audio_processors/juce_audio_processors.h>

#include <atomic>

#include <memory>
#include <string>
#include <vector>

namespace avc::app
{
// Bekannte Plugins (gesucht über die Plugin-Liste in den Einstellungen), gespeichert im Benutzerordner
class PluginLibrary
{
public:
    PluginLibrary ();
    ~PluginLibrary ();

    juce::AudioPluginFormatManager formats;
    juce::KnownPluginList known;
    juce::File listFile () const;
    void save ();

    std::unique_ptr<juce::AudioPluginInstance> create (const std::string& pluginId, double sampleRate, int blockSize, std::string& error);
    // Effekte (keine Instrumente)
    std::vector<juce::PluginDescription> effects () const;

private:
    void changed ();
    struct Listener;
    std::unique_ptr<Listener> listener;
};

// Kette aus Plugins für eine Stimme bzw. die Geräteausgänge
class PluginChain : public media::EffectProcessor
{
public:
    std::vector<std::unique_ptr<juce::AudioPluginInstance>> plugins;
    std::vector<bool> bypass;
    std::vector<EffectSlot> config; // woraus die Kette gebaut wurde

    void prepare (double sampleRate, int maxBlock, int numChannels) override;
    void reset () override;
    void process (float* const* channels, int numChannels, int numSamples) override;
    void setParameter (int slot, int index, float value) override;
    float getParameter (int slot, int index) const override;
    // Plugin zum Eintrag slot der Effektliste (nullptr, wenn es fehlt)
    juce::AudioPluginInstance* pluginForSlot (int slot) const;
    // Nach Parameter-Fades: gespeicherte Zustände wiederherstellen (außerhalb des Audio-Threads, Kette frei)
    void restoreIfFaded ();

    // Zustand des Plugins zum Eintrag slot der Effektliste als Base64 (für EffectSlot::state)
    std::string stateOf (size_t slot) const;

    // Baut eine Kette; fehlende Plugins werden ausgelassen und in errors gemeldet
    static std::shared_ptr<PluginChain> build (PluginLibrary& lib, const std::vector<EffectSlot>& slots, double sampleRate, int block,
                                               int channels, std::vector<std::string>& errors);

private:
    std::vector<int> slotToPlugin;          // Effektliste → Index in plugins (−1 = fehlt)
    std::atomic<bool> faded { false };
    double rate = 0.0;
    int block = 0, chans = 0;
    juce::MidiBuffer midi;
    std::vector<float*> ptrs;
    juce::AudioBuffer<float> spare; // Zusatzkanäle, wenn ein Plugin mehr Kanäle erwartet
};
} // namespace avc::app
