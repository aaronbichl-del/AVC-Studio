// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ExternalOutput.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace avc::media
{
namespace
{
    size_t pow2Above (size_t n)
    {
        size_t p = 1;
        while (p < n) p <<= 1;
        return p;
    }
}

ExternalOutput::ExternalOutput (int ch, double writeRate, double readRate, int latencyFrames, int maxBlock)
    : numChannels (std::max (1, ch)),
      capacity (pow2Above ((size_t) std::max (4096, 8 * (latencyFrames + maxBlock)))),
      baseRatio (writeRate > 0.0 && readRate > 0.0 ? writeRate / readRate : 1.0),
      target ((double) std::max (64, latencyFrames))
{
    ring.assign ((size_t) numChannels, std::vector<float> (capacity, 0.0f));
    scratch.assign ((size_t) numChannels, std::vector<float> ((size_t) std::max (64, maxBlock), 0.0f));
}

void ExternalOutput::clearScratch (int n)
{
    for (auto& s : scratch) std::fill (s.begin(), s.begin() + std::min ((size_t) n, s.size()), 0.0f);
}

void ExternalOutput::commit (int n)
{
    const std::uint64_t w = written.load (std::memory_order_relaxed);
    n = std::min (n, (int) scratch.front().size());
    for (int c = 0; c < numChannels; ++c)
        for (int i = 0; i < n; ++i)
            ring[(size_t) c][(size_t) ((w + (std::uint64_t) i) & (capacity - 1))] = scratch[(size_t) c][(size_t) i];
    written.store (w + (std::uint64_t) n, std::memory_order_release);
}

double ExternalOutput::fillFrames () const
{
    return (double) written.load (std::memory_order_acquire) - readPos;
}

double ExternalOutput::readSample (int c, double pos) const
{
    // kubische Interpolation (Catmull-Rom) zwischen vier Stützstellen
    const auto i1 = (std::uint64_t) std::floor (pos);
    const float t = (float) (pos - std::floor (pos));
    const auto& r = ring[(size_t) c];
    auto at = [&] (std::uint64_t k) { return r[(size_t) (k & (capacity - 1))]; };
    const float y0 = at (i1 == 0 ? 0 : i1 - 1), y1 = at (i1), y2 = at (i1 + 1), y3 = at (i1 + 2);
    return y1 + 0.5f * t * (y2 - y0 + t * (2.0f * y0 - 5.0f * y1 + 4.0f * y2 - y3 + t * (3.0f * (y1 - y2) + y3 - y0)));
}

void ExternalOutput::read (float* const* out, int outChannels, int n)
{
    const double avail = (double) written.load (std::memory_order_acquire);
    if (! started)
    {
        // erst starten, wenn die Ziel-Latenz gefüllt ist
        if (avail < target + 4.0)
        {
            for (int c = 0; c < outChannels; ++c) if (out[c] != nullptr) std::fill (out[c], out[c] + n, 0.0f);
            return;
        }
        readPos = avail - target;
        started = true;
        smoothed = 0.0;
    }
    // Regelung: geglätteter Füllstand → Leserate. PI-Regler, kritisch gedämpft mit ca. 10 s Zeitkonstante
    // (je 256 Frames): Restwelligkeit unter 0,03 % (nicht hörbar), Uhrenabweichungen bis 0,5 % werden ausgeglichen.
    const double e = avail - readPos - target;            // Abweichung in Frames
    const double scale = n / 256.0;
    smoothed += std::min (1.0, 0.002 * scale) * (e - smoothed);
    constexpr double kp = 4.2e-6, ki = 1.1e-9;
    integral = std::clamp (integral + ki * smoothed * scale, -0.005, 0.005);
    const double r = baseRatio * (1.0 + std::clamp (kp * smoothed + integral, -0.005, 0.005));
    ratio.store (r, std::memory_order_relaxed);

    const double needed = readPos + r * n + 3.0;
    if (needed > avail || avail - readPos > (double) capacity - 8.0)
    {
        // Unterlauf (Hauptgerät steht) oder Überlauf: still ausgeben und neu einschwingen
        underrunCount.fetch_add (1, std::memory_order_relaxed);
        started = false;
        integral = 0.0;
        for (int c = 0; c < outChannels; ++c) if (out[c] != nullptr) std::fill (out[c], out[c] + n, 0.0f);
        return;
    }
    for (int c = 0; c < outChannels; ++c)
    {
        if (out[c] == nullptr) continue;
        if (c >= numChannels) { std::fill (out[c], out[c] + n, 0.0f); continue; }
        double p = readPos;
        for (int i = 0; i < n; ++i, p += r) out[c][i] = (float) readSample (c, p);
    }
    readPos += r * n;
}
} // namespace avc::media
