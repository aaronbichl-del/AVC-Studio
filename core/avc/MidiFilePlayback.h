// SPDX-License-Identifier: AGPL-3.0-or-later
// AVC Studio – Ablauf einer MIDI-Datei (Tempo, Durchläufe, Pause, Einstieg mitten in der Datei)
#pragma once

#include <algorithm>
#include <cmath>
#include <optional>
#include <vector>

namespace avc
{
class MidiFilePlayback
{
public:
    // times: Zeitpunkte der Ereignisse in Dateisekunden (aufsteigend); offset: Echtzeit seit Cue-Start (Laden bei Zeit)
    void start (const std::vector<double>* eventTimes, double fileDuration, double rate, int count, double atTime, double offset)
    {
        times = eventTimes;
        duration = fileDuration;
        speed = std::clamp (rate, 0.03, 33.0);
        playCount = count;
        startAt = atTime;
        fileOffset = std::max (0.0, offset) * speed;
        pass = 0;
        if (duration > 0.0)
        {
            pass = (int) std::floor (fileOffset / duration);
            if (playCount >= 0) pass = std::min (pass, std::max (0, playCount - 1));
        }
        next = 0;
        const double inPass = fileOffset - pass * duration;
        while (next < times->size() && (*times)[next] < inPass) ++next;
        paused = 0.0;
        pausedAt.reset();
        stopAt.reset();
        finished.reset();
    }

    void stop (double at) { stopAt = at; }
    void pause (double at) { if (! pausedAt) pausedAt = at; }
    void resume (double at)
    {
        if (! pausedAt) return;
        paused += std::max (0.0, at - *pausedAt);
        pausedAt.reset();
    }
    bool isPaused () const { return pausedAt.has_value(); }
    std::optional<double> finishedAt () const { return finished; }

    // Ruft send (index) für alle bis now fälligen Ereignisse; liefert true, wenn die Wiedergabe gerade endete
    template <typename Send>
    bool run (double now, Send&& send)
    {
        if (finished || pausedAt || now < startAt || times == nullptr) return false;
        if (stopAt && now >= *stopAt) { finished = *stopAt; return true; }
        double t = (now - startAt - paused) * speed + fileOffset - pass * duration;
        while (t >= duration)
        {
            for (; next < times->size(); ++next) send (next); // Rest des Durchlaufs
            if (playCount >= 0 && pass + 1 >= playCount)
            {
                finished = startAt + paused + (duration * (pass + 1) - fileOffset) / speed;
                return true;
            }
            if (duration <= 0.0) return false;
            ++pass;
            next = 0;
            t -= duration;
        }
        while (next < times->size() && (*times)[next] <= t) send (next++);
        return false;
    }

private:
    const std::vector<double>* times = nullptr;
    double duration = 0.0, speed = 1.0, startAt = 0.0, fileOffset = 0.0, paused = 0.0;
    int playCount = 1, pass = 0;
    size_t next = 0;
    std::optional<double> pausedAt, stopAt, finished;
};
} // namespace avc
