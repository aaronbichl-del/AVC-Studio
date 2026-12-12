// AVC Studio – Pegelmatrix und Wellenform für den Inspector
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Inspector.h"

namespace avc::ui
{
// Matrix wie in QLab: oben Haupt- und Ausgangspegel, darunter Dateikanäle × Cue-Ausgänge
class LevelsMatrix : public juce::Component
{
public:
    LevelsMatrix (Inspector& inspector, bool video);
    void reload ();
    int preferredHeight () const;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    struct Cell
    {
        int row = -2; // −1 = Kopfzeile (Main/Ausgänge), ≥ 0 = Dateikanal
        int col = -2; // −1 = Main, ≥ 0 = Ausgang
        bool valid () const { return row >= -1 && col >= -1 && ! (row >= 0 && col < 0); }
    };
    Cell cellAt (juce::Point<int>) const;
    juce::Rectangle<int> cellBounds (Cell) const;
    double valueOf (Cell) const;
    void setValue (Cell, double db, bool merge);

    Inspector& inspector;
    bool isVideo;
    int numIn = 2, numOut = 2;
    std::vector<std::string> outNames;
    double mainDb = 0.0;
    std::vector<double> outDb;
    std::vector<std::vector<double>> xp; // [in][out]
    Cell dragCell;
    double dragStartDb = 0.0;
    std::unique_ptr<juce::TextEditor> editor;
    static constexpr int kCellW = 58, kCellH = 24, kLabelW = 70;
};

// Objekt-Audio: Raum von oben mit Lautsprechern und verschiebbaren Klangobjekten
class RoomView : public juce::Component
{
public:
    explicit RoomView (Inspector& inspector);
    void reload ();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> room () const;
    juce::Point<float> toScreen (double x, double y) const;
    void moveObject (int index, juce::Point<float> screen);

    Inspector& inspector;
    std::vector<SpeakerPos> speakers;
    std::vector<std::string> speakerNames;
    std::vector<AudioObject> objects;
    double spread = 0.0;
    int dragging = -1;
};

// 2D-Pfad eines Fade-Cues zeichnen und bearbeiten
class PathEditor : public juce::Component
{
public:
    explicit PathEditor (Inspector& inspector);
    void reload ();
    void paint (juce::Graphics&) override;
    void resized () override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> area () const;
    juce::Point<float> toScreen (std::array<double, 2> p) const;
    std::array<double, 2> toValue (juce::Point<float> s) const;
    int hit (juce::Point<float> s) const;
    void commit (const juce::String& label, bool merge);

    Inspector& inspector;
    std::vector<std::array<double, 2>> points;
    double rangeX = 960.0, rangeY = 540.0; // halbe Ausdehnung in Parameterwerten
    bool objects = false;
    int dragging = -1;
    juce::TextButton circle { juce::String::fromUTF8 ("Kreis") }, clear { juce::String::fromUTF8 ("Löschen") }, reverse { juce::String::fromUTF8 ("Umkehren") };
};

// Fade-Kurve frei zeichnen (Kurve „Eigene“): Maus ziehen setzt die Werte, Doppelklick = linear
class CurveEditor : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit CurveEditor (Inspector& inspector);
    void reload ();
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> area () const { return getLocalBounds().toFloat().reduced (6.0f); }
    void drawTo (juce::Point<float> p);
    void commit (bool merge);

    Inspector& inspector;
    std::vector<double> values;          // kCurveSamples Werte 0 … 1
    bool active = false;                 // Kurve „Eigene“ gewählt
    std::optional<juce::Point<float>> last;
};

// Wellenform mit Start/Ende, Slices und Abspielposition
class WaveformView : public juce::Component, private juce::Timer
{
public:
    explicit WaveformView (Inspector& inspector);
    void reload ();
    void paint (juce::Graphics&) override;
    void resized () override { peaksFor = {}; }
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;

private:
    void timerCallback () override;
    double xToTime (float x) const;
    float timeToX (double t) const;
    void computePeaks ();
    double snapped (double t, const juce::ModifierKeys& mods) const;
    void askMarker (double time);

    Inspector& inspector;
    media::AudioDataPtr data;
    std::string file;
    MediaTiming timing;
    std::vector<std::pair<double, juce::String>> markers; // Zeit, Beschriftung des Ziel-Cues
    std::vector<std::pair<float, float>> peaks;
    media::AudioDataPtr peaksFor;
    int peaksWidth = 0;
    int dragging = 0; // 1 Start, 2 Ende, 3+n Slice-Marker n
    double playPos = -1.0;
};
} // namespace avc::ui
