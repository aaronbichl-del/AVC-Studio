// AVC Studio – Netzwerk-Ausgabe der Cues (OSC oder Text, über UDP oder TCP) in eigenem Thread
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <avc/Workspace.h>

#include <juce_core/juce_core.h>

#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>

namespace avc::app
{
// Cue-Starts und Fades warten nie auf das Netz: send() reiht nur ein; Verbindungsaufbau (TCP) und Senden
// geschehen im eigenen Thread. TCP-Verbindungen bleiben offen und werden bei Abbruch neu aufgebaut.
class NetworkSender : private juce::Thread
{
public:
    NetworkSender ();
    ~NetworkSender () override;

    std::function<void (const juce::String&)> log; // aus dem Sendethread aufgerufen

    void configure (const std::vector<NetworkPatch>& patches);
    // Nachricht in Textform (OSC: „/adresse arg …“, sonst Klartext) an einen Patch
    void send (const std::string& patchId, const std::string& text);

    // Für Tests: Bytes, die für einen Patch und Text entstehen (leer bei ungültiger OSC-Nachricht)
    static std::vector<std::uint8_t> packetFor (const NetworkPatch& p, const std::string& text);

private:
    void run () override;

    struct Target
    {
        NetworkPatch patch;
        std::unique_ptr<juce::StreamingSocket> tcp;
        juce::uint32 retryAfterMs = 0;
        bool reported = false;
    };
    void deliver (Target& t, const std::vector<std::uint8_t>& bytes);

    std::mutex lock;
    std::deque<std::pair<std::string, std::string>> queue;
    std::vector<NetworkPatch> pendingPatches;
    bool reconfigure = false;

    // nur im Sendethread
    std::map<std::string, Target> targets;
    juce::DatagramSocket udp;
};
} // namespace avc::app
