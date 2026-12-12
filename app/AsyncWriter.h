// AVC Studio – schreibt Protokolle in einem eigenen Thread, damit GO nie auf die Festplatte wartet
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <condition_variable>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>

namespace avc::app
{
class AsyncWriter
{
public:
    AsyncWriter () : worker ([this] { run(); }) {}
    ~AsyncWriter () // schreibt alles Offene noch weg
    {
        {
            std::lock_guard<std::mutex> g (lock);
            quit = true;
        }
        wake.notify_all();
        worker.join();
    }
    void post (std::function<void()> job)
    {
        {
            std::lock_guard<std::mutex> g (lock);
            if (jobs.size() >= 2000) jobs.pop_front(); // hängendes Laufwerk: Speicher begrenzen
            jobs.push_back (std::move (job));
        }
        wake.notify_one();
    }

private:
    void run ()
    {
        for (;;)
        {
            std::function<void()> job;
            {
                std::unique_lock<std::mutex> g (lock);
                wake.wait (g, [this] { return quit || ! jobs.empty(); });
                if (jobs.empty()) return;
                job = std::move (jobs.front());
                jobs.pop_front();
            }
            job();
        }
    }
    std::mutex lock;
    std::condition_variable wake;
    std::deque<std::function<void()>> jobs;
    bool quit = false;
    std::thread worker; // zuletzt: startet, wenn alles andere steht
};
} // namespace avc::app
