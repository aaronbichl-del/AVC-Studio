// AVC Studio – Logo: drei Bögen (Audio, Video, Steuerung) schließen sich zum Ring um ein GO-Dreieck
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Theme.h"

#include <cmath>

namespace avc::ui::logo
{
namespace detail
{
    inline float clamp01 (float x) { return juce::jlimit (0.0f, 1.0f, x); }
    inline float easeOutCubic (float x) { x = clamp01 (x); return 1.0f - std::pow (1.0f - x, 3.0f); }
    inline float easeOutBack (float x)
    {
        x = clamp01 (x);
        const float c1 = 1.70158f, c3 = c1 + 1.0f;
        return 1.0f + c3 * std::pow (x - 1.0f, 3.0f) + c1 * std::pow (x - 1.0f, 2.0f);
    }
}

// Zeichnet das Logo in area (quadratisch genutzt). t = Sekunden seit Beginn der Animation;
// ab etwa 1,6 s steht das Logo, danach laufen nur noch die Pulswellen (pulse = false: Standbild).
inline void draw (juce::Graphics& g, juce::Rectangle<float> area, float t, bool pulse = true)
{
    using namespace detail;
    const float s = std::min (area.getWidth(), area.getHeight());
    const auto c = area.getCentre();
    const float R = s * 0.36f, stroke = s * 0.085f;
    const float pi = juce::MathConstants<float>::pi;

    // Pulswellen: laufen vom Ring nach außen und verblassen (wie Schall)
    if (pulse && t > 1.3f)
    {
        for (int k = 0; k < 2; ++k)
        {
            const float ph = std::fmod ((t - 1.3f) / 1.8f + k * 0.5f, 1.0f);
            const float r = R + stroke * 0.5f + ph * s * 0.16f;
            g.setColour (colours::accent.withAlpha (0.35f * (1.0f - ph) * clamp01 ((t - 1.3f) * 2.0f)));
            g.drawEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c), s * 0.012f);
        }
    }

    // Drei Bögen: kommen gedreht und versetzt herein und rasten mit leichtem Überschwingen ein
    const juce::Colour arcColours[] = { juce::Colour (0xffffb35c), colours::accent, colours::goDark };
    const float span = pi * 2.0f / 3.0f - 0.36f; // Lücke zwischen den Bögen
    for (int i = 0; i < 3; ++i)
    {
        const float delay = 0.12f * i;
        const float p = easeOutBack ((t - delay) / 0.9f);
        const float appear = clamp01 ((t - delay) / 0.25f);
        if (appear <= 0.0f) continue;
        const float base = -pi * 0.5f + i * pi * 2.0f / 3.0f + 0.18f; // im Uhrzeigersinn, oben beginnend
        const float spin = (1.0f - p) * (pi * 0.9f + i * 0.5f);
        const float radius = R * (0.55f + 0.45f * p);
        const float a0 = base - spin, a1 = a0 + span * (0.35f + 0.65f * easeOutCubic ((t - delay) / 0.8f));
        juce::Path arc;
        arc.addCentredArc (c.x, c.y, radius, radius, 0.0f, a0 + pi * 0.5f, a1 + pi * 0.5f, true);
        g.setColour (arcColours[i].withAlpha (appear));
        g.strokePath (arc, juce::PathStrokeType (stroke, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // GO-Dreieck mit abgerundeten Ecken, wächst nach den Bögen heraus
    const float tp = easeOutBack ((t - 0.55f) / 0.7f);
    if (tp > 0.0f)
    {
        const float h = R * 0.95f * tp, w = h * 0.9f;
        const float cx = c.x + w * 0.1f; // optische Mitte
        juce::Path tri;
        tri.addTriangle (cx - w * 0.5f, c.y - h * 0.5f, cx - w * 0.5f, c.y + h * 0.5f, cx + w * 0.55f, c.y);
        tri = tri.createPathWithRoundedCorners (s * 0.03f * tp);
        g.setGradientFill (juce::ColourGradient (juce::Colour (0xffffc07a), cx, c.y - h * 0.5f, colours::goDark, cx, c.y + h * 0.5f, false));
        g.fillPath (tri);
        // Glanzlicht, das einmal über das Dreieck läuft
        const float sweep = (t - 1.1f) / 0.6f;
        if (sweep > 0.0f && sweep < 1.0f)
        {
            g.saveState();
            g.reduceClipRegion (tri);
            const float x = cx - w + sweep * w * 2.2f;
            juce::ColourGradient grad (juce::Colours::white.withAlpha (0.0f), x - w * 0.3f, c.y, juce::Colours::white.withAlpha (0.0f), x + w * 0.3f, c.y, false);
            grad.addColour (0.5, juce::Colours::white.withAlpha (0.45f));
            g.setGradientFill (grad);
            g.fillRect (tri.getBounds());
            g.restoreState();
        }
    }
}
} // namespace avc::ui::logo
