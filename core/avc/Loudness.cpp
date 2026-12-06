// AVC Studio – Lautheitsmessung nach ITU-R BS.1770-4
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Loudness.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace avc
{
namespace
{
constexpr double kPi = 3.14159265358979323846;

struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1 = 0, z2 = 0;
    double process (double x)
    {
        const double y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }
};

// K-Filter (Vorfilter „Hochregal“ + RLB-Hochpass) für beliebige Abtastraten (Koeffizienten nach BS.1770, aus
// den analogen Parametern abgeleitet, wie in libebur128)
void kFilter (double rate, Biquad& shelf, Biquad& highpass)
{
    {
        const double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
        const double K = std::tan (kPi * f0 / rate);
        const double Vh = std::pow (10.0, G / 20.0), Vb = std::pow (Vh, 0.4996667741545416);
        const double a0 = 1.0 + K / Q + K * K;
        shelf.b0 = (Vh + Vb * K / Q + K * K) / a0;
        shelf.b1 = 2.0 * (K * K - Vh) / a0;
        shelf.b2 = (Vh - Vb * K / Q + K * K) / a0;
        shelf.a1 = 2.0 * (K * K - 1.0) / a0;
        shelf.a2 = (1.0 - K / Q + K * K) / a0;
    }
    {
        const double f0 = 38.13547087602444, Q = 0.5003270373238773;
        const double K = std::tan (kPi * f0 / rate);
        const double a0 = 1.0 + K / Q + K * K;
        highpass.b0 = 1.0;
        highpass.b1 = -2.0;
        highpass.b2 = 1.0;
        highpass.a1 = 2.0 * (K * K - 1.0) / a0;
        highpass.a2 = (1.0 - K / Q + K * K) / a0;
    }
}

double weightFor (int ch, int numChannels)
{
    if (numChannels >= 6) // 5.1: L R C LFE Ls Rs
    {
        if (ch == 3) return 0.0;
        if (ch >= 4) return 1.41;
    }
    return 1.0;
}
} // namespace

struct LoudnessMeter::Impl
{
    int nc = 0, step = 1, pos = 0;
    std::vector<Biquad> shelf, hp;
    std::vector<double> weights;
    double acc = 0.0;               // gewichtete Quadratsumme des laufenden 100-ms-Abschnitts
    std::vector<double> segments;   // mittlere Leistung je Abschnitt
    float peak = 0.0f;
};

LoudnessMeter::LoudnessMeter (int numChannels, double rate) : impl (new Impl)
{
    impl->nc = std::max (0, numChannels);
    impl->step = std::max (1, (int) std::lround (rate * 0.1));
    impl->shelf.resize ((size_t) impl->nc);
    impl->hp.resize ((size_t) impl->nc);
    for (int ch = 0; ch < impl->nc; ++ch)
    {
        kFilter (rate, impl->shelf[(size_t) ch], impl->hp[(size_t) ch]);
        impl->weights.push_back (weightFor (ch, impl->nc));
    }
}

LoudnessMeter::~LoudnessMeter () { delete impl; }

void LoudnessMeter::process (const float* const* x, int n)
{
    auto& m = *impl;
    for (int i = 0; i < n; ++i)
    {
        for (int ch = 0; ch < m.nc; ++ch)
        {
            const float v = x[ch][i];
            m.peak = std::max (m.peak, std::abs (v));
            if (m.weights[(size_t) ch] == 0.0) continue;
            const double y = m.hp[(size_t) ch].process (m.shelf[(size_t) ch].process ((double) v));
            m.acc += m.weights[(size_t) ch] * y * y;
        }
        if (++m.pos == m.step)
        {
            m.segments.push_back (m.acc / m.step);
            m.acc = 0.0;
            m.pos = 0;
        }
    }
}

double LoudnessMeter::integrated () const
{
    const auto& seg = impl->segments;
    if (seg.size() < 4) return -std::numeric_limits<double>::infinity();
    // Blöcke = 4 Abschnitte (400 ms, 75 % Überlappung)
    std::vector<double> blocks;
    for (size_t s = 0; s + 3 < seg.size(); ++s) blocks.push_back ((seg[s] + seg[s + 1] + seg[s + 2] + seg[s + 3]) / 4.0);
    auto lufs = [] (double p) { return -0.691 + 10.0 * std::log10 (p); };
    // absolutes Gate −70 LUFS, dann relatives Gate −10 LU unter dem Mittel
    double sum = 0.0;
    int count = 0;
    for (double b : blocks) if (b > 0 && lufs (b) > -70.0) { sum += b; ++count; }
    if (count == 0) return -std::numeric_limits<double>::infinity();
    const double relGate = lufs (sum / count) - 10.0;
    sum = 0.0;
    count = 0;
    for (double b : blocks) if (b > 0 && lufs (b) > -70.0 && lufs (b) > relGate) { sum += b; ++count; }
    return count == 0 ? -std::numeric_limits<double>::infinity() : lufs (sum / count);
}

double LoudnessMeter::peakDb () const
{
    return impl->peak > 0.0f ? 20.0 * std::log10 ((double) impl->peak) : -std::numeric_limits<double>::infinity();
}

double integratedLoudness (const std::vector<const float*>& channels, int n, double rate)
{
    if (channels.empty() || n <= 0 || rate <= 0) return -std::numeric_limits<double>::infinity();
    LoudnessMeter m ((int) channels.size(), rate);
    m.process (channels.data(), n);
    return m.integrated();
}

double samplePeakDb (const std::vector<const float*>& channels, int n)
{
    float peak = 0.0f;
    for (auto* x : channels)
        for (int i = 0; i < n; ++i) peak = std::max (peak, std::abs (x[i]));
    return peak > 0.0f ? 20.0 * std::log10 ((double) peak) : -std::numeric_limits<double>::infinity();
}

double loudnessTrim (double measured, double target, double peakDb, double ceilingDb)
{
    if (! std::isfinite (measured)) return 0.0;
    double trim = target - measured;
    if (std::isfinite (peakDb)) trim = std::min (trim, ceilingDb - peakDb); // nicht übersteuern
    return std::clamp (trim, -40.0, 24.0);
}
} // namespace avc
