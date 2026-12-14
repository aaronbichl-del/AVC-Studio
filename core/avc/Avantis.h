// AVC Studio – Szenenabruf an Allen & Heath Avantis (MIDI über TCP, Port 51325)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>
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
// ------------------------------------------------------------------ Kanal stumm / frei (Mute)
// Quelle: Allen & Heath „Avantis MIDI TCP/IP Protocol“ (Firmware V2.0+): Mute an = Note On 9N CH 7F, Mute aus = 9N CH 3F,
// jeweils gefolgt von Note Off (Velocity 0). Der MIDI-Kanal ergibt sich aus der Kanalart (Basiskanal N + Versatz).
enum class AvantisKind { Input, Group, StereoGroup, Aux, StereoAux, Matrix, StereoMatrix, FxSend, StereoFxSend, FxReturn, Main, Dca, MuteGroup };

struct AvantisKindInfo { AvantisKind kind; const char* label; const char* key; int offset; int firstNote; int count; };

inline const std::vector<AvantisKindInfo>& avantisKinds ()
{
    static const std::vector<AvantisKindInfo> k {
        { AvantisKind::Input,        "Eingang",             "eingang",   0, 0x00, 96 },
        { AvantisKind::Group,        "Mono-Gruppe",         "gruppe",    1, 0x00, 54 },
        { AvantisKind::StereoGroup,  "Stereo-Gruppe",       "stgruppe",  1, 0x40, 27 },
        { AvantisKind::Aux,          "Mono-Aux",            "aux",       2, 0x00, 54 },
        { AvantisKind::StereoAux,    "Stereo-Aux",          "staux",     2, 0x40, 27 },
        { AvantisKind::Matrix,       "Mono-Matrix",         "matrix",    3, 0x00, 54 },
        { AvantisKind::StereoMatrix, "Stereo-Matrix",       "stmatrix",  3, 0x40, 27 },
        { AvantisKind::FxSend,       "Mono-FX-Send",        "fxsend",    4, 0x00, 12 },
        { AvantisKind::StereoFxSend, "Stereo-FX-Send",      "stfxsend",  4, 0x10, 12 },
        { AvantisKind::FxReturn,     "FX-Return",           "fxreturn",  4, 0x20, 12 },
        { AvantisKind::Main,         "Main",                "main",      4, 0x30, 3 },
        { AvantisKind::Dca,          "DCA",                 "dca",       4, 0x36, 16 },
        { AvantisKind::MuteGroup,    "Mute-Gruppe",         "mutegruppe",4, 0x46, 8 },
    };
    return k;
}

struct AvantisMute { AvantisKind kind = AvantisKind::Input; int number = 1; bool on = true; };

inline const AvantisKindInfo& avantisKindInfo (AvantisKind k)
{
    for (auto& i : avantisKinds()) if (i.kind == k) return i;
    return avantisKinds().front();
}

// „/mute Eingang 5 an“, „/mute dca 2 aus“, „/mute 5 an“ (ohne Art = Eingang); an/ein/mute/stumm = stumm, aus/frei/unmute = frei
inline std::optional<AvantisMute> parseAvantisMute (const std::string& text)
{
    std::vector<std::string> w;
    std::string cur;
    for (char ch : text)
    {
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') { if (! cur.empty()) { w.push_back (cur); cur.clear(); } }
        else cur += (char) std::tolower ((unsigned char) ch);
    }
    if (! cur.empty()) w.push_back (cur);
    if (w.size() < 3 || w.size() > 4 || w[0] != "/mute") return std::nullopt;

    AvantisMute m;
    size_t i = 1;
    if (w.size() == 4)
    {
        bool found = false;
        for (auto& k : avantisKinds())
            if (w[1] == k.key) { m.kind = k.kind; found = true; break; }
        if (! found) return std::nullopt;
        i = 2;
    }
    const auto& num = w[i];
    if (num.empty() || num.size() > 3 || ! std::all_of (num.begin(), num.end(), [] (char c) { return c >= '0' && c <= '9'; })) return std::nullopt;
    m.number = std::stoi (num);
    if (m.number < 1 || m.number > avantisKindInfo (m.kind).count) return std::nullopt;
    const auto& act = w[i + 1];
    if (act == "an" || act == "ein" || act == "mute" || act == "stumm" || act == "on") m.on = true;
    else if (act == "aus" || act == "frei" || act == "unmute" || act == "off") m.on = false;
    else return std::nullopt;
    return m;
}

inline std::string avantisMuteText (const AvantisMute& m)
{
    return std::string ("/mute ") + avantisKindInfo (m.kind).key + " " + std::to_string (m.number) + (m.on ? " an" : " aus");
}

// Note On (Velocity 7F = stumm, 3F = frei) und Note Off – gesendet als zwei MIDI-Nachrichten hintereinander
inline std::vector<std::uint8_t> avantisMuteBytes (const AvantisMute& m, int baseChannel)
{
    const auto& info = avantisKindInfo (m.kind);
    if (baseChannel < 1 || baseChannel > 12 || m.number < 1 || m.number > info.count) return {};
    const auto ch = (std::uint8_t) (0x90 | (baseChannel - 1 + info.offset));
    const auto note = (std::uint8_t) (info.firstNote + m.number - 1);
    return { ch, note, (std::uint8_t) (m.on ? 0x7F : 0x3F), ch, note, 0x00 };
}

// Prüft eine Nachricht an die Avantis (Szene oder Mute); leer = in Ordnung
inline std::string avantisMessageError (const std::string& text)
{
    if (parseAvantisScene (text) > 0 || parseAvantisMute (text)) return {};
    return "Avantis: Szene 1 bis 500 (/scene 5) oder Mute (/mute Eingang 5 an) angeben";
}

// Fertige Bytes für eine Nachricht (Szene oder Mute)
inline std::vector<std::uint8_t> avantisBytes (const std::string& text, int baseChannel)
{
    if (const auto m = parseAvantisMute (text)) return avantisMuteBytes (*m, baseChannel);
    return avantisSceneBytes (parseAvantisScene (text), baseChannel);
}
} // namespace avc
