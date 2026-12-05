// SPDX-License-Identifier: AGPL-3.0-or-later
// AVC Studio – OSC 1.0 lesen und schreiben (Nachrichten und Bundles), ohne Abhängigkeiten
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace avc
{
struct OscArg
{
    enum class Type { Int, Float, String, Blob, True, False, Nil };
    Type type = Type::Nil;
    std::int32_t i = 0;
    float f = 0.0f;
    std::string s; // auch Blob-Inhalt

    static OscArg integer (std::int32_t v) { OscArg a; a.type = Type::Int; a.i = v; return a; }
    static OscArg number (float v) { OscArg a; a.type = Type::Float; a.f = v; return a; }
    static OscArg text (std::string v) { OscArg a; a.type = Type::String; a.s = std::move (v); return a; }
    static OscArg boolean (bool v) { OscArg a; a.type = v ? Type::True : Type::False; return a; }

    bool isNumber () const { return type == Type::Int || type == Type::Float; }
    double asNumber () const { return type == Type::Int ? (double) i : type == Type::Float ? (double) f : type == Type::True ? 1.0 : 0.0; }
    std::string asString () const;
};

struct OscMessage
{
    std::string address;
    std::vector<OscArg> args;
};

// Zerlegt ein UDP-Paket (Nachricht oder Bundle, verschachtelt) in Nachrichten; false bei ungültigen Daten
bool decodeOsc (const std::uint8_t* data, size_t size, std::vector<OscMessage>& out);
std::vector<std::uint8_t> encodeOsc (const OscMessage& m);

// Textform „/cue/1/start 1 2.5 "zwei Wörter"“ → Nachricht (ganze Zahlen → Int, Kommazahlen → Float, sonst Text)
bool parseOscText (const std::string& text, OscMessage& out, std::string& error);

// OSC über TCP (OSC 1.1, wie QLab): SLIP-Rahmung (END = 0xC0)
std::vector<std::uint8_t> slipEncode (const std::vector<std::uint8_t>& packet);

// Fade-Wert in eine Nachricht einsetzen: „#v“ wird ersetzt, sonst wird der Wert als letztes Argument angehängt
std::string withFadeValue (const std::string& message, double value);
} // namespace avc
