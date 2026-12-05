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
} // namespace avc
