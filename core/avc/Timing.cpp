// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Timing.h"

#include <algorithm>
#include <cmath>

namespace avc
{
double shapeCurve (FadeCurve curve, double t, double shape)
{
    t = std::clamp (t, 0.0, 1.0);
    switch (curve)
    {
        case FadeCurve::Parametric: return std::pow (t, std::pow (4.0, std::clamp (shape, -1.0, 1.0)));
        case FadeCurve::Linear: return t;
        case FadeCurve::SCurve: return t * t * (3.0 - 2.0 * t);
        case FadeCurve::Sharp:  { const double u = 1.0 - t; return 1.0 - u * u * u; }
        case FadeCurve::Slow:   return t * t * t;
        case FadeCurve::Custom: break; // braucht die Tabelle: rampProgress/customCurve
    }
    return t;
}

double customCurve (const float* table, int count, double t)
{
    if (table == nullptr || count < 2) return std::clamp (t, 0.0, 1.0);
    const double pos = std::clamp (t, 0.0, 1.0) * (count - 1);
    const int i = std::min ((int) pos, count - 2);
    return table[i] + (table[i + 1] - table[i]) * (pos - i);
}

double rampProgress (const ParamRamp& r, double t)
{
    if (r.curve == FadeCurve::Custom) return customCurve (r.curveTable.data(), kCurveSamples, t);
    return shapeCurve (r.curve, t, r.shape);
}

double evaluateRamp (const ParamRamp& r, double startValue, double time)
{
    double endValue = r.relative ? startValue + r.to : r.to;
    if (r.hasFrom)
        startValue = r.from;
    if (r.relative && r.hasFrom)
        endValue = r.from + r.to;

    if (r.pathLen >= 2)
    {
        const double p0 = r.hasFrom ? r.from : startValue;
        const double tp = r.duration <= 0.0 ? (time >= r.startTime ? 1.0 : 0.0) : std::clamp ((time - r.startTime) / r.duration, 0.0, 1.0);
        const double k = rampProgress (r, tp);
        const double pos = k * (r.pathLen - 1);
        const int i = std::min ((int) pos, r.pathLen - 2);
        const double v = r.path[(size_t) i] + (r.path[(size_t) i + 1] - r.path[(size_t) i]) * (pos - i);
        if (r.relative) return p0 + (v - r.path[0]); // Pfad als Versatz zum Startwert
        // absolut: in den ersten 10 % vom Startwert auf den Pfad einblenden (kein Sprung)
        const double merge = std::min (1.0, k / 0.1);
        return p0 + (v - p0) * merge;
    }
    const double t = r.duration <= 0.0 ? (time >= r.startTime ? 1.0 : 0.0)
                                       : (time - r.startTime) / r.duration;
    if (t <= 0.0) return startValue;
    if (t >= 1.0) return endValue;

    const double k = rampProgress (r, t);
    if (r.param.isLevel())
    {
        const double a = std::max (startValue, kMinFadeDb);
        const double b = std::max (endValue, kMinFadeDb);
        return a + (b - a) * k;
    }
    return startValue + (endValue - startValue) * k;
}

void AutomatedValue::applyRamp (const ParamRamp& r)
{
    const double v0 = r.hasFrom ? r.from : valueAt (r.startTime);
    // vorherigen Verlauf bis zum Start der neuen Rampe einfrieren
    base = valueAt (r.startTime);
    ramp = r;
    ramp.hasFrom = true;
    ramp.from = v0;
    if (r.pathLen >= 2)
        ramp.to = r.relative ? v0 + (r.path[(size_t) r.pathLen - 1] - r.path[0]) : r.path[(size_t) r.pathLen - 1]; // Endwert für target()
    else if (r.relative)
    {
        ramp.relative = false;
        ramp.to = v0 + r.to;
    }
    startValue = v0;
    endValue = ramp.to;
    active = true;
}

double AutomatedValue::valueAt (double time) const
{
    if (! active)
        return base;
    if (time < ramp.startTime)
        return base;
    return evaluateRamp (ramp, startValue, time);
}

// ---------------------------------------------------------------- RateTimeline

namespace
{
    constexpr double kMinRate = 0.03, kMaxRate = 33.0;
}

void RateTimeline::reset (double r)
{
    rate.reset (std::clamp (r, kMinRate, kMaxRate));
    anchorElapsed = anchorPosition = 0.0;
    ramped = false;
}

double RateTimeline::rateAt (double e) const { return std::clamp (rate.valueAt (e), kMinRate, kMaxRate); }

void RateTimeline::applyRamp (const ParamRamp& r)
{
    anchorPosition = positionAt (r.startTime);
    anchorElapsed = r.startTime;
    rate.applyRamp (r);
    ramped = true;
    rampStart = r.startTime;
    rampEnd = r.startTime + std::max (0.0, r.duration);
}

double RateTimeline::integrate (double a, double b) const
{
    if (b <= a) return 0.0;
    double sum = 0.0;
    // konstante Abschnitte vor und nach der Rampe exakt, die Rampe selbst nach Simpson
    const double rs = ramped ? std::clamp (rampStart, a, b) : b;
    const double re = ramped ? std::clamp (rampEnd, a, b) : b;
    sum += (rs - a) * rateAt (a);
    if (re > rs)
    {
        constexpr int n = 32;
        const double h = (re - rs) / n;
        double s = rateAt (rs) + rateAt (re);
        for (int i = 1; i < n; ++i) s += rateAt (rs + i * h) * (i % 2 ? 4.0 : 2.0);
        sum += s * h / 3.0;
    }
    if (b > re) sum += (b - re) * rateAt (b);
    return sum;
}

double RateTimeline::positionAt (double e) const
{
    if (e >= anchorElapsed) return anchorPosition + integrate (anchorElapsed, e);
    return anchorPosition - (anchorElapsed - e) * rateAt (e); // vor dem Anker: Rate davor war konstant
}

double RateTimeline::elapsedForPosition (double p) const
{
    if (p <= anchorPosition) return anchorElapsed - (anchorPosition - p) / rateAt (anchorElapsed - 1e-9);
    const double end = std::max (anchorElapsed, ramped ? rampEnd : anchorElapsed);
    const double atEnd = positionAt (end);
    if (p >= atEnd) return end + (p - atEnd) / rateAt (end + 1e-9);
    double lo = anchorElapsed, hi = end; // Position wächst streng (Rate > 0): Halbierung
    for (int i = 0; i < 60; ++i)
    {
        const double mid = 0.5 * (lo + hi);
        (positionAt (mid) < p ? lo : hi) = mid;
    }
    return 0.5 * (lo + hi);
}

// ---------------------------------------------------------------- MediaTiming

double MediaTiming::effectiveEnd () const
{
    if (endTime < 0.0 || (fileDuration > 0.0 && endTime > fileDuration))
        return fileDuration;
    return endTime;
}

namespace
{
    int countFor (const MediaTiming& t, size_t i) { return i < t.sliceCounts.size() ? t.sliceCounts[i] : 1; }
}

double MediaTiming::actionDuration () const
{
    const double end = effectiveEnd();
    if (end <= startTime)
        return 0.0;
    if (loopCrossfade > 0.0)
    {
        // Mit Crossfade wird jeder Durchgang nach einem Rücksprung kürzer: Ablauf durchzählen
        MediaTiming plain = *this;
        plain.loopCrossfade = 0.0;
        const double without = plain.actionDuration();
        if (! std::isfinite (without)) return without;
        PlaybackProgram p;
        p.setup (*this);
        double total = 0.0;
        for (int guard = 0; guard < 200000 && ! p.finished(); ++guard)
        {
            const double step = p.segmentEnd() - p.position();
            total += step;
            p.advance (step, [] (double, double) {});
        }
        return total / std::max (rate, 1e-6);
    }

    double one = 0.0;
    bool infinite = false;
    double a = startTime;
    const size_t n = sliceMarkers.size();
    for (size_t i = 0; i <= n; ++i)
    {
        double b = i < n ? std::clamp (sliceMarkers[i], startTime, end) : end;
        const double len = std::max (0.0, b - a);
        const int c = countFor (*this, i);
        if (c < 0 && len > 0.0) infinite = true;
        else if (c > 0) one += len * c;
        a = b;
    }
    if (infinite || (playCount < 0 && one > 0.0))
        return kInfinite;
    const double total = one * std::max (playCount, 0);
    return total / std::max (rate, 1e-6);
}

std::string MediaTiming::validate () const
{
    const double end = effectiveEnd();
    if (fileDuration > 0.0 && end <= startTime)
        return "Startzeit liegt nicht vor der Endzeit";
    if (playCount == 0)
        return "Wiederholungen ist 0";
    if (rate < 0.03 || rate > 33.0)
        return "Rate muss zwischen 0,03 und 33 liegen";
    bool anyPlays = false;
    for (size_t i = 0; i <= sliceMarkers.size(); ++i)
        if (countFor (*this, i) != 0) anyPlays = true;
    if (! anyPlays)
        return "Alle Slices haben die Wiederholung 0";
    for (size_t i = 1; i < sliceMarkers.size(); ++i)
        if (sliceMarkers[i] - sliceMarkers[i - 1] < 0.05)
            return "Slice-Marker liegen näher als 0,05 s beieinander";
    if (sliceMarkers.size() + 1 > (size_t) PlaybackProgram::kMaxSegments)
        return "Zu viele Slices";
    return {};
}

// ------------------------------------------------------------ PlaybackProgram

void PlaybackProgram::setup (const MediaTiming& t)
{
    const double start = t.startTime;
    const double end = t.effectiveEnd();
    numSegs = 0;
    double a = start;
    const size_t n = std::min (t.sliceMarkers.size(), (size_t) kMaxSegments - 1);
    for (size_t i = 0; i <= n; ++i)
    {
        const double b = i < n ? std::clamp (t.sliceMarkers[i], start, end) : end;
        segStart[(size_t) numSegs] = a;
        segEnd[(size_t) numSegs] = b;
        segCount[(size_t) numSegs] = countFor (t, i);
        ++numSegs;
        a = b;
    }
    cueCount = t.playCount;
    cuePass = 0;
    stopAfterSegment = false;
    done = false;
    xf = std::max (0.0, t.loopCrossfade);
    if (! findPlayableFrom (0))
        done = true;
}

double PlaybackProgram::loopTarget (double& fade) const
{
    fade = 0.0;
    if (stopAfterSegment || done) return -1.0;
    auto len = [this] (int s) { return segEnd[(size_t) s] - segStart[(size_t) s]; };
    int target = -1;
    const int c = segCount[(size_t) seg];
    if (c < 0 || segPass + 1 < c)
        target = seg; // Abschnitt wiederholt sich
    else
    {
        for (int i = seg + 1; i < numSegs; ++i)
            if (segCount[(size_t) i] != 0 && len (i) > 0.0) return -1.0; // geht weiter (kein Rücksprung)
        if (cueCount < 0 || cuePass + 1 < cueCount)
            for (int i = 0; i < numSegs; ++i)
                if (segCount[(size_t) i] != 0 && len (i) > 0.0) { target = i; break; } // ganze Cue von vorn
    }
    if (target < 0) return -1.0;
    fade = std::min ({ xf, 0.5 * len (seg), 0.5 * len (target) });
    return segStart[(size_t) target];
}

bool PlaybackProgram::crossfadeAt (double& otherPos, double& g) const
{
    if (xf <= 0.0) return false;
    double fade;
    const double target = loopTarget (fade);
    if (target < 0.0 || fade <= 0.0) return false;
    const double start = segEnd[(size_t) seg] - fade;
    if (pos < start) return false;
    g = std::clamp ((pos - start) / fade, 0.0, 1.0);
    otherPos = target + (pos - start);
    return true;
}

void PlaybackProgram::jumpToSegment (int index, bool relative)
{
    if (done || numSegs <= 0) return;
    int target = std::clamp (relative ? seg + index : index, 0, numSegs - 1);
    const int dir = relative && index < 0 ? -1 : 1;
    auto playable = [this] (int s) { return segCount[(size_t) s] != 0 && segEnd[(size_t) s] > segStart[(size_t) s]; };
    while (target >= 0 && target < numSegs && ! playable (target)) target += dir;
    if (target < 0 || target >= numSegs) return; // nichts Spielbares in dieser Richtung
    stopAfterSegment = false;
    enterSegment (target);
}

bool PlaybackProgram::findPlayableFrom (int s)
{
    for (int i = s; i < numSegs; ++i)
        if (segCount[(size_t) i] != 0 && segEnd[(size_t) i] > segStart[(size_t) i])
        {
            enterSegment (i);
            return true;
        }
    return false;
}

void PlaybackProgram::enterSegment (int s)
{
    seg = s;
    segPass = 0;
    pos = segStart[(size_t) s];
}

void PlaybackProgram::nextPass ()
{
    // Rücksprung mit Crossfade: das Stück hinter dem Ziel lief schon in der Überblendung mit → dahinter weiter
    double fade = 0.0;
    const double jump = xf > 0.0 ? loopTarget (fade) : -1.0;
    nextPassPlain();
    if (jump >= 0.0 && fade > 0.0 && ! done) pos = jump + fade;
}

void PlaybackProgram::nextPassPlain ()
{
    ++segPass;
    if (stopAfterSegment)
    {
        done = true;
        return;
    }
    const int c = segCount[(size_t) seg];
    if (c < 0 || segPass < c)
    {
        pos = segStart[(size_t) seg];
        return;
    }
    if (findPlayableFrom (seg + 1))
        return;
    ++cuePass;
    if ((cueCount < 0 || cuePass < cueCount) && findPlayableFrom (0))
        return;
    done = true;
}

bool PlaybackProgram::seek (double elapsed)
{
    cuePass = 0;
    stopAfterSegment = false;
    done = false;
    if (! findPlayableFrom (0))
    {
        done = true;
        return false;
    }
    advance (elapsed, [] (double, double) {});
    return ! done;
}

void PlaybackProgram::devamp (DevampMode mode)
{
    if (done)
        return;
    switch (mode)
    {
        case DevampMode::NextSlice:
            segCount[(size_t) seg] = segPass + 1;
            break;
        case DevampMode::StopAfterSlice:
            stopAfterSegment = true;
            break;
        case DevampMode::EndCueLoop:
            for (int i = 0; i < numSegs; ++i)
                if (segCount[(size_t) i] < 0)
                    segCount[(size_t) i] = (i == seg ? segPass + 1 : 1);
            cueCount = cuePass + 1;
            break;
    }
}
} // namespace avc

namespace avc
{
double MediaTiming::snapToBar (double t) const
{
    const double bar = barLength();
    if (bar <= 0.0) return t;
    return std::max (0.0, firstBar + std::round ((t - firstBar) / bar) * bar);
}
} // namespace avc
