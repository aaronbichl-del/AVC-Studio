// AVC Studio – Licht-Werte vom Lichtpult übernehmen: ArtDmx lesen und auf den Licht-Patch abbilden
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Cue.h"
#include "Workspace.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cmath>
#include <cstring>
#include <map>
#include <vector>

namespace avc
{
using CapturedUniverses = std::map<int, std::array<std::uint8_t, 512>>;

// Trägt ein ArtDmx-Paket ein; false, wenn es keines ist
inline bool readArtDmx (const std::uint8_t* p, size_t size, CapturedUniverses& universes)
{
    if (p == nullptr || size < 20 || std::memcmp (p, "Art-Net", 8) != 0 || p[8] != 0x00 || p[9] != 0x50) return false;
    const int universe = p[14] | ((p[15] & 0x7f) << 8);
    const size_t length = std::min<size_t> ({ (size_t) ((p[16] << 8) | p[17]), size - 18, 512 });
    auto [it, isNew] = universes.try_emplace (universe);
    if (isNew) it->second.fill (0);
    std::memcpy (it->second.data(), p + 18, length);
    return true;
}

// Werte (0–100 %) für alle gepatchten Scheinwerfer, deren Universum empfangen wurde
inline std::vector<LightLevel> levelsFromUniverses (const std::vector<Fixture>& fixtures, const CapturedUniverses& universes)
{
    std::vector<LightLevel> out;
    for (auto& f : fixtures)
    {
        const auto u = universes.find (f.universe);
        if (u == universes.end()) continue;
        for (size_t i = 0; i < f.channels.size(); ++i)
        {
            const int address = f.address - 1 + (int) i;
            if (address < 0 || address >= 512) continue;
            out.push_back ({ f.id, f.channels[i], std::round (u->second[(size_t) address] * 1000.0 / 255.0) / 10.0 });
        }
    }
    return out;
}
} // namespace avc
