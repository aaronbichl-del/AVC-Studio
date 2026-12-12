// AVC Studio – Farbfilter (Lee/Rosco) als Näherung für RGB-Scheinwerfer
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Cue.h"
#include "Workspace.h"

#include <algorithm>
#include <array>
#include <set>

namespace avc
{
struct Gel
{
    const char* name;
    int r, g, b; // Bildschirm-Näherung 0–255, keine Messwerte
};

inline constexpr std::array<Gel, 16> kGels { {
    { "Weiß (ohne Filter)", 255, 255, 255 },
    { "Lee 101 Yellow", 255, 231, 0 },
    { "Lee 105 Orange", 255, 122, 0 },
    { "Lee 106 Primary Red", 226, 0, 26 },
    { "Lee 117 Steel Blue", 160, 215, 230 },
    { "Lee 119 Dark Blue", 0, 40, 170 },
    { "Lee 126 Mauve", 190, 30, 160 },
    { "Lee 139 Primary Green", 0, 140, 50 },
    { "Lee 158 Deep Orange", 245, 90, 10 },
    { "Lee 180 Dark Lavender", 110, 70, 180 },
    { "Lee 201 Full C.T. Blue", 185, 210, 255 },
    { "Lee 204 Full C.T. Orange", 255, 180, 95 },
    { "Lee 035 Light Pink", 250, 180, 195 },
    { "Rosco 02 Bastard Amber", 255, 190, 150 },
    { "Rosco 26 Light Red", 235, 30, 40 },
    { "Rosco 80 Primary Blue", 0, 80, 200 },
} };

// Setzt Rot/Grün/Blau der betroffenen RGB-Scheinwerfer: die in „levels“ vorkommen, sonst alle.
// Weiß und Amber dieser Geräte gehen auf 0 (beim Eintrag „Weiß“ bleibt Weiß auf 100). Gibt die Zahl der Geräte zurück.
inline int applyGel (std::vector<LightLevel>& levels, const std::vector<Fixture>& fixtures, const Gel& gel)
{
    auto isRgb = [] (const Fixture& f)
    {
        auto has = [&] (const char* c) { return std::find (f.channels.begin(), f.channels.end(), c) != f.channels.end(); };
        return has ("red") && has ("green") && has ("blue");
    };
    std::set<std::string> used;
    for (auto& l : levels) used.insert (l.fixture);
    const bool anyUsed = std::any_of (fixtures.begin(), fixtures.end(), [&] (const Fixture& f) { return isRgb (f) && used.count (f.id) > 0; });

    auto set = [&] (const std::string& fixture, const std::string& param, double value)
    {
        for (auto& l : levels)
            if (l.fixture == fixture && l.param == param) { l.value = value; return; }
        levels.push_back ({ fixture, param, value });
    };
    int count = 0;
    for (auto& f : fixtures)
    {
        if (! isRgb (f) || (anyUsed && used.count (f.id) == 0)) continue;
        set (f.id, "red", std::round (gel.r * 100.0 / 255.0));
        set (f.id, "green", std::round (gel.g * 100.0 / 255.0));
        set (f.id, "blue", std::round (gel.b * 100.0 / 255.0));
        const bool white = gel.r == 255 && gel.g == 255 && gel.b == 255;
        for (auto& c : f.channels)
        {
            if (c == "white") set (f.id, c, white ? 100.0 : 0.0);
            if (c == "amber") set (f.id, c, 0.0);
            if (c == "intensity" && used.count (f.id) == 0) set (f.id, c, 100.0);
        }
        ++count;
    }
    return count;
}
} // namespace avc
