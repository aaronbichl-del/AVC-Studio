// SPDX-License-Identifier: AGPL-3.0-or-later
#include "PluginHost.h"

namespace avc::app
{
struct PluginLibrary::Listener : juce::ChangeListener
{
    explicit Listener (PluginLibrary& l) : lib (l) {}
    void changeListenerCallback (juce::ChangeBroadcaster*) override { lib.changed(); }
    PluginLibrary& lib;
};

PluginLibrary::PluginLibrary ()
{
#if JUCE_PLUGINHOST_VST3
    formats.addFormat (std::make_unique<juce::VST3PluginFormat>());
#endif
    if (auto xml = juce::XmlDocument::parse (listFile())) known.recreateFromXml (*xml);
    listener = std::make_unique<Listener> (*this);
    known.addChangeListener (listener.get());
}

PluginLibrary::~PluginLibrary () { known.removeChangeListener (listener.get()); }

juce::File PluginLibrary::listFile () const
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("AVC Studio").getChildFile ("plugins.xml");
}

void PluginLibrary::changed () { save(); }

void PluginLibrary::save ()
{
    if (auto xml = known.createXml())
    {
        listFile().getParentDirectory().createDirectory();
        xml->writeTo (listFile());
    }
}

std::vector<juce::PluginDescription> PluginLibrary::effects () const
{
    std::vector<juce::PluginDescription> out;
    for (auto& d : known.getTypes())
        if (! d.isInstrument) out.push_back (d);
    std::sort (out.begin(), out.end(), [] (const auto& a, const auto& b) { return a.name.compareIgnoreCase (b.name) < 0; });
    return out;
}

std::unique_ptr<juce::AudioPluginInstance> PluginLibrary::create (const std::string& id, double sr, int blockSize, std::string& error)
{
    for (auto& d : known.getTypes())
        if (d.createIdentifierString().toStdString() == id)
        {
            juce::String err;
            auto inst = formats.createPluginInstance (d, sr, blockSize, err);
            if (inst == nullptr) error = err.toStdString();
            return inst;
        }
    error = "Plugin nicht gefunden (Plugin-Liste in den Einstellungen durchsuchen)";
    return nullptr;
}

// ------------------------------------------------------------------------- Kette

std::shared_ptr<PluginChain> PluginChain::build (PluginLibrary& lib, const std::vector<EffectSlot>& slots, double sr, int blockSize,
                                                 int channels, std::vector<std::string>& errors)
{
    auto chain = std::make_shared<PluginChain>();
    chain->config = slots;
    for (auto& s : slots)
    {
        std::string err;
        auto p = lib.create (s.plugin, sr, blockSize, err);
        if (p == nullptr)
        {
            errors.push_back (s.name + ": " + err);
            chain->slotToPlugin.push_back (-1);
            continue;
        }
        chain->slotToPlugin.push_back ((int) chain->plugins.size());
        if (! s.state.empty())
        {
            juce::MemoryBlock mb;
            if (mb.fromBase64Encoding (s.state)) p->setStateInformation (mb.getData(), (int) mb.getSize());
        }
        chain->plugins.push_back (std::move (p));
        chain->bypass.push_back (s.bypass);
    }
    chain->prepare (sr, blockSize, channels);
    return chain;
}

void PluginChain::prepare (double sampleRate, int maxBlock, int numChannels)
{
    if (sampleRate == rate && maxBlock <= block && numChannels == chans) return; // schon vorbereitet
    rate = sampleRate;
    block = std::max (block, maxBlock);
    chans = numChannels;
    for (auto& p : plugins)
    {
        // Kanalzahl wie die Cue-Ausgänge, sonst Stereo, sonst was das Plugin anbietet
        const auto want = juce::AudioChannelSet::canonicalChannelSet (numChannels);
        juce::AudioProcessor::BusesLayout layout;
        layout.inputBuses.add (want);
        layout.outputBuses.add (want);
        if (! p->setBusesLayout (layout))
        {
            juce::AudioProcessor::BusesLayout stereo;
            stereo.inputBuses.add (juce::AudioChannelSet::stereo());
            stereo.outputBuses.add (juce::AudioChannelSet::stereo());
            p->setBusesLayout (stereo);
        }
        p->setRateAndBufferSizeDetails (sampleRate, block);
        p->prepareToPlay (sampleRate, block);
    }
    int maxCh = numChannels;
    for (auto& p : plugins) maxCh = std::max ({ maxCh, p->getTotalNumInputChannels(), p->getTotalNumOutputChannels() });
    spare.setSize (std::max (1, maxCh), block);
    ptrs.assign ((size_t) maxCh, nullptr);
    midi.ensureSize (256);
}

juce::AudioPluginInstance* PluginChain::pluginForSlot (int slot) const
{
    if (slot < 0 || slot >= (int) slotToPlugin.size() || slotToPlugin[(size_t) slot] < 0) return nullptr;
    return plugins[(size_t) slotToPlugin[(size_t) slot]].get();
}

void PluginChain::setParameter (int slot, int index, float value)
{
    if (auto* p = pluginForSlot (slot))
    {
        const auto& params = p->getParameters();
        if (index >= 0 && index < params.size())
        {
            params[index]->setValue (value);
            faded.store (true, std::memory_order_relaxed);
        }
    }
}

float PluginChain::getParameter (int slot, int index) const
{
    if (auto* p = pluginForSlot (slot))
    {
        const auto& params = p->getParameters();
        if (index >= 0 && index < params.size()) return params[index]->getValue();
    }
    return 0.0f;
}

void PluginChain::restoreIfFaded ()
{
    if (! faded.exchange (false)) return;
    for (size_t s = 0; s < config.size(); ++s)
        if (auto* p = pluginForSlot ((int) s); p != nullptr && ! config[s].state.empty())
        {
            juce::MemoryBlock mb;
            if (mb.fromBase64Encoding (config[s].state)) p->setStateInformation (mb.getData(), (int) mb.getSize());
        }
}

void PluginChain::reset ()
{
    for (auto& p : plugins) p->reset();
}

void PluginChain::process (float* const* channels, int numChannels, int numSamples)
{
    for (size_t i = 0; i < plugins.size(); ++i)
    {
        auto& p = *plugins[i];
        if (bypass[i]) continue;
        // Kanäle des Plugins: fehlende aus einem leeren Zusatzpuffer, überzählige Cue-Ausgänge bleiben unbearbeitet
        const int n = std::min ((int) ptrs.size(), std::max (p.getTotalNumInputChannels(), p.getTotalNumOutputChannels()));
        if (n <= 0 || numSamples > spare.getNumSamples()) continue;
        for (int c = 0; c < n; ++c)
        {
            if (c < numChannels) ptrs[(size_t) c] = channels[c];
            else
            {
                ptrs[(size_t) c] = spare.getWritePointer (c);
                juce::FloatVectorOperations::clear (ptrs[(size_t) c], numSamples);
            }
        }
        juce::AudioBuffer<float> buf (ptrs.data(), n, numSamples);
        midi.clear();
        try { p.processBlock (buf, midi); }
        catch (...) { bypass[i] = true; } // ein fehlerhaftes Plugin wird übergangen, statt die Wiedergabe zu beenden
    }
}

std::string PluginChain::stateOf (size_t slot) const
{
    auto* p = pluginForSlot ((int) slot);
    if (p == nullptr) return {};
    juce::MemoryBlock mb;
    p->getStateInformation (mb);
    return mb.toBase64Encoding().toStdString();
}
} // namespace avc::app
