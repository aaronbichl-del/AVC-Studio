// AVC Studio – Vektor-Symbole (selbst gezeichnet, skalierbar)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <avc/Types.h>
#include "Theme.h"

#include <juce_gui_basics/juce_gui_basics.h>

namespace avc::ui::icons
{
enum class Icon
{
    Audio, Video, Text, Fade, Group, Memo, Wait, Start, Stop, Pause, Load, Reset, GoTo, Target, Arm, Disarm, Devamp,
    List, Cart, Settings, Warning, Monitor, Plus, Clock, Lock,
    Mic, Light, Network, Midi, Timecode, Script, Camera, Loop
};

// Zeichnet das Symbol in das Rechteck (Strichstärke passt sich der Größe an)
inline void draw (juce::Graphics& g, Icon icon, juce::Rectangle<float> r, juce::Colour c)
{
    const float s = std::min (r.getWidth(), r.getHeight());
    r = r.withSizeKeepingCentre (s, s);
    const float x = r.getX(), y = r.getY();
    auto P = [&] (float px, float py) { return juce::Point<float> (x + px * s, y + py * s); };
    const juce::PathStrokeType stroke (std::max (1.2f, s * 0.09f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    juce::Path p, fill;
    auto line = [&] (float x1, float y1, float x2, float y2) { p.startNewSubPath (P (x1, y1)); p.lineTo (P (x2, y2)); };
    g.setColour (c);

    switch (icon)
    {
        case Icon::Audio: // Lautsprecher mit Schallwellen
            fill.startNewSubPath (P (0.12f, 0.38f));
            fill.lineTo (P (0.30f, 0.38f)); fill.lineTo (P (0.50f, 0.20f)); fill.lineTo (P (0.50f, 0.80f));
            fill.lineTo (P (0.30f, 0.62f)); fill.lineTo (P (0.12f, 0.62f)); fill.closeSubPath();
            p.addCentredArc (x + 0.52f * s, y + 0.5f * s, 0.16f * s, 0.16f * s, 0.0f, 0.6f, 2.55f, true);
            p.addCentredArc (x + 0.52f * s, y + 0.5f * s, 0.32f * s, 0.32f * s, 0.0f, 0.65f, 2.5f, true);
            break;
        case Icon::Video: // Kamera
            fill.addRoundedRectangle (x + 0.10f * s, y + 0.28f * s, 0.54f * s, 0.44f * s, 0.07f * s);
            fill.addTriangle (P (0.66f, 0.50f), P (0.90f, 0.32f), P (0.90f, 0.68f));
            break;
        case Icon::Text:
            line (0.20f, 0.22f, 0.80f, 0.22f);
            line (0.50f, 0.22f, 0.50f, 0.82f);
            line (0.38f, 0.82f, 0.62f, 0.82f);
            break;
        case Icon::Fade: // fallende Kurve
            p.startNewSubPath (P (0.12f, 0.24f));
            p.cubicTo (P (0.45f, 0.24f), P (0.55f, 0.78f), P (0.88f, 0.78f));
            line (0.12f, 0.86f, 0.88f, 0.86f);
            break;
        case Icon::Group: // Ordner
            fill.startNewSubPath (P (0.10f, 0.26f));
            fill.lineTo (P (0.40f, 0.26f)); fill.lineTo (P (0.48f, 0.34f)); fill.lineTo (P (0.90f, 0.34f));
            fill.lineTo (P (0.90f, 0.78f)); fill.lineTo (P (0.10f, 0.78f)); fill.closeSubPath();
            break;
        case Icon::Memo: // Notizzettel
            p.addRoundedRectangle (x + 0.2f * s, y + 0.14f * s, 0.6f * s, 0.72f * s, 0.06f * s);
            line (0.32f, 0.36f, 0.68f, 0.36f);
            line (0.32f, 0.52f, 0.68f, 0.52f);
            line (0.32f, 0.68f, 0.54f, 0.68f);
            break;
        case Icon::Wait:
        case Icon::Clock:
            p.addEllipse (x + 0.14f * s, y + 0.14f * s, 0.72f * s, 0.72f * s);
            line (0.5f, 0.5f, 0.5f, 0.28f);
            line (0.5f, 0.5f, 0.66f, 0.6f);
            break;
        case Icon::Start:
            fill.addTriangle (P (0.26f, 0.18f), P (0.26f, 0.82f), P (0.84f, 0.5f));
            break;
        case Icon::Stop:
            fill.addRoundedRectangle (x + 0.22f * s, y + 0.22f * s, 0.56f * s, 0.56f * s, 0.06f * s);
            break;
        case Icon::Pause:
            fill.addRoundedRectangle (x + 0.24f * s, y + 0.2f * s, 0.18f * s, 0.6f * s, 0.04f * s);
            fill.addRoundedRectangle (x + 0.58f * s, y + 0.2f * s, 0.18f * s, 0.6f * s, 0.04f * s);
            break;
        case Icon::Load: // Pfeil auf Marke
            line (0.5f, 0.14f, 0.5f, 0.62f);
            line (0.32f, 0.46f, 0.5f, 0.64f);
            line (0.68f, 0.46f, 0.5f, 0.64f);
            line (0.18f, 0.84f, 0.82f, 0.84f);
            break;
        case Icon::Reset: // Pfeil im Kreis
            p.addCentredArc (x + 0.5f * s, y + 0.52f * s, 0.32f * s, 0.32f * s, 0.0f, -2.2f, 2.6f, true);
            fill.addTriangle (P (0.14f, 0.24f), P (0.36f, 0.30f), P (0.20f, 0.46f));
            break;
        case Icon::Loop: // zwei Pfeile im Kreislauf (Wiederholen)
            p.startNewSubPath (P (0.18f, 0.60f));
            p.lineTo (P (0.18f, 0.44f));
            p.quadraticTo (P (0.18f, 0.30f), P (0.32f, 0.30f));
            p.lineTo (P (0.70f, 0.30f));
            fill.addTriangle (P (0.66f, 0.18f), P (0.86f, 0.30f), P (0.66f, 0.42f));
            p.startNewSubPath (P (0.82f, 0.40f));
            p.lineTo (P (0.82f, 0.56f));
            p.quadraticTo (P (0.82f, 0.70f), P (0.68f, 0.70f));
            p.lineTo (P (0.30f, 0.70f));
            fill.addTriangle (P (0.34f, 0.58f), P (0.14f, 0.70f), P (0.34f, 0.82f));
            break;
        case Icon::GoTo: // Pfeil zu Balken
            line (0.12f, 0.5f, 0.66f, 0.5f);
            line (0.48f, 0.32f, 0.66f, 0.5f);
            line (0.48f, 0.68f, 0.66f, 0.5f);
            line (0.84f, 0.2f, 0.84f, 0.8f);
            break;
        case Icon::Target: // Fadenkreuz
            p.addEllipse (x + 0.2f * s, y + 0.2f * s, 0.6f * s, 0.6f * s);
            line (0.5f, 0.08f, 0.5f, 0.3f); line (0.5f, 0.7f, 0.5f, 0.92f);
            line (0.08f, 0.5f, 0.3f, 0.5f); line (0.7f, 0.5f, 0.92f, 0.5f);
            break;
        case Icon::Arm:
            p.addEllipse (x + 0.14f * s, y + 0.14f * s, 0.72f * s, 0.72f * s);
            line (0.34f, 0.52f, 0.46f, 0.64f);
            line (0.46f, 0.64f, 0.68f, 0.38f);
            break;
        case Icon::Disarm:
            p.addEllipse (x + 0.14f * s, y + 0.14f * s, 0.72f * s, 0.72f * s);
            line (0.3f, 0.7f, 0.7f, 0.3f);
            break;
        case Icon::Devamp: // Schleife mit Ausgang
            p.addCentredArc (x + 0.38f * s, y + 0.5f * s, 0.24f * s, 0.24f * s, 0.0f, 0.4f, 5.6f, true);
            line (0.48f, 0.5f, 0.9f, 0.5f);
            line (0.76f, 0.36f, 0.9f, 0.5f);
            line (0.76f, 0.64f, 0.9f, 0.5f);
            break;
        case Icon::List:
            for (float yy : { 0.28f, 0.5f, 0.72f }) { line (0.32f, yy, 0.86f, yy); fill.addEllipse (x + 0.12f * s, y + (yy - 0.05f) * s, 0.1f * s, 0.1f * s); }
            break;
        case Icon::Cart:
            for (int i = 0; i < 2; ++i)
                for (int j = 0; j < 2; ++j)
                    fill.addRoundedRectangle (x + (0.14f + i * 0.38f) * s, y + (0.14f + j * 0.38f) * s, 0.32f * s, 0.32f * s, 0.05f * s);
            break;
        case Icon::Settings:
            p.addEllipse (x + 0.36f * s, y + 0.36f * s, 0.28f * s, 0.28f * s);
            for (int i = 0; i < 8; ++i)
            {
                const float a = (float) i * juce::MathConstants<float>::pi / 4.0f;
                p.startNewSubPath (P (0.5f + 0.22f * std::cos (a), 0.5f + 0.22f * std::sin (a)));
                p.lineTo (P (0.5f + 0.38f * std::cos (a), 0.5f + 0.38f * std::sin (a)));
            }
            break;
        case Icon::Warning:
            p.startNewSubPath (P (0.5f, 0.12f)); p.lineTo (P (0.9f, 0.84f)); p.lineTo (P (0.1f, 0.84f)); p.closeSubPath();
            line (0.5f, 0.38f, 0.5f, 0.6f);
            fill.addEllipse (x + 0.46f * s, y + 0.68f * s, 0.08f * s, 0.08f * s);
            break;
        case Icon::Monitor:
            p.addRoundedRectangle (x + 0.1f * s, y + 0.18f * s, 0.8f * s, 0.5f * s, 0.05f * s);
            line (0.5f, 0.68f, 0.5f, 0.82f);
            line (0.32f, 0.84f, 0.68f, 0.84f);
            break;
        case Icon::Plus:
            line (0.5f, 0.2f, 0.5f, 0.8f);
            line (0.2f, 0.5f, 0.8f, 0.5f);
            break;
        case Icon::Lock:
            fill.addRoundedRectangle (x + 0.22f * s, y + 0.44f * s, 0.56f * s, 0.42f * s, 0.06f * s);
            p.addCentredArc (x + 0.5f * s, y + 0.44f * s, 0.18f * s, 0.2f * s, 0.0f, -1.5708f, 1.5708f, true);
            break;
        case Icon::Camera: // Webcam auf Stativ
            p.addEllipse (x + 0.24f * s, y + 0.12f * s, 0.52f * s, 0.52f * s);
            fill.addEllipse (x + 0.40f * s, y + 0.28f * s, 0.20f * s, 0.20f * s);
            line (0.5f, 0.64f, 0.5f, 0.78f);
            line (0.28f, 0.88f, 0.5f, 0.78f);
            line (0.72f, 0.88f, 0.5f, 0.78f);
            break;
        case Icon::Mic: // Mikrofon
            p.addRoundedRectangle (x + 0.36f * s, y + 0.1f * s, 0.28f * s, 0.46f * s, 0.14f * s);
            p.addCentredArc (x + 0.5f * s, y + 0.44f * s, 0.24f * s, 0.24f * s, 0.0f, 1.5708f, 4.7124f, true);
            line (0.5f, 0.68f, 0.5f, 0.86f);
            line (0.34f, 0.88f, 0.66f, 0.88f);
            break;
        case Icon::Light: // Scheinwerfer mit Strahl
            fill.addTriangle (P (0.18f, 0.2f), P (0.42f, 0.2f), P (0.30f, 0.42f));
            p.startNewSubPath (P (0.30f, 0.42f)); p.lineTo (P (0.12f, 0.86f));
            p.startNewSubPath (P (0.30f, 0.42f)); p.lineTo (P (0.56f, 0.86f));
            line (0.6f, 0.3f, 0.86f, 0.18f);
            line (0.62f, 0.48f, 0.9f, 0.48f);
            break;
        case Icon::Network: // drei verbundene Knoten
            fill.addEllipse (x + 0.4f * s, y + 0.1f * s, 0.2f * s, 0.2f * s);
            fill.addEllipse (x + 0.1f * s, y + 0.7f * s, 0.2f * s, 0.2f * s);
            fill.addEllipse (x + 0.7f * s, y + 0.7f * s, 0.2f * s, 0.2f * s);
            line (0.5f, 0.3f, 0.5f, 0.52f); line (0.2f, 0.7f, 0.2f, 0.52f); line (0.8f, 0.7f, 0.8f, 0.52f);
            line (0.2f, 0.52f, 0.8f, 0.52f);
            break;
        case Icon::Midi: // DIN-Buchse
            p.addEllipse (x + 0.12f * s, y + 0.12f * s, 0.76f * s, 0.76f * s);
            for (auto [px, py] : { std::pair<float, float> { 0.3f, 0.52f }, { 0.36f, 0.34f }, { 0.5f, 0.28f }, { 0.64f, 0.34f }, { 0.7f, 0.52f } })
                fill.addEllipse (x + (px - 0.04f) * s, y + (py - 0.04f) * s, 0.08f * s, 0.08f * s);
            line (0.44f, 0.76f, 0.56f, 0.76f);
            break;
        case Icon::Timecode: // Uhr mit Bildmarken
            p.addRoundedRectangle (x + 0.1f * s, y + 0.24f * s, 0.8f * s, 0.52f * s, 0.08f * s);
            line (0.28f, 0.4f, 0.28f, 0.6f); line (0.44f, 0.4f, 0.44f, 0.6f);
            line (0.56f, 0.4f, 0.56f, 0.6f); line (0.72f, 0.4f, 0.72f, 0.6f);
            break;
        case Icon::Script: // spitze Klammern
            line (0.36f, 0.26f, 0.14f, 0.5f); line (0.14f, 0.5f, 0.36f, 0.74f);
            line (0.64f, 0.26f, 0.86f, 0.5f); line (0.86f, 0.5f, 0.64f, 0.74f);
            line (0.56f, 0.2f, 0.44f, 0.8f);
            break;
    }
    g.strokePath (p, stroke);
    g.fillPath (fill);
}

inline Icon iconFor (CueType t)
{
    switch (t)
    {
        case CueType::Audio: return Icon::Audio;   case CueType::Video: return Icon::Video;   case CueType::Text: return Icon::Text;
        case CueType::Fade: return Icon::Fade;     case CueType::Group: return Icon::Group;   case CueType::Memo: return Icon::Memo;
        case CueType::Wait: return Icon::Wait;     case CueType::Start: return Icon::Start;   case CueType::Stop: return Icon::Stop;
        case CueType::Pause: return Icon::Pause;   case CueType::Load: return Icon::Load;     case CueType::Reset: return Icon::Reset;
        case CueType::GoTo: return Icon::GoTo;     case CueType::Target: return Icon::Target; case CueType::Arm: return Icon::Arm;
        case CueType::Disarm: return Icon::Disarm; case CueType::Devamp: return Icon::Devamp; case CueType::CueCart: return Icon::Cart;
        case CueType::CueList: return Icon::List;
        case CueType::Mic: return Icon::Mic;       case CueType::Light: return Icon::Light;   case CueType::Network: return Icon::Network;
        case CueType::Midi: return Icon::Midi;     case CueType::Timecode: return Icon::Timecode; case CueType::Script: return Icon::Script;
        case CueType::Camera: return Icon::Camera;
        case CueType::MidiFile: return Icon::Midi;
    }
    return Icon::Memo;
}

// Farbe je Cue-Typ (für Symbole und Akzente)
inline juce::Colour colourForDark (CueType t)
{
    switch (t)
    {
        case CueType::Audio: return juce::Colour (0xffffa94d);
        case CueType::Video: case CueType::Camera: return juce::Colour (0xffffc078);
        case CueType::Text:  return juce::Colour (0xffe0c9a6);
        case CueType::Fade:  return juce::Colour (0xfff59f6b);
        case CueType::Group: return juce::Colour (0xffb5b5b8);
        case CueType::Memo:  return juce::Colour (0xffd4d4d6);
        case CueType::Wait:  return juce::Colour (0xfffacc15);
        case CueType::Mic:   return juce::Colour (0xffffa94d);
        case CueType::Light: return juce::Colour (0xfffde68a);
        case CueType::Network: case CueType::Midi: case CueType::MidiFile: case CueType::Timecode: return juce::Colour (0xff93c5fd);
        case CueType::Script: return juce::Colour (0xffd4d4d6);
        default:             return juce::Colour (0xffff7a59);
    }
}

// Im hellen Design dunkler, damit die Symbole auf weißem Grund gut lesbar bleiben
inline juce::Colour colourFor (CueType t)
{
    const auto c = colourForDark (t);
    return themeIsDark() ? c : c.darker (0.45f);
}

// Knopf mit Symbol (optional mit Text)
class IconButton : public juce::Button
{
public:
    IconButton (const juce::String& name, Icon i, juce::Colour c = juce::Colour()) : juce::Button (name), icon (i), colour (c) {}
    void setIcon (Icon i) { icon = i; repaint(); }
    void setIconColour (juce::Colour c) { colour = c; repaint(); }
    juce::String label;
    bool showBackground = true;
    juce::Colour background; // Grundfarbe der Fläche (leer = Farbe des aktuellen Designs)
    float labelSize = 14.0f;
    // Erklärtext beim Verweilen mit der Maus, jedes Mal neu erzeugt (z. B. mit dem aktuellen Tastenkürzel)
    std::function<juce::String()> tooltipText;
    juce::String getTooltip () override { return tooltipText ? tooltipText() : juce::Button::getTooltip(); }

    void paintButton (juce::Graphics& g, bool over, bool down) override
    {
        auto r = getLocalBounds().toFloat().reduced (0.5f);
        if (showBackground || over || getToggleState())
        {
            juce::Colour base = getToggleState() ? (themeIsDark() ? juce::Colour (0xff4a2f14) : juce::Colour (0xfffbd9b5)) : (background.isTransparent() ? colours::panelLight : background);
            if (down) base = base.brighter (0.15f); else if (over) base = base.brighter (0.07f);
            g.setGradientFill (juce::ColourGradient (base.brighter (0.05f), 0.0f, r.getY(), base.darker (0.08f), 0.0f, r.getBottom(), false));
            g.fillRoundedRectangle (r, 6.0f);
            g.setColour (getToggleState() ? colours::accent : colours::outlineLight.withAlpha (over ? 1.0f : 0.7f));
            g.drawRoundedRectangle (r, 6.0f, 1.0f);
        }
        const auto themed = colour.isTransparent() ? colours::text : colour;
        const auto c = isEnabled() ? themed : themed.withAlpha (0.35f);
        if (label.isEmpty())
        {
            draw (g, icon, r.reduced (r.getHeight() * 0.24f), c);
            return;
        }
        auto ir = r.reduced (10.0f, std::max (r.getHeight() * 0.26f, (r.getHeight() - 22.0f) * 0.5f));
        draw (g, icon, ir.removeFromLeft (ir.getHeight()), c);
        g.setColour (isEnabled() ? colours::text : colours::textFaint);
        g.setFont (juce::FontOptions ("AVC Sans", "Medium", labelSize));
        g.drawText (label, r.withTrimmedLeft (ir.getHeight() + 14.0f).withTrimmedRight (6.0f), juce::Justification::centredLeft, true);
    }

private:
    Icon icon;
    juce::Colour colour;
};
} // namespace avc::ui::icons
