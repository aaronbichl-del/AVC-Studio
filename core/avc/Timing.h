// AVC Studio – Zeitberechnung: Überblendkurven, Rampen, Loops und Slices
// Alles hier ist echtzeitsicher (keine Allokation nach dem Einrichten), damit
// Audio- und Video-Thread dieselbe Mathematik wie der Kern verwenden.
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Types.h"

#include <array>
#include <cmath>
#include <vector>

namespace avc
{
// Formt den Fortschritt t ∈ [0, 1] gemäß der Kurve
// shape: nur für Parametric, −1 (schnell am Anfang) … 0 (linear) … 1 (langsam am Anfang)
double shapeCurve (FadeCurve curve, double t, double shape = 0.0);

// Frei gezeichnete Kurve: Werte bei gleichmäßig verteiltem Fortschritt (0 … 1), linear verbunden
constexpr int kCurveSamples = 33;
double customCurve (const float* table, int count, double t);

// 2D-Pfad-Fades: Verlauf eines Parameters entlang eines Pfades, gleichmäßig abgetastet
constexpr int kRampPathSamples = 64;

// Welche Eigenschaft eines laufenden Cues eine Rampe verändert
struct ParamId
{
    enum class Kind : std::uint8_t
    {
        MainLevel,   // dB, Hauptpegel des Cues
        OutputLevel, // dB, Pegel eines Cue-Ausgangs (a = Ausgang)
        Crosspoint,  // dB, Matrixpunkt (a = Dateikanal, b = Cue-Ausgang)
        Opacity,     // 0 … 1
        TranslateX, TranslateY, // Pixel
        ScaleX, ScaleY,         // Faktor
        RotateX, RotateY, RotateZ, // Grad
        Rate,        // Abspielgeschwindigkeit
        ObjectX, ObjectY, // Objekt-Audio: Position im Raum (−1 … 1), a = Objekt
        EffectParam      // Plugin-Parameter (normiert 0 … 1), a = Effekt in der Liste des Cues, b = Parameter
    };
    Kind kind = Kind::MainLevel;
    int a = 0, b = 0;

    bool isLevel () const { return kind == Kind::MainLevel || kind == Kind::OutputLevel || kind == Kind::Crosspoint; }
    bool isObject () const { return kind == Kind::ObjectX || kind == Kind::ObjectY; }
    bool isAudio () const { return isLevel() || isObject() || kind == Kind::EffectParam; }
    bool operator== (const ParamId& o) const { return kind == o.kind && a == o.a && b == o.b; }
};

// Zeitlich festgelegte Wertänderung (Fade). Zeiten in Sekunden auf der Engine-Uhr.
struct ParamRamp
{
    ParamId param;
    bool hasFrom = false;  // false: Startwert = aktueller Wert zum Startzeitpunkt
    double from = 0.0;
    double to = 0.0;
    bool relative = false; // to ist eine Änderung (dB bzw. Einheit) statt ein Zielwert
    double startTime = 0.0;
    double duration = 0.0;
    FadeCurve curve = FadeCurve::SCurve;
    double shape = 0.0;    // Parametric
    std::array<float, kCurveSamples> curveTable {}; // Custom (feste Größe: keine Allokation im Audio-Thread)
    // Pfad: Werte bei gleichmäßigem Fortschritt (pathLen ≥ 2 ersetzt from/to); feste Größe, damit
    // Rampen ohne Allokation durch die Audio-Warteschlange gehen
    std::array<float, kRampPathSamples> path {};
    int pathLen = 0;
};

// Wert einer Rampe zum Zeitpunkt time, wenn der Startwert feststeht.
// Pegel werden in dB überblendet; −∞ wird dabei als kMinFadeDb behandelt.
double evaluateRamp (const ParamRamp& ramp, double startValue, double time);

// Einfacher Automationsspeicher für einen Parameter (eine aktive Rampe).
// Wird von Audio- und Video-Wiedergabe benutzt.
class AutomatedValue
{
public:
    void reset (double value) { base = value; active = false; }
    void setImmediate (double value) { base = value; active = false; }
    // Übernimmt eine neue Rampe; der Startwert ist der Wert zum Startzeitpunkt der Rampe.
    void applyRamp (const ParamRamp& r);
    double valueAt (double time) const;
    bool isRamping (double time) const { return active && time < ramp.startTime + ramp.duration; }
    double target () const { return active ? endValue : base; }

private:
    double base = 0.0;      // Wert vor bzw. ohne Rampe
    bool active = false;
    ParamRamp ramp;
    double startValue = 0.0;
    double endValue = 0.0;
};

// Fortschritt (0 … 1) einer Rampe gemäß ihrer Kurve
double rampProgress (const ParamRamp& r, double t);

// Medienposition bei veränderlicher Rate (Rate-Fades bei Video): Position = ∫ Rate dt.
// Zeiten sind Aktionszeit (Sekunden seit Start der Wiedergabe, ohne Pausen).
class RateTimeline
{
public:
    void reset (double rate);
    void applyRamp (const ParamRamp& r);               // r.startTime/duration in Aktionszeit
    double positionAt (double elapsed) const;
    double elapsedForPosition (double position) const; // wann die Position erreicht ist
    double rateAt (double elapsed) const;

private:
    double integrate (double a, double b) const;       // ∫ Rate von a bis b (b ≥ a)
    double anchorElapsed = 0.0, anchorPosition = 0.0;
    AutomatedValue rate;
    bool ramped = false;
    double rampStart = 0.0, rampEnd = 0.0;
};

// Wiedergabe-Abschnitt einer Mediendatei: Start/Ende, Wiederholungen, Slices
struct MediaTiming
{
    double fileDuration = 0.0; // Sekunden, 0 = unbekannt
    double startTime = 0.0;
    double endTime = -1.0;     // < 0: Dateiende
    int playCount = 1;         // −1 = endlos
    // Slices: k Marker teilen [Start, Ende] in k+1 Abschnitte.
    // sliceCounts[i] = Wiederholungen von Abschnitt i (−1 endlos, 0 überspringen); fehlende Einträge = 1
    std::vector<double> sliceMarkers; // Dateisekunden, aufsteigend
    std::vector<int> sliceCounts;
    double rate = 1.0;
    double loopCrossfade = 0.0; // Überblendzeit am Loop-Punkt (Dateisekunden; 0 = harter Sprung)

    // Taktraster zum Setzen von Slices und Markern (bpm 0 = aus)
    double bpm = 0.0;
    int beatsPerBar = 4;
    double firstBar = 0.0;      // Dateisekunde, an der ein Takt beginnt

    double barLength () const { return bpm > 0.0 && beatsPerBar > 0 ? 60.0 / bpm * beatsPerBar : 0.0; }
    // nächster Taktanfang (ohne Raster unverändert)
    double snapToBar (double t) const;

    double effectiveEnd () const;
    // Dauer der Aktion in Sekunden (Echtzeit, Rate berücksichtigt); kInfinite bei Endlosschleifen
    double actionDuration () const;
    // Prüft die Einstellungen; liefert leeren Text, wenn alles stimmt
    std::string validate () const;
};

// Ablaufzustand einer Wiedergabe mit Loops und Slices.
// Zeitangaben in Dateisekunden; Aufrufer rechnet mit der Rate um.
class PlaybackProgram
{
public:
    static constexpr int kMaxSegments = 64;

    void setup (const MediaTiming& t);

    // Springt an die Position, die nach actionTime Sekunden (Dateizeit) Wiedergabe erreicht ist.
    // Liefert false, wenn die Wiedergabe dann schon zu Ende ist.
    bool seek (double fileTimeElapsed);

    bool finished () const { return done; }
    double segmentStart () const { return segStart[(size_t) seg]; }
    double segmentEnd () const { return segEnd[(size_t) seg]; }
    double position () const { return pos; } // aktuelle Dateiposition

    // Bewegt die Position um delta Dateisekunden weiter; Schleifen werden aufgelöst.
    // Ruft für jeden zusammenhängenden Leseabschnitt fn(fileStart, length) auf.
    template <typename Fn>
    void advance (double delta, Fn&& fn)
    {
        while (delta > 1e-12 && ! done)
        {
            const double remain = segEnd[(size_t) seg] - pos;
            const double step = remain < delta ? remain : delta;
            if (step > 0.0)
                fn (pos, step);
            pos += step;
            delta -= step;
            if (pos >= segEnd[(size_t) seg] - 1e-12)
                nextPass();
        }
    }

    // Devamp: aktuelle Slice-Schleife bzw. Cue-Schleife nach dem laufenden Durchgang verlassen
    void devamp (DevampMode mode);
    // Sofort an den Anfang eines Abschnitts springen (Slice-Marker): relative = gegenüber dem aktuellen.
    // Abschnitte, die übersprungen werden (0 Durchgänge), werden in Sprungrichtung ausgelassen.
    void jumpToSegment (int index, bool relative);

    int segmentIndex () const { return seg; }
    int segmentCount () const { return numSegs; }

    // Loop-Crossfade: liegt die Position in der Überblendzone vor einem Rücksprung, liefert dies die
    // Gegenposition (gleich weit hinter dem Sprungziel) und den Fortschritt g (0 … 1) der Überblendung.
    bool crossfadeAt (double& otherPos, double& g) const;

private:
    // Ziel eines Rücksprungs am Ende des aktuellen Abschnitts (Wiederholung oder Cue-Schleife), sonst −1;
    // fade: wirksame Überblendzeit (höchstens die halbe Länge der beteiligten Abschnitte)
    double loopTarget (double& fade) const;
    void nextPass ();
    void nextPassPlain ();
    void enterSegment (int s);
    bool findPlayableFrom (int s);

    std::array<double, kMaxSegments> segStart {}, segEnd {};
    std::array<int, kMaxSegments> segCount {};
    int numSegs = 0;
    int seg = 0;
    int segPass = 0;      // wie oft der aktuelle Abschnitt schon fertig gespielt wurde
    int cuePass = 0;
    int cueCount = 1;     // −1 endlos
    bool stopAfterSegment = false;
    bool done = false;
    double pos = 0.0;
    double xf = 0.0;
};
} // namespace avc
