// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ObjectAudio.h"

#include <algorithm>
#include <cmath>

namespace avc
{
SpeakerPos defaultSpeakerPosition (int index, int count)
{
    if (count <= 1) return { 0.0, 1.0 };
    if (count == 2) return { index == 0 ? -1.0 : 1.0, 1.0 };
    // Kreis mit Radius 1, erster Lautsprecher bei −45° (vorn links)
    const double pi = 3.14159265358979323846;
    const double a = -pi / 4.0 + 2.0 * pi * index / count;
    return { std::sin (a), std::cos (a) };
}

SpeakerPos speakerPosition (const AudioPatch& p, int index)
{
    if (index >= 0 && index < (int) p.speakers.size()) return p.speakers[(size_t) index];
    return defaultSpeakerPosition (index, p.cueOutputs);
}

void objectPanGains (double x, double y, double spread, const double* spkX, const double* spkY, int count, float* gains)
{
    if (count <= 0) return;
    // Unschärfe: verhindert unendliche Pegel direkt am Lautsprecher, Spread macht das Objekt breiter
    const double blur = 0.15 + 1.5 * std::clamp (spread, 0.0, 1.0);
    double sum = 0.0;
    for (int i = 0; i < count; ++i)
    {
        const double dx = x - spkX[i], dy = y - spkY[i];
        const double d2 = dx * dx + dy * dy + blur * blur;
        const double g = 1.0 / std::sqrt (d2); // −6 dB je Entfernungsverdopplung
        gains[i] = (float) g;
        sum += g * g;
    }
    const double norm = sum > 0.0 ? 1.0 / std::sqrt (sum) : 0.0;
    for (int i = 0; i < count; ++i) gains[i] = (float) (gains[i] * norm);
}

std::vector<AudioObject> defaultObjects (int fileChannels)
{
    std::vector<AudioObject> out;
    const int n = std::clamp (fileChannels, 1, kMaxAudioObjects);
    for (int c = 0; c < n; ++c)
    {
        AudioObject o;
        o.name = "Objekt " + std::to_string (c + 1);
        o.x = n == 1 ? 0.0 : -0.8 + 1.6 * c / (n - 1);
        o.y = 0.5;
        o.channels = { c };
        out.push_back (o);
    }
    return out;
}
} // namespace avc
