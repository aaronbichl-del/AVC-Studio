// SPDX-License-Identifier: AGPL-3.0-or-later
#include "LightLibrary.h"

#include <algorithm>
#include <cctype>

namespace avc
{
namespace
{
    std::string lower (std::string s)
    {
        for (auto& c : s) c = (char) std::tolower ((unsigned char) c);
        return s;
    }
}

const std::vector<LightDefinition>& builtinLightDefinitions ()
{
    static const std::vector<LightDefinition> defs {
        { "Dimmer", { "intensity" } },
        { "RGB", { "red", "green", "blue" } },
        { "RGBW", { "red", "green", "blue", "white" } },
        { "RGBA", { "red", "green", "blue", "amber" } },
        { "RGBWA", { "red", "green", "blue", "white", "amber" } },
        { "RGBWAUV", { "red", "green", "blue", "white", "amber", "uv" } },
        { "Dimmer RGB", { "intensity", "red", "green", "blue" } },
        { "Dimmer RGBW", { "intensity", "red", "green", "blue", "white" } },
        { "Dimmer RGBA", { "intensity", "red", "green", "blue", "amber" } },
        { "Dimmer RGBWAUV", { "intensity", "red", "green", "blue", "white", "amber", "uv" } },
        { "LED-Par 7 Kanäle", { "intensity", "red", "green", "blue", "white", "strobe", "macro" } },
        { "CMY", { "cyan", "magenta", "yellow" } },
        { "Dimmer CMY", { "intensity", "cyan", "magenta", "yellow" } },
        { "Weiß mit CTO", { "intensity", "cto" } },
        { "Weiß warm/kalt", { "intensity", "warm", "cold" } },
        { "Stroboskop", { "intensity", "strobe" } },
        { "Nebel", { "output", "fan" } },
        { "Farbwechsler", { "color" } },
        { "Moving Head Spot", { "pan", "pan_fine", "tilt", "tilt_fine", "speed", "intensity", "shutter", "color", "gobo", "gobo_rotation", "prism", "focus" } },
        { "Moving Head Wash", { "pan", "pan_fine", "tilt", "tilt_fine", "speed", "intensity", "shutter", "red", "green", "blue", "white", "zoom" } },
        { "Moving Head Beam", { "pan", "pan_fine", "tilt", "tilt_fine", "speed", "intensity", "shutter", "color", "gobo", "prism", "focus" } },
        { "Profiler", { "intensity", "cyan", "magenta", "yellow", "cto", "zoom", "focus", "iris" } },
    };
    return defs;
}

const LightDefinition* findLightDefinition (const std::string& name, const std::vector<LightDefinition>& custom)
{
    const auto n = lower (name);
    for (auto& d : custom)
        if (lower (d.name) == n) return &d;
    for (auto& d : builtinLightDefinitions())
        if (lower (d.name) == n) return &d;
    return nullptr;
}

std::vector<Fixture> autoPatch (const std::string& name, int universe, int address, const std::vector<std::string>& channels,
                                const std::string& type, int count, std::string& error)
{
    std::vector<Fixture> out;
    const int footprint = (int) channels.size();
    if (footprint < 1 || footprint > 512) { error = "Ein Scheinwerfer braucht 1 bis 512 Kanäle"; return out; }
    if (count < 1 || count > 4096) { error = "Anzahl 1 bis 4096"; return out; }
    if (address < 1 || address > 512) { error = "Startadresse 1 bis 512"; return out; }
    long first = 0;
    bool numeric = ! name.empty() && name.size() < 10 && std::all_of (name.begin(), name.end(), [] (char c) { return std::isdigit ((unsigned char) c) != 0; });
    if (numeric) first = std::stol (name);
    for (int k = 0; k < count; ++k)
    {
        if (address + footprint - 1 > 512) { ++universe; address = 1; } // passt nicht mehr: nächstes Universum
        if (universe > 32767) { error = "Kein Universum mehr frei"; return {}; }
        Fixture f;
        f.name = count == 1 ? name : numeric ? std::to_string (first + k) : name + " " + std::to_string (k + 1);
        f.universe = universe;
        f.address = address;
        f.channels = channels;
        f.type = type;
        out.push_back (f);
        address += footprint;
    }
    return out;
}
} // namespace avc
