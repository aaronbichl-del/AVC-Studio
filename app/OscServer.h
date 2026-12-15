// AVC Studio – OSC-Empfang mit Antworten (QLab-Wörterbuch: Befehle, Abfragen, /reply, /listen, /update)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <avc/Access.h>
#include <avc/Osc.h>

#include <juce_core/juce_core.h>
#include <juce_events/juce_events.h>

#include <functional>
#include <map>
#include <memory>
#include <set>

namespace avc::app
{
class ShowController;

class OscServer : private juce::Thread
{
public:
    explicit OscServer (ShowController& controller);
    ~OscServer() override;

    bool listen (int port);   // 0 = aus
    int port () const { return boundPort; }

    // Übersteuerungen: Nachrichten von/zu anderen Geräten bzw. diesem Rechner verwerfen
    std::function<bool (bool local)> isSuspended;
    std::function<void (const juce::String&)> onIncoming;

    // Nachrichtenthread, etwa alle 250 ms: Änderungen an /listen-Clients melden, stille Clients entfernen
    void tick ();
    int listenerCount () const { return (int) clients.size(); }

    // Zum Testen: eine Nachricht wie von ip:port verarbeiten (Antworten gehen über den Socket)
    void handle (const OscMessage& m, const juce::String& ip, int port);

    static bool isLocalAddress (const juce::String& ip);

private:
    void run () override;
    void send (const juce::String& ip, int port, const OscMessage& m);
    void reply (const juce::String& ip, int port, const std::string& address, const std::string& status, const std::string& dataJson);
    bool hasPasscode ();
    AccessRole roleFor (const std::string& given);
    bool handleCue (const std::vector<juce::String>& parts, const OscMessage& m, std::string& data, std::string& status);

    struct Client
    {
        juce::String ip;
        int port = 0;
        juce::uint32 lastSeen = 0;
        bool alwaysReply = false;
        bool listening = false;
        int role = -2;             // AccessRole; -2 = noch nicht bestimmt (offene Show: bearbeiten, sonst nach /connect)
    };
    Client& client (const juce::String& ip, int port);

    ShowController& controller;
    std::unique_ptr<juce::DatagramSocket> socket;
    int boundPort = 0;
    std::shared_ptr<bool> alive = std::make_shared<bool> (true);
    std::map<std::string, Client> clients; // Schlüssel ip:port (nur Nachrichtenthread)
    // letzter gemeldeter Zustand
    std::set<std::string> lastRunning;
    std::map<std::string, std::string> lastPlayheads;
};
} // namespace avc::app
