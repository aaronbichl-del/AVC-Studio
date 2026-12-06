// AVC Studio – Cue-Eigenschaften als JSON lesen und ändern
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "CueEdit.h"

#include "CueProperties.h"
#include "CueTools.h"

#include <cmath>
#include <algorithm>
#include <cstdio>

namespace avc
{
namespace
{
std::string colourText (const Color& c)
{
    if (! c.isSet()) return "none";
    char buf[8];
    std::snprintf (buf, sizeof buf, "#%02x%02x%02x", c.r, c.g, c.b);
    return buf;
}

bool parseColour (const std::string& s, Color& out)
{
    if (s == "none" || s.empty()) { out = {}; return true; }
    unsigned r = 0, g = 0, b = 0;
    if (s.size() != 7 || s[0] != '#' || std::sscanf (s.c_str() + 1, "%02x%02x%02x", &r, &g, &b) != 3) return false;
    out = { (std::uint8_t) r, (std::uint8_t) g, (std::uint8_t) b, 255 };
    return true;
}

// Zahl aus JSON (auch als Text mit Komma); false bei Unsinn
bool number (const nlohmann::json& v, double& out)
{
    if (v.is_number()) { out = v.get<double>(); return std::isfinite (out); }
    if (! v.is_string()) return false;
    auto s = v.get<std::string>();
    for (auto& ch : s) if (ch == ',') ch = '.';
    char* end = nullptr;
    out = std::strtod (s.c_str(), &end);
    return end != s.c_str() && *end == 0 && std::isfinite (out);
}

const char* const kVisual[] = { "opacity", "translationX", "translationY", "scale", "rotation" };
std::vector<std::string> pathOf (const std::string& key)
{
    if (key == "level") return { "sliderLevel", "0" };
    if (key == "scale") return { "scaleX" };
    return { key };
}
} // namespace

nlohmann::json editableCueFields (const Cue& c)
{
    nlohmann::json j = {
        { "uniqueID", c.id }, { "type", enumName (c.type) },
        { "number", c.number }, { "name", c.name }, { "displayName", c.displayName() }, { "notes", c.notes },
        { "preWait", c.preWait }, { "postWait", c.postWait }, { "continue", enumName (c.continueMode) },
        { "armed", c.armed }, { "flagged", c.flagged }, { "color", colourText (c.color) },
    };
    if (canSetActionDuration (c)) j["duration"] = c.actionDuration();
    if (auto lv = getCueProperty (c, pathOf ("level")))
        j["level"] = std::isinf (*lv) ? nlohmann::json() : nlohmann::json (*lv);
    for (auto* k : kVisual)
        if (auto v = getCueProperty (c, pathOf (k))) j[k] = *v;
    return j;
}

bool applyCueEdit (Workspace& w, Cue& c, const nlohmann::json& f, std::string& error)
{
    if (! f.is_object()) { error = "Felder fehlen"; return false; }
    // Zwei Durchgänge: erst alles prüfen, dann übernehmen – so bleibt der Cue bei einem Fehler unverändert
    // (Cue lässt sich wegen der Kind-Cues nicht einfach kopieren)
    for (int pass = 0; pass < 2; ++pass)
    {
        const bool apply = pass == 1;
        for (auto& [key, v] : f.items())
        {
            double x = 0.0;
            auto bad = [&] { error = "Ungültiger Wert für " + key; return false; };
            if (key == "number")
            {
                if (! v.is_string()) return bad();
                const auto n = v.get<std::string>();
                if (! n.empty() && w.isNumberUsed (n, &c)) { error = "Nummer " + n + " ist schon vergeben"; return false; }
                if (apply) c.number = n;
            }
            else if (key == "name") { if (! v.is_string()) return bad(); if (apply) c.name = v.get<std::string>(); }
            else if (key == "notes") { if (! v.is_string()) return bad(); if (apply) c.notes = v.get<std::string>(); }
            else if (key == "preWait") { if (! number (v, x) || x < 0) return bad(); if (apply) c.preWait = x; }
            else if (key == "postWait") { if (! number (v, x) || x < 0) return bad(); if (apply) c.postWait = x; }
            else if (key == "continue")
            {
                ContinueMode m;
                if (! v.is_string() || ! parseEnum (v.get<std::string>(), m)) return bad();
                if (apply) c.continueMode = m;
            }
            else if (key == "armed") { if (! v.is_boolean()) return bad(); if (apply) c.armed = v.get<bool>(); }
            else if (key == "flagged") { if (! v.is_boolean()) return bad(); if (apply) c.flagged = v.get<bool>(); }
            else if (key == "color")
            {
                Color col;
                if (! v.is_string() || ! parseColour (v.get<std::string>(), col)) return bad();
                if (apply) c.color = col;
            }
            else if (key == "duration")
            {
                if (! number (v, x) || x <= 0 || ! canSetActionDuration (c)) return bad();
                if (apply) setActionDuration (c, x);
            }
            else if (key == "level" || std::find (std::begin (kVisual), std::end (kVisual), key) != std::end (kVisual))
            {
                if (key == "level" && v.is_null()) x = -1000.0; // −∞
                else if (! number (v, x)) return bad();
                if (! getCueProperty (c, pathOf (key)).has_value()) return bad();
                if (apply) setCueProperty (c, pathOf (key), x);
            }
            else if (key == "uniqueID" || key == "type" || key == "displayName") continue; // nur lesbar
            else { error = "Unbekanntes Feld " + key; return false; }
        }
    }
    return true;
}
} // namespace avc
