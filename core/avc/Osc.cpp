// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Osc.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace avc
{
std::string OscArg::asString () const
{
    switch (type)
    {
        case Type::String: case Type::Blob: return s;
        case Type::Int: return std::to_string (i);
        case Type::Float:
        {
            std::string t = std::to_string (f);
            while (! t.empty() && t.back() == '0') t.pop_back();
            if (! t.empty() && t.back() == '.') t.pop_back();
            return t;
        }
        case Type::True: return "1";
        case Type::False: return "0";
        case Type::Nil: break;
    }
    return {};
}

namespace
{
    struct Reader
    {
        const std::uint8_t* p;
        size_t n, pos = 0;
        bool ok = true;

        size_t pad4 (size_t v) const { return (v + 3) & ~size_t (3); }
        std::string str ()
        {
            const size_t start = pos;
            while (pos < n && p[pos] != 0) ++pos;
            if (pos >= n) { ok = false; return {}; }
            std::string s ((const char*) p + start, pos - start);
            pos = pad4 (pos + 1);
            if (pos > n) ok = false;
            return s;
        }
        std::uint32_t u32 ()
        {
            if (pos + 4 > n) { ok = false; return 0; }
            const std::uint32_t v = (std::uint32_t) p[pos] << 24 | (std::uint32_t) p[pos + 1] << 16 | (std::uint32_t) p[pos + 2] << 8 | p[pos + 3];
            pos += 4;
            return v;
        }
    };

    bool decodeMessage (const std::uint8_t* data, size_t size, std::vector<OscMessage>& out);

    bool decodeBundle (const std::uint8_t* data, size_t size, std::vector<OscMessage>& out, int depth)
    {
        if (depth > 8) return false;
        Reader r { data, size };
        r.str(); // "#bundle"
        r.u32(); r.u32(); // Zeitmarke (wird sofort ausgeführt)
        while (r.ok && r.pos < size)
        {
            const std::uint32_t len = r.u32();
            if (! r.ok || len == 0 || len % 4 != 0 || r.pos + len > size) return false;
            const std::uint8_t* e = data + r.pos;
            const bool ok = len >= 8 && std::memcmp (e, "#bundle", 8) == 0 ? decodeBundle (e, len, out, depth + 1) : decodeMessage (e, len, out);
            if (! ok) return false;
            r.pos += len;
        }
        return r.ok;
    }

    bool decodeMessage (const std::uint8_t* data, size_t size, std::vector<OscMessage>& out)
    {
        Reader r { data, size };
        OscMessage m;
        m.address = r.str();
        if (! r.ok || m.address.empty() || m.address[0] != '/') return false;
        if (r.pos >= size) { out.push_back (std::move (m)); return true; } // ohne Typ-Tags
        const std::string tags = r.str();
        if (! r.ok || tags.empty() || tags[0] != ',') return false;
        for (size_t k = 1; k < tags.size() && r.ok; ++k)
        {
            OscArg a;
            switch (tags[k])
            {
                case 'i': a.type = OscArg::Type::Int; a.i = (std::int32_t) r.u32(); break;
                case 'f':
                {
                    a.type = OscArg::Type::Float;
                    const std::uint32_t bits = r.u32();
                    std::memcpy (&a.f, &bits, 4);
                    break;
                }
                case 's': case 'S': a.type = OscArg::Type::String; a.s = r.str(); break;
                case 'b':
                {
                    a.type = OscArg::Type::Blob;
                    const std::uint32_t len = r.u32();
                    if (! r.ok || r.pos + len > size) return false;
                    a.s.assign ((const char*) data + r.pos, len);
                    r.pos = r.pad4 (r.pos + len);
                    break;
                }
                case 'T': a.type = OscArg::Type::True; break;
                case 'F': a.type = OscArg::Type::False; break;
                case 'N': case 'I': a.type = OscArg::Type::Nil; break;
                case 'h': case 't': { a.type = OscArg::Type::Int; r.u32(); a.i = (std::int32_t) r.u32(); break; } // 64 Bit: unterer Teil
                case 'd':
                {
                    a.type = OscArg::Type::Float;
                    const std::uint64_t hi = r.u32(), lo = r.u32();
                    const std::uint64_t bits = hi << 32 | lo;
                    double d;
                    std::memcpy (&d, &bits, 8);
                    a.f = (float) d;
                    break;
                }
                default: return false;
            }
            m.args.push_back (std::move (a));
        }
        if (! r.ok) return false;
        out.push_back (std::move (m));
        return true;
    }

    void putStr (std::vector<std::uint8_t>& b, const std::string& s)
    {
        b.insert (b.end(), s.begin(), s.end());
        b.push_back (0);
        while (b.size() % 4 != 0) b.push_back (0);
    }
    void putU32 (std::vector<std::uint8_t>& b, std::uint32_t v)
    {
        for (int k = 3; k >= 0; --k) b.push_back ((std::uint8_t) (v >> (k * 8)));
    }
} // namespace

bool decodeOsc (const std::uint8_t* data, size_t size, std::vector<OscMessage>& out)
{
    if (data == nullptr || size < 4 || size % 4 != 0) return false;
    if (size >= 16 && std::memcmp (data, "#bundle", 8) == 0) return decodeBundle (data, size, out, 0);
    return decodeMessage (data, size, out);
}

std::vector<std::uint8_t> encodeOsc (const OscMessage& m)
{
    std::vector<std::uint8_t> b;
    putStr (b, m.address);
    std::string tags = ",";
    for (auto& a : m.args)
        tags += a.type == OscArg::Type::Int ? 'i' : a.type == OscArg::Type::Float ? 'f' : a.type == OscArg::Type::String ? 's'
              : a.type == OscArg::Type::Blob ? 'b' : a.type == OscArg::Type::True ? 'T' : a.type == OscArg::Type::False ? 'F' : 'N';
    putStr (b, tags);
    for (auto& a : m.args)
    {
        switch (a.type)
        {
            case OscArg::Type::Int: putU32 (b, (std::uint32_t) a.i); break;
            case OscArg::Type::Float: { std::uint32_t bits; std::memcpy (&bits, &a.f, 4); putU32 (b, bits); break; }
            case OscArg::Type::String: putStr (b, a.s); break;
            case OscArg::Type::Blob:
                putU32 (b, (std::uint32_t) a.s.size());
                b.insert (b.end(), a.s.begin(), a.s.end());
                while (b.size() % 4 != 0) b.push_back (0);
                break;
            default: break;
        }
    }
    return b;
}
bool parseOscText (const std::string& text, OscMessage& out, std::string& error)
{
    // Wörter trennen, Anführungszeichen zusammenhalten
    std::vector<std::pair<std::string, bool>> tokens; // Text, war in Anführungszeichen
    std::string cur;
    bool quoted = false, inQuote = false;
    auto flush = [&]
    {
        if (! cur.empty() || quoted) tokens.push_back ({ cur, quoted });
        cur.clear();
        quoted = false;
    };
    for (char ch : text)
    {
        if (inQuote)
        {
            if (ch == '"') inQuote = false;
            else cur += ch;
        }
        else if (ch == '"') { inQuote = true; quoted = true; }
        else if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') flush();
        else cur += ch;
    }
    if (inQuote) { error = "Anführungszeichen nicht geschlossen"; return false; }
    flush();
    if (tokens.empty() || tokens[0].second || tokens[0].first.empty() || tokens[0].first[0] != '/')
    {
        error = "Die Nachricht muss mit einer OSC-Adresse beginnen (z. B. /cue/1/start).";
        return false;
    }
    for (char ch : tokens[0].first)
        if (ch == ' ' || ch == '#' || ch == ',' || (unsigned char) ch < 32)
        {
            error = "Ungültige OSC-Adresse: " + tokens[0].first;
            return false;
        }
    OscMessage m;
    m.address = tokens[0].first;
    for (size_t k = 1; k < tokens.size(); ++k)
    {
        const auto& [t, q] = tokens[k];
        if (q) { m.args.push_back (OscArg::text (t)); continue; }
        const bool digits = t.find_first_of ("0123456789") != std::string::npos;
        if (digits && t.find_first_not_of ("+-0123456789") == std::string::npos)
        {
            try { m.args.push_back (OscArg::integer ((std::int32_t) std::stol (t))); continue; } catch (...) {}
        }
        if (digits && t.find_first_not_of ("+-0123456789.eE") == std::string::npos)
        {
            try { m.args.push_back (OscArg::number (std::stof (t))); continue; } catch (...) {}
        }
        m.args.push_back (OscArg::text (t));
    }
    out = std::move (m);
    return true;
}

std::vector<std::uint8_t> slipEncode (const std::vector<std::uint8_t>& packet)
{
    constexpr std::uint8_t END = 0xC0, ESC = 0xDB, ESC_END = 0xDC, ESC_ESC = 0xDD;
    std::vector<std::uint8_t> out;
    out.reserve (packet.size() + 2);
    out.push_back (END);
    for (auto b : packet)
    {
        if (b == END) { out.push_back (ESC); out.push_back (ESC_END); }
        else if (b == ESC) { out.push_back (ESC); out.push_back (ESC_ESC); }
        else out.push_back (b);
    }
    out.push_back (END);
    return out;
}

std::string withFadeValue (const std::string& message, double value)
{
    char buf[32];
    std::snprintf (buf, sizeof buf, "%.4f", value);
    std::string v = buf;
    while (v.size() > 1 && v.back() == '0') v.pop_back();
    if (v.back() == '.') v += '0'; // immer als Kommazahl (OSC-Float)
    const auto pos = message.find ("#v");
    if (pos != std::string::npos) return message.substr (0, pos) + v + message.substr (pos + 2);
    return message + " " + v;
}
} // namespace avc
