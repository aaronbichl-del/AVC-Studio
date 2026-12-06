// AVC Studio – Tests für den Workspace-Abgleich mit dem Backup-Rechner
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "../app/WorkspaceSync.h"

#include <atomic>

TEST_CASE ("Workspace-Abgleich: Rahmen werden auch zerstückelt und mit Müll davor erkannt")
{
    using namespace avc::app::workspacesync;
    const std::string a = "{\"lists\":[1]}", b (100000, 'x');
    auto bytes = frame (a);
    const auto fb = frame (b);
    std::vector<std::uint8_t> stream { 'A', 'V', 'q', 1, 2 }; // Müll, auch ein angefangenes Kennzeichen
    stream.insert (stream.end(), bytes.begin(), bytes.end());
    stream.insert (stream.end(), fb.begin(), fb.end());

    std::vector<std::uint8_t> buffer;
    std::vector<std::string> got;
    for (size_t i = 0; i < stream.size(); i += 7) // in kleinen Stücken ankommen lassen
    {
        buffer.insert (buffer.end(), stream.begin() + (long) i, stream.begin() + (long) std::min (stream.size(), i + 7));
        for (auto& s : unframe (buffer)) got.push_back (s);
    }
    REQUIRE (got.size() == 2);
    CHECK (got[0] == a);
    CHECK (got[1] == b);
    CHECK (buffer.empty());
}

TEST_CASE ("Workspace-Abgleich: Hauptrechner schickt, Backup empfängt (auch nach spätem Start)")
{
    using namespace avc::app;
    const int port = 47311;
    auto sender = std::make_unique<WorkspaceSender>();
    sender->setTarget ("127.0.0.1", port);
    sender->publish ("{\"stand\":1}");
    juce::Thread::sleep (300); // Backup läuft noch nicht: Stand bleibt vorgemerkt
    sender->publish ("{\"stand\":2}");

    std::mutex m;
    std::vector<std::string> got;
    auto receiver = std::make_unique<WorkspaceReceiver>();
    receiver->onWorkspace = [&] (std::string j) { std::lock_guard<std::mutex> g (m); got.push_back (std::move (j)); };
    REQUIRE (receiver->listen (port));
    // Wiederholungen nach einer Neuverbindung sind erlaubt; es zählt, dass der neueste Stand ankommt
    auto arrives = [&] (const std::string& want)
    {
        for (int i = 0; i < 200; ++i)
        {
            { std::lock_guard<std::mutex> g (m); if (! got.empty() && got.back() == want) return true; }
            juce::Thread::sleep (50);
        }
        std::lock_guard<std::mutex> g (m);
        for (auto& x : got) MESSAGE ("empfangen: " << x);
        return false;
    };
    CHECK (arrives ("{\"stand\":2}"));
    sender->publish ("{\"stand\":3}");
    CHECK (arrives ("{\"stand\":3}"));

    // Backup startet neu: der letzte Stand kommt erneut an
    receiver.reset();
    receiver = std::make_unique<WorkspaceReceiver>();
    receiver->onWorkspace = [&] (std::string j) { std::lock_guard<std::mutex> g (m); got.push_back (std::move (j)); };
    REQUIRE (receiver->listen (port));
    sender->publish ("{\"stand\":4}");
    CHECK (arrives ("{\"stand\":4}"));
}
