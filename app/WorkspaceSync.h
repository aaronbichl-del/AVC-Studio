// AVC Studio – Workspace-Abgleich mit dem Backup-Rechner (TCP)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace avc::app
{
// Rahmen: „AVCW“, Länge (4 Byte, Big Endian), Workspace als JSON.
// Der Hauptrechner schickt nach jeder Änderung den ganzen Workspace; der Backup-Rechner übernimmt ihn,
// ohne laufende Cues anzuhalten. Nach einem Verbindungsabbruch wird der letzte Stand erneut geschickt.
namespace workspacesync
{
std::vector<std::uint8_t> frame (const std::string& json);
// Hängt Bytes an den Puffer und gibt vollständige Workspaces zurück (Müll vor „AVCW“ wird übersprungen)
std::vector<std::string> unframe (std::vector<std::uint8_t>& buffer);
constexpr std::uint32_t kMaxSize = 256u * 1024u * 1024u;
} // namespace workspacesync

class WorkspaceSender : private juce::Thread
{
public:
    WorkspaceSender ();
    ~WorkspaceSender () override;

    std::function<void (const juce::String&)> log; // aus dem Sendethread
    void setTarget (const std::string& host, int port); // leerer Host = aus
    void publish (std::string json);                    // neuester Stand (ältere werden verworfen)

private:
    void run () override;
    std::mutex lock;
    std::condition_variable wake;
    std::string host;
    int port = 0;
    std::optional<std::string> latest;
    std::string lastSent;
    bool targetChanged = false;
};

class WorkspaceReceiver : private juce::Thread
{
public:
    WorkspaceReceiver ();
    ~WorkspaceReceiver () override;

    std::function<void (std::string)> onWorkspace;      // aus dem Empfangsthread
    std::function<void (const juce::String&)> log;
    bool listen (int port);                             // 0 = aus
    int port () const { return listening; }

private:
    void run () override;
    std::unique_ptr<juce::StreamingSocket> server;
    int listening = 0;
};
} // namespace avc::app
