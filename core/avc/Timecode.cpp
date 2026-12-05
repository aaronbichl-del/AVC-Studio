// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Timecode.h"

#include <algorithm>
#include <cmath>

namespace avc
{
double timecodeFps (TimecodeFormat f)
{
    switch (f)
    {
        case TimecodeFormat::Fps24: return 24.0;
        case TimecodeFormat::Fps25: return 25.0;
        case TimecodeFormat::Fps2997Drop: return 30000.0 / 1001.0;
        case TimecodeFormat::Fps30: return 30.0;
    }
    return 25.0;
}

int timecodeBase (TimecodeFormat f)
{
    return f == TimecodeFormat::Fps24 ? 24 : f == TimecodeFormat::Fps25 ? 25 : 30;
}

std::int64_t timecodeFramesPerDay (TimecodeFormat f)
{
    // Drop-Frame: 24 h × 6 × 17982 Bilder je 10 Minuten
    return f == TimecodeFormat::Fps2997Drop ? (std::int64_t) 24 * 6 * 17982 : (std::int64_t) 24 * 3600 * timecodeBase (f);
}

TimecodeLabel timecodeLabelFromFrame (std::int64_t n, TimecodeFormat f)
{
    const std::int64_t day = timecodeFramesPerDay (f);
    n = ((n % day) + day) % day;
    if (f == TimecodeFormat::Fps2997Drop)
    {
        const std::int64_t d = n / 17982, m = n % 17982;
        n += 18 * d + (m > 2 ? 2 * ((m - 2) / 1798) : 0);
    }
    const int base = timecodeBase (f);
    TimecodeLabel l;
    l.frames = (int) (n % base);
    const std::int64_t secs = n / base;
    l.seconds = (int) (secs % 60);
    l.minutes = (int) ((secs / 60) % 60);
    l.hours = (int) ((secs / 3600) % 24);
    return l;
}

std::int64_t timecodeFrameFromLabel (const TimecodeLabel& l, TimecodeFormat f)
{
    const int base = timecodeBase (f);
    std::int64_t n = ((std::int64_t) l.hours * 3600 + l.minutes * 60 + l.seconds) * base + l.frames;
    if (f == TimecodeFormat::Fps2997Drop)
    {
        const std::int64_t mins = (std::int64_t) l.hours * 60 + l.minutes;
        n -= 2 * (mins - mins / 10);
    }
    return n;
}

TimecodeLabel timecodeFromSeconds (double s, TimecodeFormat f)
{
    return timecodeLabelFromFrame ((std::int64_t) std::floor (std::max (0.0, s) * timecodeFps (f) + 1e-6), f);
}

double timecodeToSeconds (const TimecodeLabel& l, TimecodeFormat f)
{
    return (double) timecodeFrameFromLabel (l, f) / timecodeFps (f);
}

// ===================================================================== LTC erzeugen

void LtcEncoder::reset (double sampleRate, TimecodeFormat f, double startSeconds, float amplitude)
{
    format = f;
    frame = (std::int64_t) std::floor (std::max (0.0, startSeconds) * timecodeFps (f) + 1e-6);
    inc = timecodeFps (f) * 80.0 / sampleRate;
    phase = 0.0;
    bit = 0;
    halfDone = false;
    level = 1.0f;
    out = 0.0f;
    amp = amplitude;
    // Flanken mit ~25 µs Anstiegszeit (SMPTE 12M) statt hartem Rechteck
    smooth = (float) (1.0 - std::exp (-1.0 / (sampleRate * 12.5e-6)));
    encodeFrame();
}

void LtcEncoder::encodeFrame ()
{
    const auto l = timecodeLabelFromFrame (frame, format);
    bits.fill (0);
    auto put = [this] (int at, int n, int v) { for (int i = 0; i < n; ++i) bits[(size_t) (at + i)] = (std::uint8_t) ((v >> i) & 1); };
    put (0, 4, l.frames % 10);
    put (8, 2, l.frames / 10);
    bits[10] = format == TimecodeFormat::Fps2997Drop ? 1 : 0;
    put (16, 4, l.seconds % 10);
    put (24, 3, l.seconds / 10);
    put (32, 4, l.minutes % 10);
    put (40, 3, l.minutes / 10);
    put (48, 4, l.hours % 10);
    put (56, 2, l.hours / 10);
    static constexpr std::uint8_t syncWord[16] = { 0, 0, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1 };
    for (int i = 0; i < 16; ++i) bits[(size_t) (64 + i)] = syncWord[i];
    // Polaritätsbit: gerade Anzahl Einsen, damit jeder Rahmen mit derselben Flanke beginnt
    int ones = 0;
    for (auto b : bits) ones += b;
    if (ones % 2 != 0) bits[format == TimecodeFormat::Fps25 ? 59u : 27u] = 1;
}

float LtcEncoder::next ()
{
    out += (level * amp - out) * smooth;
    const float y = out;
    phase += inc;
    if (! halfDone && bits[(size_t) bit] != 0 && phase >= 0.5)
    {
        level = -level;
        halfDone = true;
    }
    if (phase >= 1.0)
    {
        phase -= 1.0;
        level = -level;
        halfDone = false;
        if (++bit == 80)
        {
            bit = 0;
            frame = (frame + 1) % timecodeFramesPerDay (format);
            encodeFrame();
        }
    }
    return y;
}

// ===================================================================== LTC erkennen

void LtcDecoder::reset (double sampleRate)
{
    sr = sampleRate;
    period = sr / (80.0 * 25.0);
    sinceEdge = 0;
    high = false;
    halfPending = false;
    head = count = 0;
    sync = 0;
}

bool LtcDecoder::push (float x, TimecodeLabel& outLabel, bool& dropFrame)
{
    ++sinceEdge;
    // Nulldurchgänge mit Hysterese
    const bool h = x > 0.02f ? true : x < -0.02f ? false : high;
    if (h == high)
    {
        if ((double) sinceEdge > period * 3.0) { halfPending = false; count = 0; } // Pause im Signal
        return false;
    }
    high = h;
    const double d = (double) sinceEdge;
    sinceEdge = 0;
    // Bitlänge nur in plausiblen Grenzen nachführen (20–35 Bilder/s, Varispeed eingeschlossen)
    const double minP = sr / (80.0 * 35.0), maxP = sr / (80.0 * 20.0);
    ready = false;
    if (d < period * 0.75)
    {
        period = std::clamp (period + 0.05 * (2.0 * d - period), minP, maxP);
        if (! halfPending) { halfPending = true; return false; }
        halfPending = false;
        pushBit (1);
    }
    else if (d < period * 1.5)
    {
        period = std::clamp (period + 0.05 * (d - period), minP, maxP);
        if (halfPending) { halfPending = false; count = 0; return false; } // aus dem Takt: neu einrasten
        pushBit (0);
    }
    else
    {
        halfPending = false;
        count = 0;
        return false;
    }
    if (ready)
    {
        outLabel = last;
        dropFrame = lastDrop;
    }
    return ready;
}

void LtcDecoder::pushBit (int b)
{
    ring[(size_t) head] = (std::uint8_t) b;
    head = (head + 1) % 80;
    count = std::min (count + 1, 80);
    sync = (std::uint16_t) ((sync << 1) | (b & 1));
    if (sync != 0x3FFD || count < 80) return;
    // Der Ring enthält jetzt genau einen Rahmen; head zeigt auf Bit 0
    auto get = [this] (int at, int n)
    {
        int v = 0;
        for (int i = 0; i < n; ++i) v |= ring[(size_t) ((head + at + i) % 80)] << i;
        return v;
    };
    TimecodeLabel l;
    const int fu = get (0, 4), su = get (16, 4), mu = get (32, 4), hu = get (48, 4);
    l.frames = fu + 10 * get (8, 2);
    l.seconds = su + 10 * get (24, 3);
    l.minutes = mu + 10 * get (40, 3);
    l.hours = hu + 10 * get (56, 2);
    if (fu > 9 || su > 9 || mu > 9 || hu > 9 || l.frames >= 30 || l.seconds >= 60 || l.minutes >= 60 || l.hours >= 24)
        return;
    last = l;
    lastDrop = get (10, 1) != 0;
    ready = true;
}
} // namespace avc
