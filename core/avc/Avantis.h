// AVC Studio – Szenenabruf an Allen & Heath Avantis (MIDI über TCP, Port 51325)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace avc
{
constexpr int kAvantisPort = 51325;
constexpr int kAvantisScenes = 500;

// „/scene 5“, „Szene 5“ oder „5“ → 5; 0 bei allem anderen oder außerhalb 1…500
inline int parseAvantisScene (const std::string& text)
{
    size_t i = text.find_first_not_of (" \t");
    if (i == std::string::npos) return 0;
    for (const char* prefix : { "/scene", "Szene", "szene" })
    {
        const std::string p = prefix;
        if (text.compare (i, p.size(), p) == 0) { i = text.find_first_not_of (" \t", i + p.size()); break; }
    }
    if (i == std::string::npos) return 0;
    int n = 0;
    for (; i < text.size() && text[i] >= '0' && text[i] <= '9'; ++i)
        if ((n = n * 10 + (text[i] - '0')) > kAvantisScenes) return 0;
    return text.find_first_not_of (" \t\r\n", i) == std::string::npos ? n : 0;
}

// Bankwahl + Programmwechsel auf dem Basiskanal der Konsole: Bn 00 Bank, Cn Programm
inline std::vector<std::uint8_t> avantisSceneBytes (int scene, int baseChannel)
{
    if (scene < 1 || scene > kAvantisScenes || baseChannel < 1 || baseChannel > 12) return {};
    const auto n = (std::uint8_t) (baseChannel - 1);
    return { (std::uint8_t) (0xB0 | n), 0x00, (std::uint8_t) ((scene - 1) / 128),
             (std::uint8_t) (0xC0 | n), (std::uint8_t) ((scene - 1) % 128) };
}
} // namespace avc
