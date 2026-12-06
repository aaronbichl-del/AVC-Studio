// AVC Studio – Lautheitsmessung nach ITU-R BS.1770-4 / EBU R 128 (integrierte Lautheit in LUFS)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <vector>

namespace avc
{
// Fortlaufende Messung (Datei in Blöcken einlesen; braucht nur 100-ms-Summen, nicht die ganze Datei)
class LoudnessMeter
{
public:
    LoudnessMeter (int numChannels, double sampleRate);
    ~LoudnessMeter ();
    LoudnessMeter (const LoudnessMeter&) = delete;
    LoudnessMeter& operator= (const LoudnessMeter&) = delete;
    void process (const float* const* channels, int numSamples);
    double integrated () const; // LUFS, −inf bei Stille
    double peakDb () const;     // Sample-Peak in dBFS

private:
    struct Impl;
    Impl* impl;
};

// Integrierte Lautheit in LUFS (−inf bei Stille). channels: je Kanal ein Zeiger auf numSamples Werte.
// Kanalgewichte nach BS.1770: Kanäle 0–2 (L, R, C) 1,0; bei 5.1 sind Kanal 3 (LFE) ausgenommen und 4/5 (Ls, Rs) 1,41.
double integratedLoudness (const std::vector<const float*>& channels, int numSamples, double sampleRate);
// Spitzenpegel (Sample-Peak) in dBFS
double samplePeakDb (const std::vector<const float*>& channels, int numSamples);
// Trim in dB, damit die Lautheit den Zielwert erreicht, begrenzt so, dass die Spitze unter ceilingDb bleibt
double loudnessTrim (double measuredLufs, double targetLufs, double peakDb, double ceilingDb = -1.0);
} // namespace avc
