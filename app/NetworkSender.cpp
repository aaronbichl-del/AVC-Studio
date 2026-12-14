// SPDX-License-Identifier: AGPL-3.0-or-later
#include "NetworkSender.h"

#include <avc/Avantis.h>
#include <avc/Osc.h>

namespace avc::app
{
namespace
{
    constexpr size_t kMaxQueue = 20000;     // Schutz, falls ein Ziel dauerhaft hängt
    constexpr int kConnectTimeoutMs = 400;
    constexpr juce::uint32 kRetryMs = 2000; // nach fehlgeschlagenem Verbindungsaufbau
}

NetworkSender::NetworkSender () : juce::Thread ("AVC Netzwerk")
{
    startThread (juce::Thread::Priority::high);
}

NetworkSender::~NetworkSender ()
{
    signalThreadShouldExit();
    notify();
    stopThread (2000);
}

void NetworkSender::configure (const std::vector<NetworkPatch>& patches)
{
    std::lock_guard<std::mutex> g (lock);
    pendingPatches = patches;
    reconfigure = true;
    notify();
}

void NetworkSender::send (const std::string& patchId, const std::string& text)
{
    {
        std::lock_guard<std::mutex> g (lock);
        if (queue.size() >= kMaxQueue) queue.pop_front();
        queue.emplace_back (patchId, text);
    }
    notify();
}

std::vector<std::uint8_t> NetworkSender::packetFor (const NetworkPatch& p, const std::string& text)
{
    if (p.avantis)
        return avantisBytes (text, p.midiChannel, avantisConsoleFromInt (p.console));
    if (! p.osc)
        return { text.begin(), text.end() };
    OscMessage m;
    std::string err;
    if (! parseOscText (text, m, err)) return {};
    auto bytes = encodeOsc (m);
    return p.tcp ? slipEncode (bytes) : bytes;
}

void NetworkSender::deliver (Target& t, const std::vector<std::uint8_t>& bytes)
{
    const auto& p = t.patch;
    const juce::String host = juce::String::fromUTF8 (p.host.c_str());
    if (! p.tcp)
    {
        udp.write (host, p.port, bytes.data(), (int) bytes.size());
        return;
    }
    for (int attempt = 0; attempt < 2; ++attempt)
    {
        if (t.tcp == nullptr || ! t.tcp->isConnected())
        {
            if (juce::Time::getMillisecondCounter() < t.retryAfterMs) return; // Ziel gerade nicht erreichbar
            t.tcp = std::make_unique<juce::StreamingSocket>();
            if (! t.tcp->connect (host, p.port, kConnectTimeoutMs))
            {
                t.tcp.reset();
                t.retryAfterMs = juce::Time::getMillisecondCounter() + kRetryMs;
                if (! t.reported && log)
                    log (juce::String::fromUTF8 ("Netzwerk: keine TCP-Verbindung zu ") + host + ":" + juce::String (p.port));
                t.reported = true;
                return;
            }
            if (t.reported && log)
                log (juce::String::fromUTF8 ("Netzwerk: TCP-Verbindung zu ") + host + ":" + juce::String (p.port) + juce::String::fromUTF8 (" steht wieder"));
            t.reported = false;
        }
        if (t.tcp->write (bytes.data(), (int) bytes.size()) == (int) bytes.size())
            return;
        t.tcp.reset(); // abgebrochen: einmal neu verbinden
    }
}

void NetworkSender::run ()
{
    while (! threadShouldExit())
    {
        std::deque<std::pair<std::string, std::string>> work;
        {
            std::lock_guard<std::mutex> g (lock);
            if (reconfigure)
            {
                std::map<std::string, Target> next;
                for (auto& p : pendingPatches)
                {
                    Target t;
                    t.patch = p;
                    // bestehende TCP-Verbindung behalten, wenn sich das Ziel nicht geändert hat
                    if (auto it = targets.find (p.id); it != targets.end() && it->second.patch.host == p.host
                        && it->second.patch.port == p.port && it->second.patch.tcp == p.tcp)
                        t.tcp = std::move (it->second.tcp);
                    next[p.id] = std::move (t);
                }
                targets = std::move (next);
                reconfigure = false;
            }
            work.swap (queue);
        }
        for (auto& [id, text] : work)
        {
            auto it = targets.find (id);
            if (it == targets.end()) continue;
            const auto bytes = packetFor (it->second.patch, text);
            if (! bytes.empty()) deliver (it->second, bytes);
        }
        // Rückmeldungen (die Avantis meldet Änderungen am Pult) abholen und verwerfen; so fällt auch
        // eine geschlossene Verbindung auf, bevor der nächste Cue ins Leere sendet
        for (auto& [id, t] : targets)
        {
            char ignored[1024];
            while (t.tcp != nullptr && t.tcp->waitUntilReady (true, 0) == 1)
                if (t.tcp->read (ignored, (int) sizeof (ignored), false) <= 0)
                    t.tcp.reset();
        }
        if (work.empty()) wait (100);
    }
}
} // namespace avc::app
