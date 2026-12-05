// AVC Studio – Ausgabe auf ein weiteres Audiogerät mit eigenem Takt
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <atomic>
#include <cstdint>
#include <vector>

namespace avc::media
{
// Brücke zwischen dem Takt des Hauptgeräts (schreibt) und einem weiteren Gerät (liest).
// Ein Ringpuffer je Kanal, ein Schreiber und ein Leser ohne Sperren. Der Leser gleicht
// Abweichungen der Takte (und unterschiedliche Abtastraten) durch fein geregeltes Resampling aus:
// der Füllstand wird auf die Ziel-Latenz gehalten, ohne Knacken oder hörbare Tonhöhenänderung.
class ExternalOutput
{
public:
    ExternalOutput (int channels, double writeRate, double readRate, int latencyFrames, int maxBlock);

    int channels () const { return numChannels; }

    // ---- Audio-Thread des Hauptgeräts
    // Arbeitsbereich für einen Block (gelöscht); danach commit (n) hängt ihn an den Ring an
    float* channel (int c) { return scratch[(size_t) c].data(); }
    void clearScratch (int n);
    void commit (int n);

    // ---- Audio-Thread des weiteren Geräts
    void read (float* const* out, int numChannels, int numSamples);

    // Für Anzeige/Tests
    double fillFrames () const;
    double currentRatio () const { return ratio.load (std::memory_order_relaxed); }
    int underruns () const { return underrunCount.load (std::memory_order_relaxed); }

private:
    double readSample (int c, double pos) const;

    const int numChannels;
    const size_t capacity;          // Frames im Ring (Zweierpotenz)
    const double baseRatio;         // Schreib- zu Leserate
    const double target;            // Ziel-Füllstand in Frames
    std::vector<std::vector<float>> ring, scratch;
    std::atomic<std::uint64_t> written { 0 }; // geschriebene Frames gesamt
    double readPos = 0.0;                     // nur Leser: Position in geschriebenen Frames
    bool started = false;
    double integral = 0.0, smoothed = 0.0;
    std::atomic<double> ratio { 1.0 };
    std::atomic<int> underrunCount { 0 };
};
} // namespace avc::media
