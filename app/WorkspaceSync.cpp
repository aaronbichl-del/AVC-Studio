// AVC Studio – Workspace-Abgleich mit dem Backup-Rechner (TCP)
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "WorkspaceSync.h"

#include <algorithm>
#include <cstring>

namespace avc::app
{
namespace workspacesync
{
std::vector<std::uint8_t> frame (const std::string& json)
{
    std::vector<std::uint8_t> out { 'A', 'V', 'C', 'W' };
    const auto n = (std::uint32_t) json.size();
    for (int shift = 24; shift >= 0; shift -= 8) out.push_back ((std::uint8_t) (n >> shift));
    out.insert (out.end(), json.begin(), json.end());
    return out;
}

std::vector<std::string> unframe (std::vector<std::uint8_t>& buffer)
{
    std::vector<std::string> result;
    static const std::uint8_t magic[4] = { 'A', 'V', 'C', 'W' };
    for (;;)
    {
        const auto at = std::search (buffer.begin(), buffer.end(), magic, magic + 4);
        if (at != buffer.begin())
        {
            // Bruchstücke vor dem Kennzeichen verwerfen (ein angefangenes Kennzeichen am Ende behalten)
            const bool found = at != buffer.end();
            const auto keep = found ? 0 : std::min<size_t> (buffer.size(), 3);
            buffer.erase (buffer.begin(), found ? at : buffer.end() - (long) keep);
            if (! found) return result;
        }
        else if (buffer.size() < 4)
            return result;
        if (buffer.size() < 8) return result;
        std::uint32_t n = 0;
        for (int i = 4; i < 8; ++i) n = (n << 8) | buffer[(size_t) i];
        if (n > kMaxSize)
        {
            buffer.erase (buffer.begin()); // kein gültiger Rahmen: weitersuchen
            continue;
        }
        if (buffer.size() < 8 + (size_t) n) return result;
        result.emplace_back (reinterpret_cast<const char*> (buffer.data() + 8), n);
        buffer.erase (buffer.begin(), buffer.begin() + 8 + (long) n);
    }
}
} // namespace workspacesync

// ===================================================================== Senden

WorkspaceSender::WorkspaceSender () : juce::Thread ("Workspace-Abgleich senden")
{
    startThread();
}

WorkspaceSender::~WorkspaceSender ()
{
    signalThreadShouldExit();
    wake.notify_all();
    stopThread (3000);
}

void WorkspaceSender::setTarget (const std::string& h, int p)
{
    {
        std::lock_guard<std::mutex> g (lock);
        if (h == host && p == port) return;
        host = h;
        port = p;
        targetChanged = true;
    }
    wake.notify_all();
}

void WorkspaceSender::publish (std::string json)
{
    {
        std::lock_guard<std::mutex> g (lock);
        latest = std::move (json);
    }
    wake.notify_all();
}

void WorkspaceSender::run ()
{
    std::unique_ptr<juce::StreamingSocket> socket;
    std::string state;      // zuletzt veröffentlichter Stand
    bool needSend = false;  // Stand noch nicht beim Backup
    bool reported = false;
    juce::uint32 retryAt = 0;
    while (! threadShouldExit())
    {
        std::string h;
        int p = 0;
        {
            std::unique_lock<std::mutex> g (lock);
            wake.wait_for (g, std::chrono::milliseconds (500), [this] { return threadShouldExit() || latest || targetChanged; });
            if (latest) { state = std::move (*latest); latest.reset(); needSend = true; }
            if (targetChanged) { targetChanged = false; socket.reset(); needSend = ! state.empty(); reported = false; retryAt = 0; }
            h = host;
            p = port;
        }
        if (threadShouldExit()) break;
        if (h.empty() || p <= 0) { socket.reset(); continue; }
        if (! needSend || state.empty()) continue;
        // Hat der Backup die Verbindung geschlossen (Neustart)? Er schickt nie Daten – lesbar heißt Ende.
        if (socket != nullptr && socket->waitUntilReady (true, 0) == 1)
        {
            char dummy[256];
            if (socket->read (dummy, sizeof (dummy), false) <= 0) socket.reset();
        }
        if (socket == nullptr || ! socket->isConnected())
        {
            if (juce::Time::getMillisecondCounter() < retryAt) continue;
            socket = std::make_unique<juce::StreamingSocket>();
            if (! socket->connect (juce::String::fromUTF8 (h.c_str()), p, 1500))
            {
                socket.reset();
                retryAt = juce::Time::getMillisecondCounter() + 2000;
                if (! reported && log) log ("Workspace-Abgleich: Backup-Rechner " + juce::String::fromUTF8 (h.c_str()) + ":" + juce::String (p) + " nicht erreichbar");
                reported = true;
                continue;
            }
            if (reported && log) log ("Workspace-Abgleich: Backup-Rechner verbunden");
            reported = false;
        }
        const auto bytes = workspacesync::frame (state);
        size_t sent = 0;
        while (sent < bytes.size() && ! threadShouldExit())
        {
            const int n = socket->write (bytes.data() + sent, (int) std::min<size_t> (bytes.size() - sent, 1 << 20));
            if (n <= 0) break;
            sent += (size_t) n;
        }
        if (sent == bytes.size())
            needSend = false;
        else
        {
            socket.reset(); // Abbruch: neu verbinden und den ganzen Stand erneut schicken
            retryAt = juce::Time::getMillisecondCounter() + 1000;
        }
    }
}

// ===================================================================== Empfangen

WorkspaceReceiver::WorkspaceReceiver () : juce::Thread ("Workspace-Abgleich empfangen") {}

WorkspaceReceiver::~WorkspaceReceiver ()
{
    listen (0);
}

bool WorkspaceReceiver::listen (int p)
{
    if (p == listening && (p == 0 || isThreadRunning())) return true;
    signalThreadShouldExit();
    if (server != nullptr) server->close(); // weckt waitForNextConnection
    stopThread (3000);
    server.reset();
    listening = 0;
    if (p <= 0) return true;
    server = std::make_unique<juce::StreamingSocket>();
    if (! server->createListener (p))
    {
        server.reset();
        if (log) log ("Workspace-Abgleich: Port " + juce::String (p) + " ist belegt");
        return false;
    }
    listening = p;
    startThread();
    return true;
}

void WorkspaceReceiver::run ()
{
    while (! threadShouldExit() && server != nullptr)
    {
        std::unique_ptr<juce::StreamingSocket> client (server->waitForNextConnection());
        if (client == nullptr) continue;
        if (log) log ("Workspace-Abgleich: Hauptrechner verbunden (" + client->getHostName() + ")");
        std::vector<std::uint8_t> buffer;
        std::vector<std::uint8_t> chunk (64 * 1024);
        while (! threadShouldExit())
        {
            const int ready = client->waitUntilReady (true, 200);
            if (ready < 0) break;
            if (ready == 0) continue;
            const int n = client->read (chunk.data(), (int) chunk.size(), false);
            if (n <= 0) break;
            buffer.insert (buffer.end(), chunk.begin(), chunk.begin() + n);
            auto done = workspacesync::unframe (buffer);
            // nur der neueste Stand zählt
            if (! done.empty() && onWorkspace) onWorkspace (std::move (done.back()));
        }
    }
}
} // namespace avc::app
