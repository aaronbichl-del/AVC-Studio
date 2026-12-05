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
        ObjectX, ObjectY // Objekt-Audio: Position im Raum (−1 … 1), a = Objekt
    };
    Kind kind = Kind::MainLevel;
    int a = 0, b = 0;

    bool isLevel () const { return kind == Kind::MainLevel || kind == Kind::OutputLevel || kind == Kind::Crosspoint; }
    bool isObject () const { return kind == Kind::ObjectX || kind == Kind::ObjectY; }
    bool isAudio () const { return isLevel() || isObject(); }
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

    int segmentIndex () const { return seg; }
    int segmentCount () const { return numSegs; }

private:
    void nextPass ();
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
};
} // namespace avc
