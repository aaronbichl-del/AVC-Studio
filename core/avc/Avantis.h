// AVC Studio – Szenenabruf an Allen & Heath Avantis (MIDI über TCP, Port 51325)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <algorithm>
#include <cctype>
#include <cmath>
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

// Zerlegt eine Nachricht in Kleinbuchstaben-Wörter
inline std::vector<std::string> avantisWords (const std::string& text)
{
    std::vector<std::string> w;
    std::string cur;
    for (char ch : text)
    {
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') { if (! cur.empty()) { w.push_back (cur); cur.clear(); } }
        else cur += (char) std::tolower ((unsigned char) ch);
    }
    if (! cur.empty()) w.push_back (cur);
    return w;
}

// Kanal aus „[Art] Nummer“ ab Wort i (ohne Art = Eingang); setzt i hinter die Nummer
inline bool parseAvantisChannel (const std::vector<std::string>& w, size_t& i, AvantisKind& kind, int& number)
{
    kind = AvantisKind::Input;
    if (i < w.size() && ! w[i].empty() && (w[i][0] < '0' || w[i][0] > '9'))
    {
        bool found = false;
        for (auto& k : avantisKinds())
            if (w[i] == k.key) { kind = k.kind; found = true; break; }
        if (! found) return false;
        ++i;
    }
    if (i >= w.size()) return false;
    const auto& num = w[i];
    if (num.empty() || num.size() > 3 || ! std::all_of (num.begin(), num.end(), [] (char c) { return c >= '0' && c <= '9'; })) return false;
    number = std::stoi (num);
    if (number < 1 || number > avantisKindInfo (kind).count) return false;
    ++i;
    return true;
}

// „/mute Eingang 5 an“, „/mute dca 2 aus“, „/mute 5 an“ (ohne Art = Eingang); an/ein/mute/stumm = stumm, aus/frei/unmute = frei
inline std::optional<AvantisMute> parseAvantisMute (const std::string& text)
{
    const auto w = avantisWords (text);
    if (w.size() < 3 || w.size() > 4 || w[0] != "/mute") return std::nullopt;
    AvantisMute m;
    size_t i = 1;
    if (! parseAvantisChannel (w, i, m.kind, m.number) || i + 1 != w.size()) return std::nullopt;
    const auto& act = w[i];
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

// ------------------------------------------------------------------ Pegel (Fader) setzen
// NRPN-Parameter 17: BN 63 CH (Kanal), BN 62 17 (Parameter), BN 06 LV (Wert 00 = −∞ … 7F = +10 dB; LV = (dB + 54) / 64 · 127)
constexpr double kAvantisFaderMin = -54.0;
constexpr double kAvantisFaderMax = 10.0;
struct AvantisFader { AvantisKind kind = AvantisKind::Input; int number = 1; double db = 0.0; bool off = false; };

// „/fader dca 2 -10“, „/fader 5 0“, „/fader aux 1 -inf“ (−∞ auch „aus“); Wert −54 … +10 dB (Kommazahl mit Punkt oder Komma)
inline std::optional<AvantisFader> parseAvantisFader (const std::string& text)
{
    const auto w = avantisWords (text);
    if (w.size() < 3 || w.size() > 4 || w[0] != "/fader") return std::nullopt;
    AvantisFader f;
    size_t i = 1;
    if (! parseAvantisChannel (w, i, f.kind, f.number) || i + 1 != w.size()) return std::nullopt;
    auto v = w[i];
    if (v == "-inf" || v == "aus" || v == "inf") { f.off = true; return f; }
    if (v.size() > 3 && v.compare (v.size() - 2, 2, "db") == 0) v.resize (v.size() - 2);
    std::replace (v.begin(), v.end(), ',', '.');
    if (v.empty() || v.size() > 8) return std::nullopt;
    size_t used = 0;
    double d = 0.0;
    try { d = std::stod (v, &used); } catch (...) { return std::nullopt; }
    if (used != v.size() || ! std::isfinite (d) || d < kAvantisFaderMin || d > kAvantisFaderMax) return std::nullopt;
    f.db = d;
    return f;
}

inline std::string avantisFaderText (const AvantisFader& f)
{
    char buf[16];
    std::snprintf (buf, sizeof buf, "%.1f", f.db);
    return std::string ("/fader ") + avantisKindInfo (f.kind).key + " " + std::to_string (f.number) + " " + (f.off ? "-inf" : buf);
}

inline std::vector<std::uint8_t> avantisFaderBytes (const AvantisFader& f, int baseChannel)
{
    const auto& info = avantisKindInfo (f.kind);
    if (baseChannel < 1 || baseChannel > 12 || f.number < 1 || f.number > info.count) return {};
    const int lv = f.off ? 0 : std::clamp ((int) std::lround ((f.db - kAvantisFaderMin) / 64.0 * 127.0), 0, 127);
    const auto b = (std::uint8_t) (0xB0 | (baseChannel - 1 + info.offset));
    return { b, 0x63, (std::uint8_t) (info.firstNote + f.number - 1), b, 0x62, 0x17, b, 0x06, (std::uint8_t) lv };
}

// Prüft eine Nachricht an die Avantis (Szene, Mute oder Pegel); leer = in Ordnung
inline std::string avantisMessageError (const std::string& text)
{
    if (parseAvantisScene (text) > 0 || parseAvantisMute (text) || parseAvantisFader (text)) return {};
    return "Avantis: Szene (/scene 5), Mute (/mute eingang 5 an) oder Pegel (/fader dca 2 -10) angeben";
}

// Fertige Bytes für eine Nachricht (Szene, Mute oder Pegel)
inline std::vector<std::uint8_t> avantisBytes (const std::string& text, int baseChannel)
{
    if (const auto m = parseAvantisMute (text)) return avantisMuteBytes (*m, baseChannel);
    if (const auto f = parseAvantisFader (text)) return avantisFaderBytes (*f, baseChannel);
    return avantisSceneBytes (parseAvantisScene (text), baseChannel);
}
} // namespace avc
