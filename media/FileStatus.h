// AVC Studio – „gibt es die Datei?“ ohne Warten: Ergebnis aus dem Zwischenspeicher, Nachprüfen im Hintergrund
// (ein langsames Netz- oder USB-Laufwerk hält so weder GO noch die Oberfläche auf)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include <condition_variable>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>

namespace avc::media
{
class FileStatus
{
public:
    FileStatus () : worker ([this] { run(); }) {}
    ~FileStatus ()
    {
        {
            std::lock_guard<std::mutex> g (lock);
            quit = true;
        }
        wake.notify_all();
        worker.join();
    }
    // Erste Abfrage je Datei prüft sofort; danach gilt der letzte Stand, älter als 1 s wird nachgeprüft
    bool exists (const std::string& path)
    {
        {
            std::lock_guard<std::mutex> g (lock);
            if (auto it = entries.find (path); it != entries.end())
            {
                if (juce::Time::getMillisecondCounter() - it->second.checked > 1000 && pending.insert (path).second)
                    wake.notify_one();
                return it->second.exists;
            }
        }
        return check (path);
    }

private:
    bool check (const std::string& path)
    {
        const bool there = juce::File (juce::String::fromUTF8 (path.c_str())).existsAsFile();
        std::lock_guard<std::mutex> g (lock);
        entries[path] = { there, juce::Time::getMillisecondCounter() };
        return there;
    }
    void run ()
    {
        for (;;)
        {
            std::string path;
            {
                std::unique_lock<std::mutex> g (lock);
                wake.wait (g, [this] { return quit || ! pending.empty(); });
                if (quit) return;
                path = *pending.begin();
                pending.erase (pending.begin());
            }
            check (path);
        }
    }
    struct Entry { bool exists = false; juce::uint32 checked = 0; };
    std::mutex lock;
    std::condition_variable wake;
    std::map<std::string, Entry> entries;
    std::set<std::string> pending;
    bool quit = false;
    std::thread worker;
};
} // namespace avc::media
