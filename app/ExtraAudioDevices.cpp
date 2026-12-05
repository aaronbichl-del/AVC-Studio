// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ExtraAudioDevices.h"

#include <set>

namespace avc::app
{
struct ExtraAudioDevices::Device : public juce::AudioIODeviceCallback
{
    juce::AudioDeviceManager manager;
    std::shared_ptr<media::ExternalOutput> out;
    std::atomic<media::ExternalOutput*> live { nullptr };
    juce::String error;
    double rate = 0.0;
    int channels = 0;

    ~Device() override
    {
        manager.removeAudioCallback (this);
        manager.closeAudioDevice();
    }

    void audioDeviceIOCallbackWithContext (const float* const*, int, float* const* outputs, int numOutputs, int numSamples,
                                           const juce::AudioIODeviceCallbackContext&) override
    {
        if (auto* o = live.load (std::memory_order_acquire)) o->read (outputs, numOutputs, numSamples);
        else
            for (int c = 0; c < numOutputs; ++c)
                if (outputs[c] != nullptr) juce::FloatVectorOperations::clear (outputs[c], numSamples);
    }
    void audioDeviceAboutToStart (juce::AudioIODevice*) override {}
    void audioDeviceStopped () override {}
};

ExtraAudioDevices::ExtraAudioDevices (media::AudioEngine& e, std::function<void (const juce::String&)> l) : engine (e), log (std::move (l)) {}

ExtraAudioDevices::~ExtraAudioDevices() { closeAll(); }

void ExtraAudioDevices::closeAll ()
{
    devices.clear();
}

juce::StringArray ExtraAudioDevices::availableOutputs (juce::AudioDeviceManager& main)
{
    juce::StringArray out;
    for (auto* type : main.getAvailableDeviceTypes())
    {
        type->scanForDevices();
        for (auto& name : type->getDeviceNames (false))
            out.addIfNotAlreadyThere (type->getTypeName() + ": " + name);
    }
    return out;
}

int ExtraAudioDevices::outputChannels (const std::string& device) const
{
    auto it = devices.find (device);
    return it != devices.end() ? it->second->channels : 0;
}

juce::String ExtraAudioDevices::status (const std::string& device) const
{
    auto it = devices.find (device);
    if (it == devices.end()) return juce::String::fromUTF8 ("nicht geöffnet");
    const auto& d = *it->second;
    if (d.error.isNotEmpty()) return d.error;
    return juce::String::fromUTF8 ("läuft: ") + juce::String (d.channels) + juce::String::fromUTF8 (" Kanäle, ")
           + juce::String (d.rate / 1000.0, 1) + " kHz";
}

void ExtraAudioDevices::apply (const std::vector<AudioPatch>& patches, double mainRate, int mainBlock, bool rebuild)
{
    std::set<std::string> wanted;
    for (auto& p : patches)
        if (! p.device.empty()) wanted.insert (p.device);

    // Patches zuerst vom Gerät lösen, das wegfällt oder neu aufgebaut wird
    for (auto& p : patches)
        if (p.device.empty() || rebuild || wanted.count (p.device) == 0) engine.setPatchDevice (p.id, nullptr);
    for (auto it = devices.begin(); it != devices.end();)
    {
        if (wanted.count (it->first) == 0 || rebuild) it = devices.erase (it);
        else ++it;
    }

    for (auto& name : wanted)
    {
        if (devices.count (name) != 0) continue;
        auto d = std::make_unique<Device>();
        const juce::String full = juce::String::fromUTF8 (name.c_str());
        const juce::String typeName = full.upToFirstOccurrenceOf (": ", false, false);
        const juce::String devName = full.fromFirstOccurrenceOf (": ", false, false);
        d->manager.getAvailableDeviceTypes(); // Gerätetypen anlegen
        d->manager.setCurrentAudioDeviceType (typeName, true);
        auto setup = d->manager.getAudioDeviceSetup();
        setup.outputDeviceName = devName;
        setup.inputDeviceName = {};
        setup.useDefaultInputChannels = false;
        setup.inputChannels.clear();
        setup.useDefaultOutputChannels = true;
        setup.sampleRate = mainRate; // gleiche Rate bevorzugen (sonst gleicht das Resampling aus)
        d->error = d->manager.setAudioDeviceSetup (setup, true);
        auto* dev = d->manager.getCurrentAudioDevice();
        if (d->error.isEmpty() && dev == nullptr) d->error = juce::String::fromUTF8 ("Gerät nicht gefunden: ") + full;
        if (d->error.isEmpty())
        {
            // alle Ausgänge des Geräts nutzen
            setup = d->manager.getAudioDeviceSetup();
            setup.useDefaultOutputChannels = false;
            setup.outputChannels.clear();
            setup.outputChannels.setRange (0, dev->getOutputChannelNames().size(), true);
            d->error = d->manager.setAudioDeviceSetup (setup, true);
            dev = d->manager.getCurrentAudioDevice();
        }
        if (d->error.isNotEmpty() || dev == nullptr)
        {
            if (log) log (juce::String::fromUTF8 ("Zusatzgerät ") + full + ": " + d->error
                          + juce::String::fromUTF8 (" – betroffene Patches spielen vorerst auf dem Hauptgerät"));
        }
        else
        {
            d->rate = dev->getCurrentSampleRate();
            d->channels = std::max (1, dev->getActiveOutputChannels().countNumberOfSetBits());
            // Ziel-Latenz: drei Blöcke des Zusatzgeräts plus ein Block des Hauptgeräts (in Frames des Hauptgeräts)
            const int latency = (int) std::ceil ((3.0 * dev->getCurrentBufferSizeSamples()) * mainRate / std::max (1.0, d->rate)) + mainBlock;
            d->out = std::make_shared<media::ExternalOutput> (d->channels, mainRate, d->rate, std::max (512, latency), std::max (4096, mainBlock));
            d->live.store (d->out.get());
            d->manager.addAudioCallback (d.get());
            if (log)
                log (juce::String::fromUTF8 ("Zusatzgerät gestartet: ") + full + " (" + juce::String (d->channels)
                     + juce::String::fromUTF8 (" Kanäle, ") + juce::String (d->rate, 0) + " Hz)");
        }
        devices[name] = std::move (d);
    }

    for (auto& p : patches)
        if (! p.device.empty())
            if (auto it = devices.find (p.device); it != devices.end() && it->second->out != nullptr)
                engine.setPatchDevice (p.id, it->second->out);
}
} // namespace avc::app
