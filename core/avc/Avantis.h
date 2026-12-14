// AVC Studio – Szenenabruf, Mute, Pegel, Sends, Panorama und Softkeys an Allen & Heath Avantis, dLive (S3000, S7000 …) und SQ (MIDI über TCP, Port 51325)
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

// Pult-Familie. Avantis und dLive (Surfaces S3000/S5000/S7000, MixRack) teilen das Verfahren (Note On für Mute, NRPN 17 für Pegel),
// unterscheiden sich in Kanalzahlen und -belegung; die SQ (SQ-5, SQ-5+ …) nutzt NRPN-Parameternummern mit Feinwert.
enum class AvantisConsole { Avantis = 0, DLive = 1, SQ = 2 };
inline AvantisConsole avantisConsoleFromInt (int v) { return v == 1 ? AvantisConsole::DLive : v == 2 ? AvantisConsole::SQ : AvantisConsole::Avantis; }
inline int avantisMaxScene (AvantisConsole c) { return c == AvantisConsole::SQ ? 300 : kAvantisScenes; }
inline int avantisMaxBaseChannel (AvantisConsole c) { return c == AvantisConsole::SQ ? 16 : 12; }
inline const char* avantisConsoleName (AvantisConsole c) { return c == AvantisConsole::DLive ? "dLive" : c == AvantisConsole::SQ ? "SQ" : "Avantis"; }

// „/scene 5“, „Szene 5“ oder „5“ → 5; 0 bei allem anderen oder außerhalb 1…500
inline int parseAvantisScene (const std::string& text, AvantisConsole console = AvantisConsole::Avantis)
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
        if ((n = n * 10 + (text[i] - '0')) > avantisMaxScene (console)) return 0;
    return text.find_first_not_of (" \t\r\n", i) == std::string::npos ? n : 0;
}

// Bankwahl + Programmwechsel auf dem Basiskanal der Konsole: Bn 00 Bank, Cn Programm
inline std::vector<std::uint8_t> avantisSceneBytes (int scene, int baseChannel, AvantisConsole console = AvantisConsole::Avantis)
{
    if (scene < 1 || scene > avantisMaxScene (console) || baseChannel < 1 || baseChannel > avantisMaxBaseChannel (console)) return {};
    const auto n = (std::uint8_t) (baseChannel - 1);
    return { (std::uint8_t) (0xB0 | n), 0x00, (std::uint8_t) ((scene - 1) / 128),
             (std::uint8_t) (0xC0 | n), (std::uint8_t) ((scene - 1) % 128) };
}
// ------------------------------------------------------------------ Kanal stumm / frei (Mute)
// Quelle: Allen & Heath „Avantis MIDI TCP/IP Protocol“ (Firmware V2.0+): Mute an = Note On 9N CH 7F, Mute aus = 9N CH 3F,
// jeweils gefolgt von Note Off (Velocity 0). Der MIDI-Kanal ergibt sich aus der Kanalart (Basiskanal N + Versatz).
enum class AvantisKind { Input, Group, StereoGroup, Aux, StereoAux, Matrix, StereoMatrix, FxSend, StereoFxSend, FxReturn, Main, Dca, MuteGroup };

// offset/firstNote: Avantis und dLive (MIDI-Kanal-Versatz und erste Notennummer); SQ: firstNote = erster LB-Wert beim Mute,
// muteMsb = MB beim Mute, levelMsb/levelLsb = MB/erster LB beim Pegel
struct AvantisKindInfo { AvantisKind kind; const char* label; const char* key; int offset; int firstNote; int count; int muteMsb = 0; int levelMsb = 0; int levelLsb = 0; };

inline const std::vector<AvantisKindInfo>& avantisKinds (AvantisConsole console = AvantisConsole::Avantis)
{
    static const std::vector<AvantisKindInfo> avantis {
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
    // Quelle: „dLive MIDI Over TCP Protocol“ (V1.9): Eingang 1–128, Gruppen/Aux/Matrix 62 mono + 31 stereo, FX-Send/-Return je 16, Main 6, DCA 24, Mute-Gruppen 8
    static const std::vector<AvantisKindInfo> dlive {
        { AvantisKind::Input,        "Eingang",             "eingang",   0, 0x00, 128 },
        { AvantisKind::Group,        "Mono-Gruppe",         "gruppe",    1, 0x00, 62 },
        { AvantisKind::StereoGroup,  "Stereo-Gruppe",       "stgruppe",  1, 0x40, 31 },
        { AvantisKind::Aux,          "Mono-Aux",            "aux",       2, 0x00, 62 },
        { AvantisKind::StereoAux,    "Stereo-Aux",          "staux",     2, 0x40, 31 },
        { AvantisKind::Matrix,       "Mono-Matrix",         "matrix",    3, 0x00, 62 },
        { AvantisKind::StereoMatrix, "Stereo-Matrix",       "stmatrix",  3, 0x40, 31 },
        { AvantisKind::FxSend,       "Mono-FX-Send",        "fxsend",    4, 0x00, 16 },
        { AvantisKind::StereoFxSend, "Stereo-FX-Send",      "stfxsend",  4, 0x10, 16 },
        { AvantisKind::FxReturn,     "FX-Return",           "fxreturn",  4, 0x20, 16 },
        { AvantisKind::Main,         "Main",                "main",      4, 0x30, 6 },
        { AvantisKind::Dca,          "DCA",                 "dca",       4, 0x36, 24 },
        { AvantisKind::MuteGroup,    "Mute-Gruppe",         "mutegruppe",4, 0x4E, 8 },
    };
    // Quelle: „SQ MIDI Protocol“ (Issue 5): Mute-Parameter (MB/LB) und Pegel-Parameter. Eingang-, Gruppen- und FX-Return-Pegel gelten zum LR-Master;
    // Aux, FX-Send, Matrix, LR (Main) und DCA sind Master-Pegel.
    static const std::vector<AvantisKindInfo> sq {
        { AvantisKind::Input,     "Eingang",    "eingang",   0, 0x00, 48, 0x00, 0x40, 0x00 },
        { AvantisKind::Group,     "Gruppe",     "gruppe",    0, 0x30, 12, 0x00, 0x40, 0x30 },
        { AvantisKind::FxReturn,  "FX-Return",  "fxreturn",  0, 0x3C, 8,  0x00, 0x40, 0x3C },
        { AvantisKind::Main,      "Main (LR)",  "main",      0, 0x44, 1,  0x00, 0x4F, 0x00 },
        { AvantisKind::Aux,       "Aux",        "aux",       0, 0x45, 12, 0x00, 0x4F, 0x01 },
        { AvantisKind::FxSend,    "FX-Send",    "fxsend",    0, 0x51, 4,  0x00, 0x4F, 0x0D },
        { AvantisKind::Matrix,    "Matrix",     "matrix",    0, 0x55, 3,  0x00, 0x4F, 0x11 },
        { AvantisKind::Dca,       "DCA",        "dca",       0, 0x00, 8,  0x02, 0x4F, 0x20 },
        { AvantisKind::MuteGroup, "Mute-Gruppe","mutegruppe",0, 0x00, 8,  0x04, 0x00, 0x00 }, // Mute-Gruppen haben keinen Pegel
    };
    return console == AvantisConsole::DLive ? dlive : console == AvantisConsole::SQ ? sq : avantis;
}

struct AvantisMute { AvantisKind kind = AvantisKind::Input; int number = 1; bool on = true; };

inline const AvantisKindInfo& avantisKindInfo (AvantisKind k, AvantisConsole console = AvantisConsole::Avantis)
{
    for (auto& i : avantisKinds (console)) if (i.kind == k) return i;
    return avantisKinds (console).front();
}
inline bool avantisHasKind (AvantisKind k, AvantisConsole console)
{
    for (auto& i : avantisKinds (console)) if (i.kind == k) return true;
    return false;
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
inline bool parseAvantisChannel (const std::vector<std::string>& w, size_t& i, AvantisKind& kind, int& number, AvantisConsole console = AvantisConsole::Avantis)
{
    kind = AvantisKind::Input;
    if (i < w.size() && ! w[i].empty() && (w[i][0] < '0' || w[i][0] > '9'))
    {
        bool found = false;
        for (auto& k : avantisKinds (console))
            if (w[i] == k.key) { kind = k.kind; found = true; break; }
        if (! found) return false;
        ++i;
    }
    if (i >= w.size()) return false;
    const auto& num = w[i];
    if (num.empty() || num.size() > 3 || ! std::all_of (num.begin(), num.end(), [] (char c) { return c >= '0' && c <= '9'; })) return false;
    number = std::stoi (num);
    if (! avantisHasKind (kind, console) || number < 1 || number > avantisKindInfo (kind, console).count) return false;
    ++i;
    return true;
}

// „/mute Eingang 5 an“, „/mute dca 2 aus“, „/mute 5 an“ (ohne Art = Eingang); an/ein/mute/stumm = stumm, aus/frei/unmute = frei
inline std::optional<AvantisMute> parseAvantisMute (const std::string& text, AvantisConsole console = AvantisConsole::Avantis)
{
    const auto w = avantisWords (text);
    if (w.size() < 3 || w.size() > 4 || w[0] != "/mute") return std::nullopt;
    AvantisMute m;
    size_t i = 1;
    if (! parseAvantisChannel (w, i, m.kind, m.number, console) || i + 1 != w.size()) return std::nullopt;
    const auto& act = w[i];
    if (act == "an" || act == "ein" || act == "mute" || act == "stumm" || act == "on") m.on = true;
    else if (act == "aus" || act == "frei" || act == "unmute" || act == "off") m.on = false;
    else return std::nullopt;
    return m;
}

inline std::string avantisMuteText (const AvantisMute& m, AvantisConsole console = AvantisConsole::Avantis)
{
    return std::string ("/mute ") + avantisKindInfo (m.kind, console).key + " " + std::to_string (m.number) + (m.on ? " an" : " aus");
}

// Note On (Velocity 7F = stumm, 3F = frei) und Note Off – gesendet als zwei MIDI-Nachrichten hintereinander
inline std::vector<std::uint8_t> avantisMuteBytes (const AvantisMute& m, int baseChannel, AvantisConsole console = AvantisConsole::Avantis)
{
    if (! avantisHasKind (m.kind, console)) return {};
    const auto& info = avantisKindInfo (m.kind, console);
    if (baseChannel < 1 || baseChannel > avantisMaxBaseChannel (console) || m.number < 1 || m.number > info.count) return {};
    if (console == AvantisConsole::SQ)
    {
        // BN 63 MB, BN 62 LB, BN 06 00, BN 26 01 (stumm) bzw. 00 (frei)
        const auto b = (std::uint8_t) (0xB0 | (baseChannel - 1));
        return { b, 0x63, (std::uint8_t) info.muteMsb, b, 0x62, (std::uint8_t) (info.firstNote + m.number - 1), b, 0x06, 0x00, b, 0x26, (std::uint8_t) (m.on ? 1 : 0) };
    }
    const auto ch = (std::uint8_t) (0x90 | (baseChannel - 1 + info.offset));
    const auto note = (std::uint8_t) (info.firstNote + m.number - 1);
    return { ch, note, (std::uint8_t) (m.on ? 0x7F : 0x3F), ch, note, 0x00 };
}

// ------------------------------------------------------------------ Pegel (Fader) setzen
// NRPN-Parameter 17: BN 63 CH (Kanal), BN 62 17 (Parameter), BN 06 LV (Wert 00 = −∞ … 7F = +10 dB; LV = (dB + 54) / 64 · 127)
constexpr double kAvantisFaderMin = -54.0;
constexpr double kSqFaderMin = -60.0; // Linear-Taper-Tabelle der SQ gilt von −60 dB bis +10 dB (darunter nur −∞)
constexpr double kAvantisFaderMax = 10.0;
inline double avantisFaderMin (AvantisConsole console) { return console == AvantisConsole::SQ ? kSqFaderMin : kAvantisFaderMin; }
struct AvantisFader { AvantisKind kind = AvantisKind::Input; int number = 1; double db = 0.0; bool off = false; };

// „/fader dca 2 -10“, „/fader 5 0“, „/fader aux 1 -inf“ (−∞ auch „aus“); Wert −54 … +10 dB (Kommazahl mit Punkt oder Komma)
inline std::optional<AvantisFader> parseAvantisFader (const std::string& text, AvantisConsole console = AvantisConsole::Avantis)
{
    const auto w = avantisWords (text);
    if (w.size() < 3 || w.size() > 4 || w[0] != "/fader") return std::nullopt;
    AvantisFader f;
    size_t i = 1;
    if (! parseAvantisChannel (w, i, f.kind, f.number, console) || i + 1 != w.size()) return std::nullopt;
    auto v = w[i];
    if (v == "-inf" || v == "aus" || v == "inf") { f.off = true; return f; }
    if (v.size() > 3 && v.compare (v.size() - 2, 2, "db") == 0) v.resize (v.size() - 2);
    std::replace (v.begin(), v.end(), ',', '.');
    if (v.empty() || v.size() > 8) return std::nullopt;
    size_t used = 0;
    double d = 0.0;
    try { d = std::stod (v, &used); } catch (...) { return std::nullopt; }
    if (used != v.size() || ! std::isfinite (d) || d < avantisFaderMin (console) || d > kAvantisFaderMax) return std::nullopt;
    f.db = d;
    return f;
}

inline std::string avantisFaderText (const AvantisFader& f, AvantisConsole console = AvantisConsole::Avantis)
{
    char buf[16];
    std::snprintf (buf, sizeof buf, "%.1f", f.db);
    return std::string ("/fader ") + avantisKindInfo (f.kind, console).key + " " + std::to_string (f.number) + " " + (f.off ? "-inf" : buf);
}

inline std::vector<std::uint8_t> avantisFaderBytes (const AvantisFader& f, int baseChannel, AvantisConsole console = AvantisConsole::Avantis)
{
    if (! avantisHasKind (f.kind, console)) return {};
    const auto& info = avantisKindInfo (f.kind, console);
    if (baseChannel < 1 || baseChannel > avantisMaxBaseChannel (console) || f.number < 1 || f.number > info.count) return {};
    if (console == AvantisConsole::SQ)
    {
        if (f.kind == AvantisKind::MuteGroup) return {};
        // Linear Taper (16384 Werte, ab Werk): linear in dB, +10 dB = 16383 (7F 7F), 0 dB = 76 5C, −60 dB = 8073; −∞ = 0 (Tabelle des SQ-Protokolls)
        const int v = f.off ? 0 : std::clamp ((int) std::lround ((f.db + 128.0) * 16383.0 / 138.0), 0, 16383);
        const auto b = (std::uint8_t) (0xB0 | (baseChannel - 1));
        return { b, 0x63, (std::uint8_t) info.levelMsb, b, 0x62, (std::uint8_t) (info.levelLsb + f.number - 1), b, 0x06, (std::uint8_t) (v >> 7), b, 0x26, (std::uint8_t) (v & 0x7F) };
    }
    const int lv = f.off ? 0 : std::clamp ((int) std::lround ((f.db - kAvantisFaderMin) / 64.0 * 127.0), 0, 127);
    const auto b = (std::uint8_t) (0xB0 | (baseChannel - 1 + info.offset));
    return { b, 0x63, (std::uint8_t) (info.firstNote + f.number - 1), b, 0x62, 0x17, b, 0x06, (std::uint8_t) lv };
}


// ------------------------------------------------------------------ Sends, Panorama und Softkeys
// Send-Pegel (alle Pulte): „/send eingang 5 aux 2 -10“ = Eingang 5 an Aux 2 mit −10 dB. Quelle ist immer ein Eingang.
//  Avantis/dLive: SysEx F0 00 00 1A 50 10 01 00, 0N 0D CH SndN SndCH LV F7 (Quelle: Avantis-/dLive-MIDI-Protokoll; SndN/SndCH = MIDI-Kanal und
//  Notennummer des Ziel-Mixes). SQ: NRPN-Pegel; die Parameternummer des Ziels ergibt sich aus den Tabellen des SQ-Protokolls
//  (Eingang → Aux ab 0x44 je 12 Ziele, Eingang → FX-Send ab 4C 14 je 4 Ziele; geprüft an den Beispielen des Dokuments).
struct AvantisSend { int input = 1; AvantisKind dest = AvantisKind::Aux; int destNumber = 1; double db = 0.0; bool off = false; };

inline bool avantisSendDestOk (AvantisKind k)
{
    return k == AvantisKind::Aux || k == AvantisKind::StereoAux || k == AvantisKind::FxSend || k == AvantisKind::StereoFxSend;
}
inline std::vector<AvantisKindInfo> avantisSendDests (AvantisConsole console)
{
    std::vector<AvantisKindInfo> r;
    for (auto& k : avantisKinds (console)) if (avantisSendDestOk (k.kind)) r.push_back (k);
    return r;
}

// Dezibel-Wort („-10“, „-10db“, „-inf“) lesen; −∞ setzt off
inline bool parseAvantisDb (std::string v, AvantisConsole console, double& db, bool& off)
{
    off = false;
    if (v == "-inf" || v == "aus" || v == "inf") { off = true; db = 0.0; return true; }
    if (v.size() > 3 && v.compare (v.size() - 2, 2, "db") == 0) v.resize (v.size() - 2);
    std::replace (v.begin(), v.end(), ',', '.');
    if (v.empty() || v.size() > 8) return false;
    size_t used = 0;
    double d = 0.0;
    try { d = std::stod (v, &used); } catch (...) { return false; }
    if (used != v.size() || ! std::isfinite (d) || d < avantisFaderMin (console) || d > kAvantisFaderMax) return false;
    db = d;
    return true;
}

inline std::optional<AvantisSend> parseAvantisSend (const std::string& text, AvantisConsole console = AvantisConsole::Avantis)
{
    const auto w = avantisWords (text);
    if (w.size() < 5 || w.size() > 6 || w[0] != "/send") return std::nullopt;
    AvantisSend s;
    size_t i = 1;
    AvantisKind srcKind = AvantisKind::Input;
    if (! parseAvantisChannel (w, i, srcKind, s.input, console) || srcKind != AvantisKind::Input) return std::nullopt;
    if (i + 3 != w.size() || w[i].empty() || (w[i][0] >= '0' && w[i][0] <= '9')) return std::nullopt; // Ziel braucht eine Art
    if (! parseAvantisChannel (w, i, s.dest, s.destNumber, console) || ! avantisSendDestOk (s.dest) || i + 1 != w.size()) return std::nullopt;
    if (! parseAvantisDb (w[i], console, s.db, s.off)) return std::nullopt;
    return s;
}

inline std::string avantisSendText (const AvantisSend& s, AvantisConsole console = AvantisConsole::Avantis)
{
    char buf[16];
    std::snprintf (buf, sizeof buf, "%.1f", s.db);
    return "/send eingang " + std::to_string (s.input) + " " + avantisKindInfo (s.dest, console).key + " " + std::to_string (s.destNumber) + " " + (s.off ? "-inf" : buf);
}

// Wert der SQ (Linear Taper) aus Dezibel
inline int avantisSqLevelValue (double db, bool off)
{
    return off ? 0 : std::clamp ((int) std::lround ((db + 128.0) * 16383.0 / 138.0), 0, 16383);
}

inline std::vector<std::uint8_t> avantisSendBytes (const AvantisSend& s, int baseChannel, AvantisConsole console = AvantisConsole::Avantis)
{
    if (! avantisSendDestOk (s.dest) || ! avantisHasKind (s.dest, console) || baseChannel < 1 || baseChannel > avantisMaxBaseChannel (console)) return {};
    const auto& src = avantisKindInfo (AvantisKind::Input, console);
    const auto& dst = avantisKindInfo (s.dest, console);
    if (s.input < 1 || s.input > src.count || s.destNumber < 1 || s.destNumber > dst.count) return {};
    if (console == AvantisConsole::SQ)
    {
        int n = 0;
        if (s.dest == AvantisKind::Aux) n = 0x44 + 12 * (s.input - 1) + (s.destNumber - 1);          // ab MB 40: Eingang 1–48, Gruppen, FX-Returns zum LR (68 Werte), dann Aux
        else if (s.dest == AvantisKind::FxSend) n = (0x4C - 0x40) * 128 + 0x14 + 4 * (s.input - 1) + (s.destNumber - 1);
        else return {};
        const int v = avantisSqLevelValue (s.db, s.off);
        const auto b = (std::uint8_t) (0xB0 | (baseChannel - 1));
        return { b, 0x63, (std::uint8_t) (0x40 + n / 128), b, 0x62, (std::uint8_t) (n % 128), b, 0x06, (std::uint8_t) (v >> 7), b, 0x26, (std::uint8_t) (v & 0x7F) };
    }
    const int lv = s.off ? 0 : std::clamp ((int) std::lround ((s.db - kAvantisFaderMin) / 64.0 * 127.0), 0, 127);
    return { 0xF0, 0x00, 0x00, 0x1A, 0x50, 0x10, 0x01, 0x00,
             (std::uint8_t) (baseChannel - 1 + src.offset), 0x0D, (std::uint8_t) (src.firstNote + s.input - 1),
             (std::uint8_t) (baseChannel - 1 + dst.offset), (std::uint8_t) (dst.firstNote + s.destNumber - 1), (std::uint8_t) lv, 0xF7 };
}

// Panorama zum LR (nur SQ): „/pan eingang 5 -30“ (−100 = links … 0 = Mitte … +100 = rechts); gilt für Eingang, Gruppe und FX-Return
struct AvantisPan { AvantisKind kind = AvantisKind::Input; int number = 1; int percent = 0; };

inline std::optional<AvantisPan> parseAvantisPan (const std::string& text, AvantisConsole console = AvantisConsole::SQ)
{
    if (console != AvantisConsole::SQ) return std::nullopt;
    const auto w = avantisWords (text);
    if (w.size() < 3 || w.size() > 4 || w[0] != "/pan") return std::nullopt;
    AvantisPan p;
    size_t i = 1;
    if (! parseAvantisChannel (w, i, p.kind, p.number, console) || i + 1 != w.size()) return std::nullopt;
    if (p.kind != AvantisKind::Input && p.kind != AvantisKind::Group && p.kind != AvantisKind::FxReturn) return std::nullopt;
    auto v = w[i];
    if (v == "mitte" || v == "center" || v == "ctr") { p.percent = 0; return p; }
    if (v.size() > 1 && v.back() == '%') v.pop_back();
    if (v.empty() || v.size() > 4) return std::nullopt;
    size_t k = (v[0] == '-' || v[0] == '+') ? 1 : 0;
    if (k >= v.size() || ! std::all_of (v.begin() + (long) k, v.end(), [] (char c) { return c >= '0' && c <= '9'; })) return std::nullopt;
    const int n = std::stoi (v);
    if (n < -100 || n > 100) return std::nullopt;
    p.percent = n;
    return p;
}

inline std::string avantisPanText (const AvantisPan& p, AvantisConsole console = AvantisConsole::SQ)
{
    return std::string ("/pan ") + avantisKindInfo (p.kind, console).key + " " + std::to_string (p.number) + " " + std::to_string (p.percent);
}

inline std::vector<std::uint8_t> avantisPanBytes (const AvantisPan& p, int baseChannel, AvantisConsole console = AvantisConsole::SQ)
{
    if (console != AvantisConsole::SQ || ! avantisHasKind (p.kind, console) || baseChannel < 1 || baseChannel > avantisMaxBaseChannel (console)) return {};
    const auto& info = avantisKindInfo (p.kind, console);
    if (p.number < 1 || p.number > info.count || p.percent < -100 || p.percent > 100) return {};
    if (p.kind != AvantisKind::Input && p.kind != AvantisKind::Group && p.kind != AvantisKind::FxReturn) return {};
    const int v = (p.percent + 100) * 16383 / 200; // −100 % = 00 00, Mitte = 3F 7F, +100 % = 7F 7F
    const auto b = (std::uint8_t) (0xB0 | (baseChannel - 1));
    return { b, 0x63, 0x50, b, 0x62, (std::uint8_t) (info.levelLsb + p.number - 1), b, 0x06, (std::uint8_t) (v >> 7), b, 0x26, (std::uint8_t) (v & 0x7F) };
}

// Softkey drücken (nur SQ): „/softkey 3“; Note On 9N SK 7F, danach Note Off; Softkey 1 = Note 30 (hex), SQ-5 hat 8, SQ-6/-7 haben 16
constexpr int kSqSoftkeys = 16;
inline int parseAvantisSoftkey (const std::string& text, AvantisConsole console = AvantisConsole::SQ)
{
    if (console != AvantisConsole::SQ) return 0;
    const auto w = avantisWords (text);
    if (w.size() != 2 || w[0] != "/softkey" || w[1].empty() || w[1].size() > 2) return 0;
    if (! std::all_of (w[1].begin(), w[1].end(), [] (char c) { return c >= '0' && c <= '9'; })) return 0;
    const int n = std::stoi (w[1]);
    return n >= 1 && n <= kSqSoftkeys ? n : 0;
}
inline std::vector<std::uint8_t> avantisSoftkeyBytes (int key, int baseChannel, AvantisConsole console = AvantisConsole::SQ)
{
    if (console != AvantisConsole::SQ || key < 1 || key > kSqSoftkeys || baseChannel < 1 || baseChannel > avantisMaxBaseChannel (console)) return {};
    const auto n = (std::uint8_t) (baseChannel - 1);
    const auto note = (std::uint8_t) (0x30 + key - 1);
    return { (std::uint8_t) (0x90 | n), note, 0x7F, (std::uint8_t) (0x80 | n), note, 0x00 };
}

// Prüft eine Nachricht an die Avantis (Szene, Mute oder Pegel); leer = in Ordnung
inline std::string avantisMessageError (const std::string& text, AvantisConsole console = AvantisConsole::Avantis)
{
    if (parseAvantisScene (text, console) > 0 || parseAvantisMute (text, console) || parseAvantisFader (text, console) || parseAvantisSend (text, console)
        || parseAvantisPan (text, console) || parseAvantisSoftkey (text, console) > 0) return {};
    return std::string (avantisConsoleName (console)) + ": Szene (/scene 5), Mute (/mute eingang 5 an), Pegel (/fader dca 2 -10), Send (/send eingang 5 aux 2 -10)"
           + (console == AvantisConsole::SQ ? ", Panorama (/pan eingang 5 -30) oder Softkey (/softkey 3)" : "") + " angeben – Kanalart und Nummer müssen es an diesem Pult geben";
}

// Fertige Bytes für eine Nachricht (Szene, Mute oder Pegel)
inline std::vector<std::uint8_t> avantisBytes (const std::string& text, int baseChannel, AvantisConsole console = AvantisConsole::Avantis)
{
    if (const auto m = parseAvantisMute (text, console)) return avantisMuteBytes (*m, baseChannel, console);
    if (const auto f = parseAvantisFader (text, console)) return avantisFaderBytes (*f, baseChannel, console);
    if (const auto sd = parseAvantisSend (text, console)) return avantisSendBytes (*sd, baseChannel, console);
    if (const auto pn = parseAvantisPan (text, console)) return avantisPanBytes (*pn, baseChannel, console);
    if (const int sk = parseAvantisSoftkey (text, console)) return avantisSoftkeyBytes (sk, baseChannel, console);
    return avantisSceneBytes (parseAvantisScene (text, console), baseChannel, console);
}
} // namespace avc
