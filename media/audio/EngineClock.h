// AVC Studio – gemeinsame Uhr für Cue-Engine, Audio und Video
// Läuft ein Audiogerät, ist die Uhr an dessen Samplezähler gekoppelt (Audio ist Master).
// Ohne Gerät läuft sie über die Systemuhr weiter – ohne Sprung beim Umschalten.
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>

namespace avc::media
{
class EngineClock
{
public:
    EngineClock() { baseSteady.store (steadyNs()); }

    // Aktuelle Zeit in Sekunden; monoton, von jedem Thread aufrufbar
    double now () const
    {
        double t;
        const std::int64_t s = steadyNs();
        if (deviceRunning.load (std::memory_order_acquire))
        {
            std::uint32_t seq0, seq1;
            double blockTime, blockLen;
            std::int64_t blockSteady;
            do
            {
                seq0 = seq.load (std::memory_order_acquire);
                blockTime = lastBlockTime.load (std::memory_order_relaxed);
                blockLen = lastBlockLength.load (std::memory_order_relaxed);
                blockSteady = lastBlockSteady.load (std::memory_order_relaxed);
                seq1 = seq.load (std::memory_order_acquire);
            } while (seq0 != seq1 || (seq0 & 1u) != 0);
            double since = (double) (s - blockSteady) * 1e-9;
            if (since < 0.0) since = 0.0;
            if (since > 2.0 * blockLen + 0.005) since = 2.0 * blockLen + 0.005; // Gerät hängt: nicht davonlaufen
            t = blockTime + since;
        }
        else
        {
            t = baseTime.load (std::memory_order_relaxed) + (double) (s - baseSteady.load (std::memory_order_relaxed)) * 1e-9;
        }
        // nie rückwärts laufen
        double prev = lastReturned.load (std::memory_order_relaxed);
        while (t > prev && ! lastReturned.compare_exchange_weak (prev, t, std::memory_order_relaxed)) {}
        return t > prev ? t : prev;
    }

    // ---- nur vom Audio-Thread
    // Wird zu Beginn jedes Audioblocks aufgerufen; liefert die Engine-Zeit des ersten Samples
    double beginBlock (int numSamples, double sampleRate)
    {
        const double len = numSamples / sampleRate;
        double start;
        if (! deviceRunning.load (std::memory_order_relaxed))
        {
            start = now();
            nextBlockTime = start;
            deviceRunning.store (true, std::memory_order_release);
        }
        start = nextBlockTime;
        // Läuft die Systemzeit dem Gerät deutlich davon (Aussetzer), nachziehen, damit Cues nicht „nachhängen“
        const double ref = lastReturned.load (std::memory_order_relaxed);
        if (start < ref - 0.25)
            start = ref;
        seq.fetch_add (1, std::memory_order_acq_rel);
        lastBlockTime.store (start, std::memory_order_relaxed);
        lastBlockLength.store (len, std::memory_order_relaxed);
        lastBlockSteady.store (steadyNs(), std::memory_order_relaxed);
        seq.fetch_add (1, std::memory_order_acq_rel);
        nextBlockTime = start + len;
        return start;
    }

    // Gerät gestoppt: auf Systemuhr umschalten (ohne Sprung)
    void deviceStopped ()
    {
        if (! deviceRunning.load()) return;
        const double t = now();
        baseSteady.store (steadyNs());
        baseTime.store (t);
        deviceRunning.store (false, std::memory_order_release);
    }

    bool isDeviceRunning () const { return deviceRunning.load(); }

private:
    static std::int64_t steadyNs ()
    {
        return std::chrono::duration_cast<std::chrono::nanoseconds> (std::chrono::steady_clock::now().time_since_epoch()).count();
    }

    std::atomic<bool> deviceRunning { false };
    std::atomic<std::uint32_t> seq { 0 };
    std::atomic<double> lastBlockTime { 0.0 }, lastBlockLength { 0.0 };
    std::atomic<std::int64_t> lastBlockSteady { 0 };
    std::atomic<double> baseTime { 0.0 };
    std::atomic<std::int64_t> baseSteady { 0 };
    mutable std::atomic<double> lastReturned { 0.0 };
    double nextBlockTime = 0.0; // nur Audio-Thread
};
} // namespace avc::media
