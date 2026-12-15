// AVC Studio – Fernbedienung im Browser (Tablet/Handy im selben Netz): kleiner HTTP-Server
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <memory>
#include <string>
#include <vector>

#include <avc/Access.h>

namespace avc::app
{
class ShowController;

class RemoteServer : private juce::Thread
{
public:
    explicit RemoteServer (ShowController& controller);
    ~RemoteServer() override;

    // port 0 = aus; pin leer = ohne Kennwort
    bool start (int port, const std::string& pin, const std::vector<AccessCode>& codes = {});
    void stop ();
    int port () const { return boundPort; }
    juce::String address () const; // z. B. http://192.168.1.20:8080 (die wahrscheinlichste)
    juce::StringArray addresses () const; // alle Adressen, wahrscheinlichste zuerst (Heimnetz vor virtuellen Adaptern)

    std::function<bool()> isSuspended; // Übersteuerung „Netzwerk“

private:
    void run () override;
    void serve (juce::StreamingSocket& s);

    ShowController& controller;
    std::unique_ptr<juce::StreamingSocket> listener;
    int boundPort = 0;
    std::string pin;
    std::vector<AccessCode> codes;
};
} // namespace avc::app
