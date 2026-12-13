// SPDX-License-Identifier: AGPL-3.0-or-later
#include "LightCommand.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <sstream>

namespace avc
{
namespace
{
    std::string lower (std::string s)
    {
        for (auto& ch : s) ch = (char) std::tolower ((unsigned char) ch);
        return s;
    }

    std::string trim (const std::string& s)
    {
        const auto a = s.find_first_not_of (" \t\r");
        if (a == std::string::npos) return {};
        const auto b = s.find_last_not_of (" \t\r");
        return s.substr (a, b - a + 1);
    }

    bool parseInt (const std::string& s, long& v)
    {
        if (s.empty() || s.size() > 9) return false; // mehr als 9 Ziffern passen in keine Adresse und lösen sonst eine Ausnahme aus
        for (char ch : s) if (! std::isdigit ((unsigned char) ch)) return false;
        v = std::stol (s);
        return true;
    }

    bool parseValue (std::string s, double& v)
    {
        s = lower (trim (s));
        if (! s.empty() && s.back() == '%') s = trim (s.substr (0, s.size() - 1));
        if (s == "full" || s == "voll" || s == "ff") { v = 100.0; return true; }
        if (s == "out" || s == "aus") { v = 0.0; return true; }
        std::replace (s.begin(), s.end(), ',', '.');
        if (s.empty()) return false;
        char* end = nullptr;
        v = std::strtod (s.c_str(), &end);
        if (end == nullptr || *end != '\0' || ! std::isfinite (v)) return false;
        v = std::clamp (v, 0.0, 100.0);
        return true;
    }

    bool hasChannel (const Fixture& f, const std::string& param)
    {
        for (auto& c : f.channels)
            if (lower (c) == param) return true;
        return false;
    }

    std::string formatValue (double v)
    {
        if (v >= 100.0) return "full";
        char buf[32];
        std::snprintf (buf, sizeof buf, "%.1f", v);
        std::string s = buf;
        if (s.size() > 2 && s.substr (s.size() - 2) == ".0") s.resize (s.size() - 2);
        return s;
    }
} // namespace

LightCommandResult parseLightCommand (const std::string& text, const std::vector<Fixture>& fixtures, const std::vector<LightGroup>& groups)
{
    LightCommandResult res;
    std::vector<std::pair<std::string, std::string>> order; // (fixture id, param) in Reihenfolge
    std::map<std::pair<std::string, std::string>, double> values;

    std::istringstream in (text);
    std::string line;
    int lineNo = 0;
    auto fail = [&] (const std::string& msg)
    {
        res.error = "Zeile " + std::to_string (lineNo) + ": " + msg;
        res.levels.clear();
        return res;
    };

    while (std::getline (in, line))
    {
        ++lineNo;
        // Kommentare entfernen
        for (const char* c : { "#", "//" })
            if (auto p = line.find (c); p != std::string::npos) line = line.substr (0, p);
        line = trim (line);
        if (line.empty()) continue;

        auto op = line.find_first_of ("@=");
        if (op == std::string::npos)
            return fail ("„@“ oder „=“ fehlt (Beispiel: 1-4 @ 50)");
        const std::string left = trim (line.substr (0, op));
        double value = 0.0;
        if (! parseValue (line.substr (op + 1), value))
            return fail ("Wert nicht erkannt: „" + trim (line.substr (op + 1)) + "“ (0–100, full oder out)");

        // Auswahl zerlegen
        std::string tmp = left;
        std::replace (tmp.begin(), tmp.end(), ',', ' ');
        std::istringstream ls (tmp);
        std::vector<std::string> tokens;
        for (std::string t; ls >> t;) tokens.push_back (t);
        if (tokens.empty())
            return fail ("Kein Scheinwerfer angegeben");

        std::vector<const Fixture*> selected;
        bool broad = false; // „alle“ oder Bereich: fehlende Parameter still überspringen
        std::string param = "intensity";

        auto findByName = [&] (const std::string& name) -> const Fixture*
        {
            for (auto& f : fixtures)
                if (lower (f.name) == lower (name)) return &f;
            return nullptr;
        };

        for (size_t i = 0; i < tokens.size(); ++i)
        {
            const std::string tok = tokens[i];
            const std::string lt = lower (tok);
            if (lt == "alle" || lt == "all")
            {
                broad = true;
                for (auto& f : fixtures) selected.push_back (&f);
                continue;
            }
            if (auto dash = tok.find ('-'); dash != std::string::npos && dash > 0)
            {
                long a, b;
                if (parseInt (tok.substr (0, dash), a) && parseInt (tok.substr (dash + 1), b))
                {
                    if (a > b) std::swap (a, b);
                    broad = true;
                    bool any = false;
                    for (auto& f : fixtures)
                    {
                        long n;
                        if (parseInt (f.name, n) && n >= a && n <= b) { selected.push_back (&f); any = true; }
                    }
                    if (! any) return fail ("Kein Scheinwerfer im Bereich " + tok);
                    continue;
                }
            }
            if (const Fixture* f = findByName (tok))
            {
                selected.push_back (f);
                continue;
            }
            if (auto g = std::find_if (groups.begin(), groups.end(), [&] (const LightGroup& gr) { return lower (gr.name) == lt; }); g != groups.end())
            {
                broad = true; // Gruppen wie „alle“: Scheinwerfer ohne den Parameter auslassen
                for (auto& m : g->members)
                    if (const Fixture* f = findByName (m)) selected.push_back (f);
                continue;
            }
            // letztes Wort darf ein Parameter sein
            if (i + 1 == tokens.size() && ! selected.empty())
            {
                param = lt;
                continue;
            }
            return fail ("Unbekannter Scheinwerfer „" + tok + "“");
        }
        if (selected.empty())
            return fail ("Kein Scheinwerfer angegeben");

        bool anyWithParam = false;
        for (const Fixture* f : selected)
        {
            if (! hasChannel (*f, param))
            {
                if (broad) continue;
                return fail ("Scheinwerfer „" + f->name + "“ hat keinen Parameter „" + param + "“");
            }
            anyWithParam = true;
            auto key = std::make_pair (f->id, param);
            if (! values.count (key)) order.push_back (key);
            values[key] = value;
        }
        if (! anyWithParam)
            return fail ("Kein ausgewählter Scheinwerfer hat den Parameter „" + param + "“");
    }

    for (auto& key : order)
        res.levels.push_back ({ key.first, key.second, values[key] });
    return res;
}

std::string lightLevelsToCommand (const std::vector<LightLevel>& levels, const std::vector<Fixture>& fixtures)
{
    auto nameOf = [&] (const std::string& id) -> std::string
    {
        for (auto& f : fixtures)
            if (f.id == id) return f.name;
        return id;
    };
    // Gruppen gleicher (Parameter, Wert) in Reihenfolge des ersten Auftretens
    struct Group { std::string param; double value; std::vector<std::string> names; };
    std::vector<Group> groups;
    for (auto& l : levels)
    {
        auto it = std::find_if (groups.begin(), groups.end(), [&] (const Group& g) { return g.param == l.param && g.value == l.value; });
        if (it == groups.end()) { groups.push_back ({ l.param, l.value, {} }); it = groups.end() - 1; }
        it->names.push_back (nameOf (l.fixture));
    }

    std::string out;
    for (auto& g : groups)
    {
        std::vector<long> nums;
        std::vector<std::string> others;
        for (auto& n : g.names)
        {
            long v;
            if (parseInt (n, v)) nums.push_back (v);
            else others.push_back (n);
        }
        std::sort (nums.begin(), nums.end());
        nums.erase (std::unique (nums.begin(), nums.end()), nums.end());
        std::string sel;
        for (size_t i = 0; i < nums.size();)
        {
            size_t j = i;
            while (j + 1 < nums.size() && nums[j + 1] == nums[j] + 1) ++j;
            if (! sel.empty()) sel += " ";
            sel += std::to_string (nums[i]);
            if (j > i) sel += "-" + std::to_string (nums[j]);
            i = j + 1;
        }
        for (auto& o : others)
        {
            if (! sel.empty()) sel += " ";
            sel += o;
        }
        if (! out.empty()) out += "\n";
        out += sel;
        if (g.param != "intensity") out += " " + g.param + " = " + formatValue (g.value);
        else out += " @ " + formatValue (g.value);
    }
    return out;
}
} // namespace avc
