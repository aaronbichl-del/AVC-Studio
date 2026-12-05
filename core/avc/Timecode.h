// SPDX-License-Identifier: AGPL-3.0-or-later
// AVC Studio – SMPTE-Timecode: Umrechnung (inkl. echtem Drop-Frame) sowie LTC-Erzeugung und -Erkennung
#pragma once

#include "Types.h"

#include <array>
#include <cstdint>

namespace avc
{
struct TimecodeLabel
{
    int hours = 0, minutes = 0, seconds = 0, frames = 0;
};

double timecodeFps (TimecodeFormat f);  // tatsächliche Bildrate (29,97 bei Drop-Frame)
int timecodeBase (TimecodeFormat f);    // Bilder je Timecode-Sekunde (24/25/30)
std::int64_t timecodeFramesPerDay (TimecodeFormat f);

// Bildnummer ↔ Anzeige (Drop-Frame: Bild 0 und 1 jeder Minute entfallen, außer jeder 10. Minute)
TimecodeLabel timecodeLabelFromFrame (std::int64_t frame, TimecodeFormat f);
std::int64_t timecodeFrameFromLabel (const TimecodeLabel& l, TimecodeFormat f);
TimecodeLabel timecodeFromSeconds (double seconds, TimecodeFormat f);
double timecodeToSeconds (const TimecodeLabel& l, TimecodeFormat f);

// Erzeugt LTC (SMPTE 12M, biphase mark) Sample für Sample; ohne Allokation, für den Audio-Thread
class LtcEncoder
{
public:
    void reset (double sampleRate, TimecodeFormat format, double startSeconds, float amplitude);
    float next ();
    TimecodeLabel current () const { return timecodeLabelFromFrame (frame, format); }

private:
    void encodeFrame ();

    TimecodeFormat format = TimecodeFormat::Fps25;
    std::int64_t frame = 0;
    std::array<std::uint8_t, 80> bits {};
    int bit = 0;
    double phase = 0.0, inc = 0.0;
    bool halfDone = false;
    float level = 1.0f, out = 0.0f, smooth = 1.0f, amp = 0.5f;
};

// Erkennt LTC in einem Audiosignal (vorwärts laufend, 24–30 Bilder/s)
class LtcDecoder
{
public:
    explicit LtcDecoder (double sampleRate = 48000.0) { reset (sampleRate); }
    void reset (double sampleRate);
    // true, wenn mit diesem Sample ein vollständiger Rahmen erkannt wurde (Rahmen endet hier)
    bool push (float sample, TimecodeLabel& out, bool& dropFrame);

private:
    void pushBit (int b);
    double sr = 48000.0, period = 24.0;
    std::int64_t sinceEdge = 0;
    bool high = false, halfPending = false;
    std::array<std::uint8_t, 80> ring {};
    int head = 0, count = 0;
    std::uint16_t sync = 0;
    bool ready = false;
    TimecodeLabel last;
    bool lastDrop = false;
};
} // namespace avc
