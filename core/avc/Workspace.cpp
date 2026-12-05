// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Workspace.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace fs = std::filesystem;
using nlohmann::json;

namespace avc
{
namespace
{
    // UTF-8-Pfade unabhängig von der Codepage (Windows) umwandeln
    fs::path toPath (const std::string& s)
    {
        return fs::path (std::u8string (reinterpret_cast<const char8_t*> (s.data()), s.size()));
    }
    std::string fromU8 (const std::u8string& s) { return std::string (reinterpret_cast<const char*> (s.data()), s.size()); }

    constexpr const char* kFormat = "avc-studio-workspace";
    constexpr int kFormatVersion = 1;

    // ------------------------------------------------------------- Hilfen

    json num (double v)
    {
        if (std::isinf (v)) return v > 0 ? json ("inf") : json ("-inf");
        return v;
    }

    double getNum (const json& j, const char* key, double def)
    {
        auto it = j.find (key);
        if (it == j.end()) return def;
        if (it->is_number()) return it->get<double>();
        if (it->is_string())
        {
            const auto s = it->get<std::string>();
            if (s == "inf") return kInfinite;
            if (s == "-inf") return kSilentDb;
        }
        return def;
    }

    template <typename T>
    T get (const json& j, const char* key, T def)
    {
        auto it = j.find (key);
        if (it == j.end() || it->is_null()) return def;
        try { return it->get<T>(); } catch (...) { return def; }
    }

    template <typename E>
    E getEnum (const json& j, const char* key, E def)
    {
        auto it = j.find (key);
        if (it == j.end() || ! it->is_string()) return def;
        E v = def;
        return parseEnum (it->get<std::string>(), v) ? v : def;
    }

    json colorToJson (const Color& c) { return json::array ({ c.r, c.g, c.b, c.a }); }
    Color colorFromJson (const json& j, Color def)
    {
        if (! j.is_array() || j.size() != 4) return def;
        Color c;
        c.r = (std::uint8_t) j[0].get<int>(); c.g = (std::uint8_t) j[1].get<int>();
        c.b = (std::uint8_t) j[2].get<int>(); c.a = (std::uint8_t) j[3].get<int>();
        return c;
    }

    const char* paramKindName (ParamId::Kind k)
    {
        switch (k)
        {
            case ParamId::Kind::MainLevel: return "main";
            case ParamId::Kind::OutputLevel: return "output";
            case ParamId::Kind::Crosspoint: return "crosspoint";
            case ParamId::Kind::Opacity: return "opacity";
            case ParamId::Kind::TranslateX: return "translateX";
            case ParamId::Kind::TranslateY: return "translateY";
            case ParamId::Kind::ScaleX: return "scaleX";
            case ParamId::Kind::ScaleY: return "scaleY";
            case ParamId::Kind::RotateX: return "rotateX";
            case ParamId::Kind::RotateY: return "rotateY";
            case ParamId::Kind::RotateZ: return "rotateZ";
            case ParamId::Kind::Rate: return "rate";
        }
        return "main";
    }

    bool paramKindFrom (const std::string& s, ParamId::Kind& k)
    {
        for (int i = 0; i <= (int) ParamId::Kind::Rate; ++i)
            if (s == paramKindName ((ParamId::Kind) i)) { k = (ParamId::Kind) i; return true; }
        return false;
    }

    json timingToJson (const MediaTiming& t)
    {
        return { { "fileDuration", t.fileDuration }, { "start", t.startTime }, { "end", t.endTime },
                 { "playCount", t.playCount }, { "sliceMarkers", t.sliceMarkers }, { "sliceCounts", t.sliceCounts },
                 { "rate", t.rate } };
    }

    MediaTiming timingFromJson (const json& j)
    {
        MediaTiming t;
        if (! j.is_object()) return t;
        t.fileDuration = getNum (j, "fileDuration", 0.0);
        t.startTime = getNum (j, "start", 0.0);
        t.endTime = getNum (j, "end", -1.0);
        t.playCount = get (j, "playCount", 1);
        t.sliceMarkers = get (j, "sliceMarkers", std::vector<double> {});
        t.sliceCounts = get (j, "sliceCounts", std::vector<int> {});
        t.rate = getNum (j, "rate", 1.0);
        return t;
    }

    json geometryToJson (const Geometry& g)
    {
        return { { "fill", enumName (g.fill) }, { "tx", g.translateX }, { "ty", g.translateY },
                 { "sx", g.scaleX }, { "sy", g.scaleY }, { "lockAspect", g.lockAspect },
                 { "rx", g.rotateX }, { "ry", g.rotateY }, { "rz", g.rotateZ },
                 { "ax", g.anchorX }, { "ay", g.anchorY },
                 { "crop", { g.cropLeft, g.cropRight, g.cropTop, g.cropBottom } } };
    }

    Geometry geometryFromJson (const json& j)
    {
        Geometry g;
        if (! j.is_object()) return g;
        g.fill = getEnum (j, "fill", FillMode::Fit);
        g.translateX = getNum (j, "tx", 0); g.translateY = getNum (j, "ty", 0);
        g.scaleX = getNum (j, "sx", 1); g.scaleY = getNum (j, "sy", 1);
        g.lockAspect = get (j, "lockAspect", true);
        g.rotateX = getNum (j, "rx", 0); g.rotateY = getNum (j, "ry", 0); g.rotateZ = getNum (j, "rz", 0);
        g.anchorX = getNum (j, "ax", 0); g.anchorY = getNum (j, "ay", 0);
        auto crop = get (j, "crop", std::vector<double> {});
        if (crop.size() == 4) { g.cropLeft = crop[0]; g.cropRight = crop[1]; g.cropTop = crop[2]; g.cropBottom = crop[3]; }
        return g;
    }

    using PathFn = std::function<std::string (const std::string&)>;

    json cueToJson (const Cue& c, const PathFn& storePath)
    {
        json j = {
            { "id", c.id }, { "type", enumName (c.type) }, { "number", c.number }, { "name", c.name },
            { "notes", c.notes }, { "flagged", c.flagged }, { "armed", c.armed },
            { "preWait", c.preWait }, { "postWait", c.postWait },
            { "continue", enumName (c.continueMode) }, { "secondTrigger", enumName (c.secondTrigger) }
        };
        if (c.color.isSet()) j["color"] = colorToJson (c.color);
        if (! c.hotkey.empty()) j["hotkey"] = c.hotkey;
        if (! c.target.empty()) j["target"] = c.target;
        if (c.parent != nullptr && c.parent->type == CueType::CueCart)
            j["cart"] = { c.cartRow, c.cartColumn };

        switch (c.type)
        {
            case CueType::Audio:
            {
                const auto& a = c.audio;
                json xp = json::array();
                for (auto& p : a.crosspoints) xp.push_back ({ p.input, p.output, num (p.db) });
                json outs = json::array();
                for (double d : a.outputDb) outs.push_back (num (d));
                j["audio"] = { { "file", storePath (a.file) }, { "patch", a.patch }, { "timing", timingToJson (a.timing) },
                               { "main", num (a.mainDb) }, { "outputs", outs }, { "crosspoints", xp },
                               { "trim", a.trimDb }, { "preservePitch", a.preservePitch },
                               { "channels", a.fileChannels }, { "sampleRate", a.fileSampleRate } };
                break;
            }
            case CueType::Video:
            {
                const auto& v = c.video;
                json outs = json::array();
                for (double d : v.outputDb) outs.push_back (num (d));
                j["video"] = { { "file", storePath (v.file) }, { "stage", v.stage }, { "patch", v.patch },
                               { "timing", timingToJson (v.timing) }, { "geometry", geometryToJson (v.geometry) },
                               { "opacity", v.opacity }, { "layer", v.layer }, { "blend", enumName (v.blend) },
                               { "holdAtEnd", v.holdAtEnd }, { "smooth", v.smooth }, { "imageDuration", num (v.imageDuration) },
                               { "main", num (v.mainDb) }, { "outputs", outs },
                               { "width", v.videoWidth }, { "height", v.videoHeight }, { "still", v.isStill } };
                break;
            }
            case CueType::Text:
            {
                const auto& t = c.text;
                j["text"] = { { "text", t.text }, { "stage", t.stage }, { "font", t.fontName }, { "size", t.fontSize },
                              { "bold", t.bold }, { "italic", t.italic }, { "color", colorToJson (t.color) },
                              { "background", colorToJson (t.background) }, { "align", enumName (t.align) },
                              { "lineSpacing", t.lineSpacing }, { "geometry", geometryToJson (t.geometry) },
                              { "opacity", t.opacity }, { "layer", t.layer }, { "blend", enumName (t.blend) },
                              { "duration", num (t.duration) } };
                break;
            }
            case CueType::Fade:
            {
                json targets = json::array();
                for (auto& t : c.fade.targets)
                    targets.push_back ({ { "param", paramKindName (t.param.kind) }, { "a", t.param.a }, { "b", t.param.b }, { "value", num (t.value) } });
                j["fade"] = { { "duration", c.fade.duration }, { "curve", enumName (c.fade.curve) },
                              { "relative", c.fade.relative }, { "stopTarget", c.fade.stopTargetWhenDone }, { "targets", targets } };
                break;
            }
            case CueType::Group:
                j["group"] = { { "mode", enumName (c.group.mode) }, { "shuffle", c.group.shuffle }, { "loop", c.group.loop },
                               { "crossfade", c.group.crossfade }, { "crossfadeCurve", enumName (c.group.crossfadeCurve) } };
                break;
            case CueType::CueCart:
                j["grid"] = { c.cart.columns, c.cart.rows };
                break;
            case CueType::Load: j["loadTime"] = c.control.loadTime; break;
            case CueType::Devamp: j["devamp"] = enumName (c.control.devamp); break;
            case CueType::Target: j["newTarget"] = c.control.newTarget; break;
            case CueType::Wait: j["duration"] = c.control.waitDuration; break;
            case CueType::Stop: j["stopFade"] = c.control.stopFade; break;
            default: break;
        }

        if (isContainer (c.type))
        {
            json kids = json::array();
            for (auto& ch : c.children) kids.push_back (cueToJson (*ch, storePath));
            j["cues"] = kids;
        }
        return j;
    }

    std::vector<double> levelList (const json& j)
    {
        std::vector<double> out;
        if (! j.is_array()) return out;
        for (auto& v : j)
            out.push_back (v.is_number() ? v.get<double>() : (v.is_string() && v.get<std::string>() == "-inf" ? kSilentDb : 0.0));
        return out;
    }

    double levelValue (const json& v)
    {
        if (v.is_number()) return v.get<double>();
        if (v.is_string() && v.get<std::string>() == "-inf") return kSilentDb;
        if (v.is_string() && v.get<std::string>() == "inf") return kInfinite;
        return 0.0;
    }

    std::unique_ptr<Cue> cueFromJson (const json& j, const PathFn& resolve, bool newIds)
    {
        auto c = std::make_unique<Cue>();
        CueType type = CueType::Memo;
        if (! parseEnum (get<std::string> (j, "type", "memo"), type))
            type = CueType::Memo; // unbekannter Typ (neuere Version) → Memo, Daten bleiben erhalten nicht
        c->type = type;
        c->id = newIds ? makeId() : get<std::string> (j, "id", makeId());
        c->number = get<std::string> (j, "number", "");
        c->name = get<std::string> (j, "name", "");
        c->notes = get<std::string> (j, "notes", "");
        c->flagged = get (j, "flagged", false);
        c->armed = get (j, "armed", true);
        c->preWait = std::max (0.0, getNum (j, "preWait", 0.0));
        c->postWait = std::max (0.0, getNum (j, "postWait", 0.0));
        c->continueMode = getEnum (j, "continue", ContinueMode::None);
        c->secondTrigger = getEnum (j, "secondTrigger", SecondTrigger::DoNothing);
        if (j.contains ("color")) c->color = colorFromJson (j["color"], {});
        c->hotkey = get<std::string> (j, "hotkey", "");
        c->target = get<std::string> (j, "target", "");
        if (auto it = j.find ("cart"); it != j.end() && it->is_array() && it->size() == 2)
        {
            c->cartRow = (*it)[0].get<int>();
            c->cartColumn = (*it)[1].get<int>();
        }

        if (auto it = j.find ("audio"); it != j.end() && it->is_object())
        {
            auto& a = c->audio; const json& o = *it;
            a.file = resolve (get<std::string> (o, "file", ""));
            a.patch = get<std::string> (o, "patch", "");
            a.timing = timingFromJson (o.value ("timing", json::object()));
            a.mainDb = o.contains ("main") ? levelValue (o["main"]) : 0.0;
            a.outputDb = levelList (o.value ("outputs", json::array()));
            for (auto& p : o.value ("crosspoints", json::array()))
                if (p.is_array() && p.size() == 3)
                    a.crosspoints.push_back ({ p[0].get<int>(), p[1].get<int>(), levelValue (p[2]) });
            a.trimDb = getNum (o, "trim", 0.0);
            a.preservePitch = get (o, "preservePitch", false);
            a.fileChannels = get (o, "channels", 0);
            a.fileSampleRate = getNum (o, "sampleRate", 0.0);
        }
        if (auto it = j.find ("video"); it != j.end() && it->is_object())
        {
            auto& v = c->video; const json& o = *it;
            v.file = resolve (get<std::string> (o, "file", ""));
            v.stage = get<std::string> (o, "stage", "");
            v.patch = get<std::string> (o, "patch", "");
            v.timing = timingFromJson (o.value ("timing", json::object()));
            v.geometry = geometryFromJson (o.value ("geometry", json::object()));
            v.opacity = std::clamp (getNum (o, "opacity", 1.0), 0.0, 1.0);
            v.layer = std::clamp (get (o, "layer", 500), 0, 1000);
            v.blend = getEnum (o, "blend", BlendMode::Normal);
            v.holdAtEnd = get (o, "holdAtEnd", false);
            v.smooth = get (o, "smooth", true);
            v.imageDuration = getNum (o, "imageDuration", kInfinite);
            v.mainDb = o.contains ("main") ? levelValue (o["main"]) : 0.0;
            v.outputDb = levelList (o.value ("outputs", json::array()));
            v.videoWidth = get (o, "width", 0);
            v.videoHeight = get (o, "height", 0);
            v.isStill = get (o, "still", false);
        }
        if (auto it = j.find ("text"); it != j.end() && it->is_object())
        {
            auto& t = c->text; const json& o = *it;
            t.text = get<std::string> (o, "text", "");
            t.stage = get<std::string> (o, "stage", "");
            t.fontName = get<std::string> (o, "font", "Arial");
            t.fontSize = getNum (o, "size", 72.0);
            t.bold = get (o, "bold", false);
            t.italic = get (o, "italic", false);
            t.color = colorFromJson (o.value ("color", json()), t.color);
            t.background = colorFromJson (o.value ("background", json()), t.background);
            t.align = getEnum (o, "align", TextAlign::Center);
            t.lineSpacing = getNum (o, "lineSpacing", 1.0);
            t.geometry = geometryFromJson (o.value ("geometry", json::object()));
            t.opacity = std::clamp (getNum (o, "opacity", 1.0), 0.0, 1.0);
            t.layer = std::clamp (get (o, "layer", 600), 0, 1000);
            t.blend = getEnum (o, "blend", BlendMode::Normal);
            t.duration = getNum (o, "duration", kInfinite);
        }
        if (auto it = j.find ("fade"); it != j.end() && it->is_object())
        {
            auto& f = c->fade; const json& o = *it;
            f.duration = std::max (0.0, getNum (o, "duration", 5.0));
            f.curve = getEnum (o, "curve", FadeCurve::SCurve);
            f.relative = get (o, "relative", false);
            f.stopTargetWhenDone = get (o, "stopTarget", false);
            for (auto& t : o.value ("targets", json::array()))
            {
                FadeTarget ft;
                if (! paramKindFrom (get<std::string> (t, "param", ""), ft.param.kind)) continue;
                ft.param.a = get (t, "a", 0);
                ft.param.b = get (t, "b", 0);
                ft.value = t.contains ("value") ? levelValue (t["value"]) : 0.0;
                f.targets.push_back (ft);
            }
        }
        if (auto it = j.find ("group"); it != j.end() && it->is_object())
        {
            auto& g = c->group; const json& o = *it;
            g.mode = getEnum (o, "mode", GroupMode::StartFirstAndEnter);
            g.shuffle = get (o, "shuffle", false);
            g.loop = get (o, "loop", false);
            g.crossfade = std::max (0.0, getNum (o, "crossfade", 0.0));
            g.crossfadeCurve = getEnum (o, "crossfadeCurve", FadeCurve::SCurve);
        }
        if (auto it = j.find ("grid"); it != j.end() && it->is_array() && it->size() == 2)
        {
            c->cart.columns = std::clamp ((*it)[0].get<int>(), 1, 16);
            c->cart.rows = std::clamp ((*it)[1].get<int>(), 1, 16);
        }
        c->control.loadTime = getNum (j, "loadTime", 0.0);
        c->control.devamp = getEnum (j, "devamp", DevampMode::NextSlice);
        c->control.newTarget = get<std::string> (j, "newTarget", "");
        c->control.waitDuration = std::max (0.0, getNum (j, "duration", 5.0));
        c->control.stopFade = std::max (0.0, getNum (j, "stopFade", 0.0));

        if (auto it = j.find ("cues"); it != j.end() && it->is_array() && isContainer (type))
            for (auto& ch : *it)
                if (ch.is_object())
                    c->addChild (cueFromJson (ch, resolve, newIds));
        return c;
    }
} // namespace

// ------------------------------------------------------------------ Workspace

Workspace::Workspace() : Workspace (true) {}

Workspace::Workspace (bool withDefaults)
{
    if (! withDefaults)
        return;
    addList (CueType::CueList);
    AudioPatch p;
    p.name = "Patch 1";
    p.cueOutputs = 2;
    settings.patches.push_back (p);
    VideoStage s;
    s.name = "Stage 1";
    settings.stages.push_back (s);
}

Cue* Workspace::addList (CueType type)
{
    auto l = makeCue (type);
    if (type == CueType::CueList && ! lists.empty())
        l->name = "Liste " + std::to_string (lists.size() + 1);
    lists.push_back (std::move (l));
    return lists.back().get();
}

void Workspace::forEach (const std::function<void (Cue&)>& fn) const
{
    std::function<void (Cue&)> walk = [&] (Cue& c)
    {
        fn (c);
        for (auto& ch : c.children)
            walk (*ch);
    };
    for (auto& l : lists)
        walk (*l);
}

Cue* Workspace::find (const CueId& id) const
{
    if (id.empty()) return nullptr;
    Cue* found = nullptr;
    std::function<bool (Cue&)> walk = [&] (Cue& c) -> bool
    {
        if (c.id == id) { found = &c; return true; }
        for (auto& ch : c.children)
            if (walk (*ch)) return true;
        return false;
    };
    for (auto& l : lists)
        if (walk (*l)) break;
    return found;
}

Cue* Workspace::findByNumber (const std::string& number) const
{
    if (number.empty()) return nullptr;
    Cue* found = nullptr;
    forEach ([&] (Cue& c) { if (found == nullptr && c.number == number) found = &c; });
    return found;
}

Cue* Workspace::listOf (const Cue* c) const
{
    while (c != nullptr && c->parent != nullptr)
        c = c->parent;
    return const_cast<Cue*> (c);
}

bool Workspace::isNumberUsed (const std::string& number, const Cue* except) const
{
    if (number.empty()) return false;
    bool used = false;
    forEach ([&] (Cue& c) { if (&c != except && c.number == number) used = true; });
    return used;
}

std::string Workspace::formatNumber (double v)
{
    char buf[32];
    std::snprintf (buf, sizeof buf, "%.3f", v);
    std::string s = buf;
    while (! s.empty() && s.back() == '0') s.pop_back();
    if (! s.empty() && s.back() == '.') s.pop_back();
    return s;
}

namespace
{
    bool parseNumber (const std::string& s, double& v)
    {
        if (s.empty()) return false;
        try
        {
            size_t used = 0;
            v = std::stod (s, &used);
            return used == s.size() && std::isfinite (v);
        }
        catch (...) { return false; }
    }
}

std::string Workspace::nextNumber (const Cue* after) const
{
    double base = 0.0;
    bool haveBase = false;
    // letzte numerische Cue-Nummer an oder vor „after“ in Anzeigereihenfolge suchen
    if (after != nullptr)
    {
        std::vector<const Cue*> order;
        forEach ([&] (Cue& c) { order.push_back (&c); });
        auto it = std::find (order.begin(), order.end(), after);
        for (; it != order.end() && ! haveBase; )
        {
            if (parseNumber ((*it)->number, base)) haveBase = true;
            if (it == order.begin()) break;
            --it;
        }
    }
    if (! haveBase)
    {
        double maxV = 0.0;
        forEach ([&] (Cue& c) { double v; if (parseNumber (c.number, v)) maxV = std::max (maxV, v); });
        return formatNumber (std::floor (maxV) + 1.0);
    }

    const double whole = std::floor (base) + 1.0;
    if (! isNumberUsed (formatNumber (whole)))
        return formatNumber (whole);
    for (double step : { 0.1, 0.01, 0.001 })
        for (int k = 1; k < 10; ++k)
        {
            const double cand = base + step * k;
            if (cand >= whole) break;
            const auto s = formatNumber (cand);
            if (s != formatNumber (base) && ! isNumberUsed (s))
                return s;
        }
    double maxV = 0.0;
    forEach ([&] (Cue& c) { double v; if (parseNumber (c.number, v)) maxV = std::max (maxV, v); });
    return formatNumber (std::floor (maxV) + 1.0);
}

const AudioPatch* Workspace::findPatch (const std::string& id) const
{
    for (auto& p : settings.patches)
        if (p.id == id) return &p;
    return nullptr;
}

const VideoStage* Workspace::findStage (const std::string& id) const
{
    for (auto& s : settings.stages)
        if (s.id == id) return &s;
    return nullptr;
}

std::string Workspace::resolvePath (const std::string& stored) const
{
    if (stored.empty()) return stored;
    fs::path p = toPath (stored);
    // „/pfad“ hat unter Windows keinen Laufwerksbuchstaben, ist aber trotzdem nicht relativ zum Workspace
    if (p.is_absolute() || p.has_root_directory() || filePath.empty())
        return stored;
    fs::path base = toPath (filePath).parent_path();
    return fromU8 ((base / p).lexically_normal().u8string());
}

std::string Workspace::storePath (const std::string& absolute) const
{
    if (absolute.empty() || filePath.empty()) return absolute;
    fs::path p = toPath (absolute);
    fs::path base = toPath (filePath).parent_path();
    if (! p.is_absolute()) return absolute;
    auto rel = p.lexically_relative (base);
    if (rel.empty() || rel.native().empty()) return absolute;
    const auto relStr = fromU8 (rel.generic_u8string());
    if (relStr.rfind ("..", 0) == 0) return fromU8 (p.generic_u8string()); // außerhalb des Ordners: absolut
    return relStr;
}

std::string Workspace::toJson (bool pretty) const
{
    PathFn store = [this] (const std::string& s) { return storePath (s); };
    json patches = json::array();
    for (auto& p : settings.patches)
    {
        json routes = json::array();
        for (auto& r : p.routes) routes.push_back ({ r.cueOutput, r.deviceOutput, num (r.db) });
        patches.push_back ({ { "id", p.id }, { "name", p.name }, { "cueOutputs", p.cueOutputs },
                             { "routes", routes }, { "outputNames", p.outputNames }, { "master", num (p.masterDb) } });
    }
    json stages = json::array();
    for (auto& s : settings.stages)
    {
        json outs = json::array();
        for (auto& o : s.outputs)
            outs.push_back ({ { "display", o.displayIndex }, { "fullscreen", o.fullscreen },
                              { "rect", { o.x, o.y, o.width, o.height } } });
        stages.push_back ({ { "id", s.id }, { "name", s.name }, { "width", s.width }, { "height", s.height }, { "outputs", outs } });
    }
    json lj = json::array();
    for (auto& l : lists) lj.push_back (cueToJson (*l, store));

    json root = {
        { "format", kFormat }, { "version", kFormatVersion },
        { "settings", { { "patches", patches }, { "stages", stages }, { "auditionPatch", settings.auditionPatch },
                        { "panicDuration", settings.panicDuration }, { "defaultFade", settings.defaultFadeDuration },
                        { "minimumGoInterval", settings.minimumGoInterval },
                        { "audioDeviceType", settings.audioDeviceType }, { "audioDeviceName", settings.audioDeviceName },
                        { "sampleRate", settings.sampleRate }, { "bufferSize", settings.bufferSize },
                        { "deviceOutputs", settings.deviceOutputs } } },
        { "lists", lj }
    };
    return root.dump (pretty ? 2 : -1);
}

bool Workspace::fromJson (const std::string& text, std::string& error)
{
    json root;
    try { root = json::parse (text); }
    catch (const std::exception& e) { error = std::string ("Die Datei ist beschädigt: ") + e.what(); return false; }

    if (! root.is_object() || root.value ("format", "") != kFormat)
    {
        error = "Das ist keine AVC-Studio-Workspace-Datei.";
        return false;
    }
    if (root.value ("version", 0) > kFormatVersion)
    {
        error = "Die Datei stammt aus einer neueren Version von AVC Studio.";
        return false;
    }

    WorkspaceSettings s;
    const json& sj = root.value ("settings", json::object());
    for (auto& pj : sj.value ("patches", json::array()))
    {
        AudioPatch p;
        p.id = get<std::string> (pj, "id", makeId());
        p.name = get<std::string> (pj, "name", "Patch");
        p.cueOutputs = std::clamp (get (pj, "cueOutputs", 2), 1, 128);
        for (auto& r : pj.value ("routes", json::array()))
            if (r.is_array() && r.size() == 3)
                p.routes.push_back ({ r[0].get<int>(), r[1].get<int>(), levelValue (r[2]) });
        p.outputNames = get (pj, "outputNames", std::vector<std::string> {});
        p.masterDb = pj.contains ("master") ? levelValue (pj["master"]) : 0.0;
        s.patches.push_back (p);
    }
    for (auto& stj : sj.value ("stages", json::array()))
    {
        VideoStage st;
        st.id = get<std::string> (stj, "id", makeId());
        st.name = get<std::string> (stj, "name", "Stage");
        st.width = std::clamp (get (stj, "width", 1920), 16, 16384);
        st.height = std::clamp (get (stj, "height", 1080), 16, 16384);
        st.outputs.clear();
        for (auto& oj : stj.value ("outputs", json::array()))
        {
            StageOutput o;
            o.displayIndex = get (oj, "display", 1);
            o.fullscreen = get (oj, "fullscreen", true);
            auto r = get (oj, "rect", std::vector<int> {});
            if (r.size() == 4) { o.x = r[0]; o.y = r[1]; o.width = r[2]; o.height = r[3]; }
            st.outputs.push_back (o);
        }
        s.stages.push_back (st);
    }
    s.auditionPatch = get<std::string> (sj, "auditionPatch", "");
    s.panicDuration = std::clamp (getNum (sj, "panicDuration", 1.0), 0.0, 60.0);
    s.defaultFadeDuration = std::max (0.0, getNum (sj, "defaultFade", 5.0));
    s.minimumGoInterval = std::max (0.0, getNum (sj, "minimumGoInterval", 0.0));
    s.audioDeviceType = get<std::string> (sj, "audioDeviceType", "");
    s.audioDeviceName = get<std::string> (sj, "audioDeviceName", "");
    s.sampleRate = getNum (sj, "sampleRate", 48000.0);
    s.bufferSize = get (sj, "bufferSize", 256);
    s.deviceOutputs = std::clamp (get (sj, "deviceOutputs", 2), 1, 256);

    PathFn resolve = [this] (const std::string& p) { return resolvePath (p); };
    std::vector<std::unique_ptr<Cue>> newLists;
    for (auto& lj : root.value ("lists", json::array()))
    {
        auto l = cueFromJson (lj, resolve, false);
        if (l->type != CueType::CueList && l->type != CueType::CueCart)
            continue;
        newLists.push_back (std::move (l));
    }
    if (newLists.empty())
        newLists.push_back (makeCue (CueType::CueList));

    lists = std::move (newLists);
    settings = std::move (s);
    return true;
}

std::string Workspace::cuesToJson (const std::vector<const Cue*>& cues) const
{
    PathFn same = [] (const std::string& p) { return p; };
    json arr = json::array();
    for (auto* c : cues) arr.push_back (cueToJson (*c, same));
    return json ({ { "format", "avc-studio-cues" }, { "cues", arr } }).dump();
}

std::vector<std::unique_ptr<Cue>> Workspace::cuesFromJson (const std::string& text, bool newIds) const
{
    std::vector<std::unique_ptr<Cue>> out;
    json root;
    try { root = json::parse (text); } catch (...) { return out; }
    if (! root.is_object() || root.value ("format", "") != "avc-studio-cues") return out;
    PathFn same = [] (const std::string& p) { return p; };
    for (auto& cj : root.value ("cues", json::array()))
        out.push_back (cueFromJson (cj, same, newIds));
    return out;
}

bool Workspace::save (const std::string& path, std::string& error)
{
    const std::string oldPath = filePath;
    filePath = path;
    const std::string text = toJson (true);

    // erst in eine temporäre Datei schreiben, dann ersetzen – eine abgebrochene Speicherung zerstört nie die alte Datei
    const fs::path target = toPath (path);
    const fs::path tmp = toPath (path + ".tmp");
    {
        std::ofstream out (tmp, std::ios::binary | std::ios::trunc);
        if (! out)
        {
            error = "Datei kann nicht geschrieben werden: " + path;
            filePath = oldPath;
            return false;
        }
        out << text;
        out.flush();
        if (! out)
        {
            error = "Schreiben fehlgeschlagen (Datenträger voll?): " + path;
            filePath = oldPath;
            return false;
        }
    }
    std::error_code ec;
    if (fs::exists (target, ec))
        fs::copy_file (target, toPath (path + ".bak"), fs::copy_options::overwrite_existing, ec);
    fs::rename (tmp, target, ec);
    if (ec)
    {
        error = "Datei kann nicht ersetzt werden: " + ec.message();
        filePath = oldPath;
        return false;
    }
    return true;
}

bool Workspace::load (const std::string& path, std::string& error)
{
    std::ifstream in (toPath (path), std::ios::binary);
    if (! in)
    {
        error = "Datei kann nicht geöffnet werden: " + path;
        return false;
    }
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string oldPath = filePath;
    filePath = path;
    if (! fromJson (ss.str(), error))
    {
        filePath = oldPath;
        return false;
    }
    return true;
}
} // namespace avc
