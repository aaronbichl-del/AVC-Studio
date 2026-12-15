// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Workspace.h"

#include "ObjectAudio.h"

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
            case ParamId::Kind::ObjectX: return "objectX";
            case ParamId::Kind::ObjectY: return "objectY";
            case ParamId::Kind::EffectParam: return "effect";
        }
        return "main";
    }

    bool paramKindFrom (const std::string& s, ParamId::Kind& k)
    {
        for (int i = 0; i <= (int) ParamId::Kind::EffectParam; ++i)
            if (s == paramKindName ((ParamId::Kind) i)) { k = (ParamId::Kind) i; return true; }
        return false;
    }

    json timingToJson (const MediaTiming& t)
    {
        json j = { { "fileDuration", t.fileDuration }, { "start", t.startTime }, { "end", t.endTime },
                   { "playCount", t.playCount }, { "sliceMarkers", t.sliceMarkers }, { "sliceCounts", t.sliceCounts },
                   { "rate", t.rate } };
        if (t.loopCrossfade > 0.0) j["loopCrossfade"] = t.loopCrossfade;
        if (t.bpm > 0.0) { j["bpm"] = t.bpm; j["beatsPerBar"] = t.beatsPerBar; j["firstBar"] = t.firstBar; }
        return j;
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
        t.loopCrossfade = std::clamp (getNum (j, "loopCrossfade", 0.0), 0.0, 60.0);
        t.bpm = std::clamp (getNum (j, "bpm", 0.0), 0.0, 400.0);
        t.beatsPerBar = std::clamp (get (j, "beatsPerBar", 4), 1, 16);
        t.firstBar = std::max (0.0, getNum (j, "firstBar", 0.0));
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

    json valueFadeToJson (const ValueFade& f)
    {
        json j = { { "from", f.from }, { "to", f.to }, { "duration", f.duration }, { "curve", enumName (f.curve) }, { "rate", f.rate } };
        if (f.curve == FadeCurve::Parametric) j["shape"] = f.curveShape;
        return j;
    }
    ValueFade valueFadeFromJson (const json& j)
    {
        ValueFade f;
        if (! j.is_object()) return f;
        f.enabled = true;
        f.from = getNum (j, "from", 0.0);
        f.to = getNum (j, "to", 1.0);
        f.duration = std::max (0.0, getNum (j, "duration", 5.0));
        f.curve = getEnum (j, "curve", FadeCurve::Linear);
        f.curveShape = std::clamp (getNum (j, "shape", 0.0), -1.0, 1.0);
        f.rate = std::clamp (getNum (j, "rate", 30.0), 1.0, 1000.0);
        return f;
    }

    json effectsToJson (const std::vector<EffectSlot>& fx)
    {
        json a = json::array();
        for (auto& e : fx) a.push_back ({ { "plugin", e.plugin }, { "name", e.name }, { "state", e.state }, { "bypass", e.bypass } });
        return a;
    }

    std::vector<EffectSlot> effectsFromJson (const json& a)
    {
        std::vector<EffectSlot> out;
        if (! a.is_array()) return out;
        for (auto& e : a)
            if (e.is_object())
                out.push_back ({ get<std::string> (e, "plugin", ""), get<std::string> (e, "name", ""), get<std::string> (e, "state", ""), get (e, "bypass", false) });
        return out;
    }

    json cueToJson (const Cue& c, const PathFn& storePath)
    {
        json j = {
            { "id", c.id }, { "type", enumName (c.type) }, { "number", c.number }, { "name", c.name },
            { "notes", c.notes }, { "flagged", c.flagged }, { "armed", c.armed },
            { "preWait", c.preWait }, { "postWait", c.postWait },
            { "continue", enumName (c.continueMode) }, { "secondTrigger", enumName (c.secondTrigger) }
        };
        if (! c.announce.empty()) j["announce"] = c.announce;
        if (std::any_of (c.memos.begin(), c.memos.end(), [] (const std::string& m) { return ! m.empty(); }))
            j["memos"] = c.memos;
        if (c.color.isSet()) j["color"] = colorToJson (c.color);
        if (! c.hotkey.empty()) j["hotkey"] = c.hotkey;
        if (! c.oscTrigger.empty()) j["oscTrigger"] = c.oscTrigger;
        if (! c.midiTrigger.empty()) j["midiTrigger"] = c.midiTrigger;
        if (c.timecodeTrigger >= 0.0) j["timecodeTrigger"] = c.timecodeTrigger;
        if (c.wallClockTrigger >= 0.0) { j["wallClock"] = c.wallClockTrigger; j["wallClockDays"] = c.wallClockDays; }
        if (c.fadeInTime > 0.0) j["fadeIn"] = c.fadeInTime;
        if (c.fadeOutTime > 0.0) j["fadeOut"] = c.fadeOutTime;
        if (! c.target.empty()) j["target"] = c.target;
        if (! c.markers.empty())
        {
            json m = json::array();
            for (auto& x : c.markers) m.push_back ({ x.time, x.target });
            j["markers"] = m;
        }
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
                if (! a.effects.empty()) j["audio"]["effects"] = effectsToJson (a.effects);
                if (a.objectAudio || ! a.objects.empty())
                {
                    json objs = json::array();
                    for (auto& o : a.objects) objs.push_back ({ { "name", o.name }, { "x", o.x }, { "y", o.y }, { "channels", o.channels } });
                    j["audio"]["objectAudio"] = a.objectAudio;
                    j["audio"]["objects"] = objs;
                    j["audio"]["spread"] = a.objectSpread;
                }
                break;
            }
            case CueType::Video:
            case CueType::Camera:
            {
                const auto& v = c.video;
                if (c.type == CueType::Camera) j["camera"] = { { "device", c.camera.device } };
                json outs = json::array();
                for (double d : v.outputDb) outs.push_back (num (d));
                j["video"] = { { "file", storePath (v.file) }, { "stage", v.stage }, { "patch", v.patch },
                               { "timing", timingToJson (v.timing) }, { "geometry", geometryToJson (v.geometry) },
                               { "opacity", v.opacity }, { "layer", v.layer }, { "blend", enumName (v.blend) },
                               { "effects", { { "brightness", v.effects.brightness }, { "contrast", v.effects.contrast },
                                              { "saturation", v.effects.saturation }, { "gamma", v.effects.gamma },
                                              { "invert", v.effects.invert }, { "tint", colorToJson (v.effects.tint) },
                                              { "blur", v.effects.blur }, { "mosaic", v.effects.mosaic }, { "vignette", v.effects.vignette },
                                              { "chromaKey", v.effects.chromaKey }, { "keyColor", colorToJson (v.effects.keyColor) },
                                              { "keyTolerance", v.effects.keyTolerance }, { "keySoftness", v.effects.keySoftness } } },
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
            case CueType::MidiFile:
                j["midiFile"] = { { "file", storePath (c.midiFile.file) }, { "rate", c.midiFile.rate }, { "playCount", c.midiFile.playCount },
                                  { "duration", c.midiFile.fileDuration } };
                break;
            case CueType::Fade:
            {
                json targets = json::array();
                for (auto& t : c.fade.targets)
                    targets.push_back ({ { "param", paramKindName (t.param.kind) }, { "a", t.param.a }, { "b", t.param.b }, { "value", num (t.value) } });
                j["fade"] = { { "duration", c.fade.duration }, { "curve", enumName (c.fade.curve) },
                              { "relative", c.fade.relative }, { "stopTarget", c.fade.stopTargetWhenDone }, { "targets", targets } };
                if (c.fade.curve == FadeCurve::Parametric) j["fade"]["shape"] = c.fade.curveShape;
                if (c.fade.curve == FadeCurve::Custom) j["fade"]["custom"] = c.fade.customCurve;
                if (c.fade.usePath || ! c.fade.path.empty())
                    j["fade"]["path"] = { { "on", c.fade.usePath }, { "x", { paramKindName (c.fade.pathX.kind), c.fade.pathX.a } },
                                          { "y", { paramKindName (c.fade.pathY.kind), c.fade.pathY.a } }, { "points", c.fade.path } };
                break;
            }
            case CueType::Group:
                j["group"] = { { "mode", enumName (c.group.mode) }, { "shuffle", c.group.shuffle }, { "loop", c.group.loop },
                               { "crossfade", c.group.crossfade }, { "crossfadeCurve", enumName (c.group.crossfadeCurve) } };
                if (c.group.keepPlayhead) j["group"]["keepPlayhead"] = true;
                break;
            case CueType::CueCart:
                j["grid"] = { c.cart.columns, c.cart.rows };
                break;
            case CueType::Mic:
            {
                json xp = json::array();
                for (auto& p : c.mic.crosspoints) xp.push_back ({ p.input, p.output, num (p.db) });
                json outs = json::array();
                for (double d : c.mic.outputDb) outs.push_back (num (d));
                j["mic"] = { { "patch", c.mic.patch }, { "inputs", c.mic.inputs }, { "main", num (c.mic.mainDb) },
                             { "outputs", outs }, { "crosspoints", xp }, { "duration", num (c.mic.duration) } };
                break;
            }
            case CueType::Light:
            {
                json lv = json::array();
                for (auto& l : c.light.levels) lv.push_back ({ l.fixture, l.param, l.value });
                j["light"] = { { "levels", lv }, { "fadeTime", c.light.fadeTime }, { "curve", enumName (c.light.curve) }, { "command", c.light.command } };
                break;
            }
            case CueType::Network:
                j["network"] = { { "patch", c.network.patch }, { "message", c.network.message } };
                if (c.network.fade.enabled) j["network"]["fade"] = valueFadeToJson (c.network.fade);
                break;
            case CueType::Midi:
                j["midi"] = { { "kind", enumName (c.midi.kind) }, { "channel", c.midi.channel }, { "data1", c.midi.data1 }, { "data2", c.midi.data2 },
                              { "mscDevice", c.midi.mscDevice }, { "mscFormat", c.midi.mscCommandFormat }, { "mscCommand", c.midi.mscCommand },
                              { "mscCue", c.midi.mscCue }, { "mscList", c.midi.mscList }, { "sysex", c.midi.sysex } };
                if (c.midi.fade.enabled) j["midi"]["fade"] = valueFadeToJson (c.midi.fade);
                break;
            case CueType::Timecode:
                j["timecode"] = { { "format", enumName (c.timecode.format) }, { "start", c.timecode.startTime }, { "duration", num (c.timecode.duration) },
                                  { "output", enumName (c.timecode.output) }, { "patch", c.timecode.patch }, { "channel", c.timecode.channel },
                                  { "levelDb", c.timecode.levelDb } };
                break;
            case CueType::Script:
                j["script"] = c.script.code;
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
        c->announce = get<std::string> (j, "announce", "");
        if (auto mj = j.find ("memos"); mj != j.end() && mj->is_array())
            for (auto& m : *mj)
                c->memos.push_back (m.is_string() ? m.get<std::string>() : std::string());
        c->flagged = get (j, "flagged", false);
        c->armed = get (j, "armed", true);
        c->preWait = std::max (0.0, getNum (j, "preWait", 0.0));
        c->postWait = std::max (0.0, getNum (j, "postWait", 0.0));
        c->continueMode = getEnum (j, "continue", ContinueMode::None);
        c->secondTrigger = getEnum (j, "secondTrigger", SecondTrigger::DoNothing);
        if (j.contains ("color")) c->color = colorFromJson (j["color"], {});
        c->hotkey = get<std::string> (j, "hotkey", "");
        c->target = get<std::string> (j, "target", "");
        if (auto it = j.find ("markers"); it != j.end() && it->is_array())
            for (auto& m : *it)
                if (m.is_array() && m.size() == 2 && m[0].is_number() && m[1].is_string())
                    c->markers.push_back ({ m[0].get<double>(), m[1].get<std::string>() });
        c->oscTrigger = get<std::string> (j, "oscTrigger", "");
        c->midiTrigger = get<std::string> (j, "midiTrigger", "");
        c->timecodeTrigger = getNum (j, "timecodeTrigger", -1.0);
        c->wallClockTrigger = std::min (getNum (j, "wallClock", -1.0), 86399.0);
        c->wallClockDays = std::clamp ((int) getNum (j, "wallClockDays", 127.0), 0, 127);
        c->fadeInTime = std::max (0.0, getNum (j, "fadeIn", 0.0));
        c->fadeOutTime = std::max (0.0, getNum (j, "fadeOut", 0.0));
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
            if (o.contains ("effects")) a.effects = effectsFromJson (o["effects"]);
            a.objectAudio = get (o, "objectAudio", false);
            a.objectSpread = std::clamp (getNum (o, "spread", 0.0), 0.0, 1.0);
            for (auto& oj : o.value ("objects", json::array()))
            {
                if (! oj.is_object() || (int) a.objects.size() >= kMaxAudioObjects) continue;
                AudioObject ob;
                ob.name = get<std::string> (oj, "name", "");
                ob.x = std::clamp (getNum (oj, "x", 0.0), -1.0, 1.0);
                ob.y = std::clamp (getNum (oj, "y", 0.0), -1.0, 1.0);
                ob.channels = get (oj, "channels", std::vector<int> {});
                a.objects.push_back (ob);
            }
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
            if (auto fx = o.find ("effects"); fx != o.end() && fx->is_object())
            {
                v.effects.brightness = std::clamp (getNum (*fx, "brightness", 0.0), -1.0, 1.0);
                v.effects.contrast = std::clamp (getNum (*fx, "contrast", 1.0), 0.0, 2.0);
                v.effects.saturation = std::clamp (getNum (*fx, "saturation", 1.0), 0.0, 2.0);
                v.effects.gamma = std::clamp (getNum (*fx, "gamma", 1.0), 0.2, 5.0);
                v.effects.invert = get (*fx, "invert", false);
                v.effects.tint = colorFromJson (fx->value ("tint", json()), v.effects.tint);
                v.effects.blur = std::clamp (getNum (*fx, "blur", 0.0), 0.0, 1.0);
                v.effects.mosaic = std::clamp (getNum (*fx, "mosaic", 0.0), 0.0, 1.0);
                v.effects.vignette = std::clamp (getNum (*fx, "vignette", 0.0), 0.0, 1.0);
                v.effects.chromaKey = get (*fx, "chromaKey", false);
                v.effects.keyColor = colorFromJson (fx->value ("keyColor", json()), v.effects.keyColor);
                v.effects.keyTolerance = std::clamp (getNum (*fx, "keyTolerance", 0.3), 0.0, 1.0);
                v.effects.keySoftness = std::clamp (getNum (*fx, "keySoftness", 0.1), 0.0, 1.0);
            }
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
            f.curveShape = std::clamp (getNum (o, "shape", 0.0), -1.0, 1.0);
            f.customCurve.clear();
            for (auto& v : o.value ("custom", json::array()))
                if (v.is_number() && f.customCurve.size() < 1024) f.customCurve.push_back (std::clamp (v.get<double>(), 0.0, 1.0));
            if (auto pj = o.find ("path"); pj != o.end() && pj->is_object())
            {
                f.usePath = get (*pj, "on", false);
                auto axis = [&] (const char* key, ParamId& p)
                {
                    if (auto a = pj->find (key); a != pj->end() && a->is_array() && a->size() == 2 && (*a)[0].is_string() && (*a)[1].is_number_integer())
                        if (paramKindFrom ((*a)[0].get<std::string>(), p.kind)) p.a = (*a)[1].get<int>();
                };
                axis ("x", f.pathX);
                axis ("y", f.pathY);
                for (auto& pt : pj->value ("points", json::array()))
                    if (pt.is_array() && pt.size() == 2 && pt[0].is_number() && pt[1].is_number() && f.path.size() < 256)
                        f.path.push_back ({ pt[0].get<double>(), pt[1].get<double>() });
            }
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
            g.keepPlayhead = get (o, "keepPlayhead", false);
        }
        if (auto it = j.find ("grid"); it != j.end() && it->is_array() && it->size() == 2)
        {
            c->cart.columns = std::clamp ((*it)[0].get<int>(), 1, 16);
            c->cart.rows = std::clamp ((*it)[1].get<int>(), 1, 16);
        }
        if (auto it = j.find ("mic"); it != j.end() && it->is_object())
        {
            auto& m = c->mic; const json& o = *it;
            m.patch = get<std::string> (o, "patch", "");
            m.inputs = get (o, "inputs", std::vector<int> { 0 });
            m.mainDb = o.contains ("main") ? levelValue (o["main"]) : 0.0;
            m.outputDb = levelList (o.value ("outputs", json::array()));
            for (auto& p : o.value ("crosspoints", json::array()))
                if (p.is_array() && p.size() == 3)
                    m.crosspoints.push_back ({ p[0].get<int>(), p[1].get<int>(), levelValue (p[2]) });
            m.duration = getNum (o, "duration", kInfinite);
        }
        if (auto it = j.find ("light"); it != j.end() && it->is_object())
        {
            auto& l = c->light; const json& o = *it;
            for (auto& lv : o.value ("levels", json::array()))
                if (lv.is_array() && lv.size() == 3)
                    l.levels.push_back ({ lv[0].get<std::string>(), lv[1].get<std::string>(), lv[2].get<double>() });
            l.fadeTime = std::max (0.0, getNum (o, "fadeTime", 3.0));
            l.curve = getEnum (o, "curve", FadeCurve::Linear);
            l.command = get<std::string> (o, "command", "");
        }
        if (auto it = j.find ("network"); it != j.end() && it->is_object())
        {
            c->network.patch = get<std::string> (*it, "patch", "");
            c->network.message = get<std::string> (*it, "message", "");
            if (it->contains ("fade")) c->network.fade = valueFadeFromJson ((*it)["fade"]);
        }
        if (auto it = j.find ("midi"); it != j.end() && it->is_object())
        {
            auto& m = c->midi; const json& o = *it;
            m.kind = getEnum (o, "kind", MidiKind::NoteOn);
            m.channel = std::clamp (get (o, "channel", 1), 1, 16);
            m.data1 = std::clamp (get (o, "data1", 60), 0, 16383);
            m.data2 = std::clamp (get (o, "data2", 127), 0, 16383);
            m.mscDevice = std::clamp (get (o, "mscDevice", 0), 0, 127);
            m.mscCommandFormat = std::clamp (get (o, "mscFormat", 1), 0, 127);
            m.mscCommand = std::clamp (get (o, "mscCommand", 1), 0, 127);
            m.mscCue = get<std::string> (o, "mscCue", "");
            m.mscList = get<std::string> (o, "mscList", "");
            if (o.contains ("fade")) m.fade = valueFadeFromJson (o["fade"]);
            m.sysex = get<std::string> (o, "sysex", "");
        }
        if (auto it = j.find ("timecode"); it != j.end() && it->is_object())
        {
            c->timecode.format = getEnum (*it, "format", TimecodeFormat::Fps25);
            c->timecode.startTime = std::max (0.0, getNum (*it, "start", 3600.0));
            c->timecode.duration = getNum (*it, "duration", kInfinite);
            c->timecode.output = getEnum (*it, "output", TimecodeOutput::Mtc);
            c->timecode.patch = get<std::string> (*it, "patch", "");
            c->timecode.channel = std::clamp ((int) getNum (*it, "channel", 0.0), 0, 63);
            c->timecode.levelDb = getNum (*it, "levelDb", -10.0);
        }
        if (auto it = j.find ("midiFile"); it != j.end() && it->is_object())
        {
            c->midiFile.file = resolve (get<std::string> (*it, "file", ""));
            c->midiFile.rate = std::clamp (getNum (*it, "rate", 1.0), 0.03, 33.0);
            c->midiFile.playCount = std::max (-1, (int) getNum (*it, "playCount", 1.0));
            c->midiFile.fileDuration = std::max (0.0, getNum (*it, "duration", 0.0));
        }
        if (auto it = j.find ("camera"); it != j.end() && it->is_object())
            c->camera.device = get<std::string> (*it, "device", "");
        if (j.contains ("script") && j["script"].is_string())
            c->script.code = j["script"].get<std::string>();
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
    NetworkPatch n;
    n.name = "Lokal (OSC)";
    settings.networkPatches.push_back (n);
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

const NetworkPatch* Workspace::findNetworkPatch (const std::string& id) const
{
    for (auto& n : settings.networkPatches)
        if (n.id == id) return &n;
    return nullptr;
}

const Fixture* Workspace::findFixture (const std::string& key) const
{
    for (auto& f : settings.light.fixtures)
        if (f.id == key) return &f;
    for (auto& f : settings.light.fixtures)
        if (f.name == key) return &f;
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

std::unique_ptr<Cue> Workspace::makeFromTemplate (CueType type) const
{
    auto it = settings.cueTemplates.find (type);
    if (it != settings.cueTemplates.end())
    {
        auto cues = cuesFromJson (it->second, true);
        if (cues.size() == 1 && cues.front()->type == type)
        {
            auto c = std::move (cues.front());
            c->number.clear();
            c->children.clear();
            c->target.clear();
            c->markers.clear();
            return c;
        }
    }
    return makeCue (type);
}

void Workspace::setTemplate (const Cue& c)
{
    // Kinder, Nummer und Ziel gehören nicht zur Vorlage
    auto copy = c.clone (false);
    copy->children.clear();
    copy->number.clear();
    copy->target.clear();
    copy->markers.clear();
    settings.cueTemplates[c.type] = cuesToJson ({ copy.get() });
}

std::string Workspace::hashPasscode (const std::string& code)
{
    // FNV-1a (64 Bit) mit festem Salz – ein Bedienschutz, keine Verschlüsselung
    std::uint64_t h = 1469598103934665603ull;
    for (char ch : std::string ("avc-studio:") + code)
    {
        h ^= (std::uint8_t) ch;
        h *= 1099511628211ull;
    }
    char buf[17];
    std::snprintf (buf, sizeof buf, "%016llx", (unsigned long long) h);
    return buf;
}

bool Workspace::checkPasscode (const std::string& code) const
{
    return ! settings.lock.isLocked() || hashPasscode (code) == settings.lock.passcodeHash;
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
        if (! p.speakers.empty())
        {
            json spk = json::array();
            for (auto& sp : p.speakers) spk.push_back ({ sp.x, sp.y });
            patches.back()["speakers"] = spk;
        }
        if (! p.effects.empty()) patches.back()["effects"] = effectsToJson (p.effects);
        if (! p.device.empty()) patches.back()["device"] = p.device;
    }
    json stages = json::array();
    for (auto& s : settings.stages)
    {
        json outs = json::array();
        for (auto& o : s.outputs)
        {
            json oj = { { "display", o.displayIndex }, { "fullscreen", o.fullscreen }, { "rect", { o.x, o.y, o.width, o.height } } };
            if (o.cornerPin) oj["corners"] = o.corners;
            if (o.blendLeft || o.blendRight || o.blendTop || o.blendBottom)
                oj["blend"] = { { "edges", { o.blendLeft, o.blendRight, o.blendTop, o.blendBottom } }, { "gamma", o.blendGamma } };
            if (! o.mask.empty()) oj["mask"] = store (o.mask);
            outs.push_back (oj);
        }
        stages.push_back ({ { "id", s.id }, { "name", s.name }, { "width", s.width }, { "height", s.height }, { "outputs", outs } });
        if (! s.ndiName.empty()) stages.back()["ndi"] = s.ndiName;
        if (! s.spoutName.empty()) stages.back()["spout"] = s.spoutName;
    }
    json nps = json::array();
    for (auto& n : settings.networkPatches)
        nps.push_back ({ { "id", n.id }, { "name", n.name }, { "host", n.host }, { "port", n.port }, { "osc", n.osc }, { "tcp", n.tcp }, { "enabled", n.enabled },
                        { "avantis", n.avantis }, { "console", n.console }, { "midiChannel", n.midiChannel } });
    json fixtures = json::array();
    for (auto& f : settings.light.fixtures)
    {
        fixtures.push_back ({ { "id", f.id }, { "name", f.name }, { "universe", f.universe }, { "address", f.address }, { "channels", f.channels } });
        if (! f.type.empty()) fixtures.back()["type"] = f.type;
    }
    json lgroups = json::array(), ldefs = json::array();
    for (auto& g : settings.light.groups) lgroups.push_back ({ { "name", g.name }, { "members", g.members } });
    for (auto& d : settings.light.definitions) ldefs.push_back ({ { "name", d.name }, { "channels", d.channels } });
    const auto& ctl = settings.control;
    json lj = json::array();
    for (auto& l : lists) lj.push_back (cueToJson (*l, store));
    json templates = json::object();
    for (auto& [type, text] : settings.cueTemplates)
    {
        json t = json::parse (text, nullptr, false);
        if (! t.is_discarded()) templates[enumName (type)] = t;
    }

    json root = {
        { "format", kFormat }, { "version", kFormatVersion },
        { "settings", { { "patches", patches }, { "stages", stages }, { "auditionPatch", settings.auditionPatch }, { "talkbackPatch", settings.talkbackPatch },
                        { "panicDuration", settings.panicDuration }, { "defaultFade", settings.defaultFadeDuration },
                        { "minimumGoInterval", settings.minimumGoInterval },
                        { "audioDeviceType", settings.audioDeviceType }, { "audioDeviceName", settings.audioDeviceName },
                        { "sampleRate", settings.sampleRate }, { "bufferSize", settings.bufferSize },
                        { "deviceOutputs", settings.deviceOutputs }, { "deviceInputs", settings.deviceInputs },
                        { "networkPatches", nps }, { "masterEffects", effectsToJson (settings.masterEffects) },
                        { "templates", templates }, { "startSimple", settings.startSimple },
                        { "columns", { { "target", settings.columns.target }, { "preWait", settings.columns.preWait }, { "action", settings.columns.action },
                                       { "postWait", settings.columns.postWait }, { "notes", settings.columns.notes } } },
                        { "lock", { { "passcode", settings.lock.passcodeHash }, { "protectSettings", settings.lock.protectSettings } } },
                        { "light", { { "artnet", settings.light.artnet }, { "sacn", settings.light.sacn },
                                     { "artnetHost", settings.light.artnetHost }, { "fixtures", fixtures },
                                     { "groups", lgroups }, { "definitions", ldefs } } },
                        { "control", { { "osc", ctl.oscEnabled }, { "oscPort", ctl.oscPort }, { "midiInput", ctl.midiInput },
                                       { "midiOutput", ctl.midiOutput }, { "mscReceive", ctl.mscReceive }, { "mscDevice", ctl.mscDeviceId },
                                       { "timecode", ctl.timecodeEnabled }, { "timecodeChase", ctl.timecodeChase }, { "timecodeFreewheel", ctl.timecodeFreewheel }, { "ltcInput", ctl.ltcInput },
                                       { "ltcFormat", enumName (ctl.ltcFormat) }, { "mscBroadcast", ctl.mscBroadcast },
                                       { "mscBroadcastDevice", ctl.mscBroadcastDevice }, { "mscBroadcastFormat", ctl.mscBroadcastFormat },
                                       { "remote", ctl.remoteEnabled }, { "remotePort", ctl.remotePort }, { "remotePin", ctl.remotePin }, { "accessCodes", accessCodesText (ctl.accessCodes) },
                                       { "backup", ctl.backupEnabled }, { "backupHost", ctl.backupHost }, { "backupPort", ctl.backupPort },
                                       { "backupSync", ctl.backupSync }, { "backupReceive", ctl.backupReceive },
                                       { "backupTakeover", ctl.backupTakeover }, { "backupTimeout", ctl.backupTimeout } } } } },
        { "lists", lj }
    };
    if (! settings.memoColumns.empty())
        root["settings"]["memoColumns"] = settings.memoColumns;
    if (settings.scheduleWarnMinutes != 5)
        root["settings"]["scheduleWarnMinutes"] = settings.scheduleWarnMinutes;
    if (! settings.schedule.empty())
    {
        json sch = json::array();
        for (auto& e : settings.schedule)
        {
            json ej = { { "id", e.id }, { "name", e.name }, { "enabled", e.enabled }, { "time", e.time },
                        { "rule", e.rule == ScheduleEntry::Rule::Weekly ? "weekly" : "dates" }, { "cue", e.cue } };
            if (! e.macro.empty()) ej["macro"] = e.macro;
            if (! e.dayMacros.empty())
            {
                json dm = json::object();
                for (auto& [d, id] : e.dayMacros) dm[std::to_string (d)] = id;
                ej["dayMacros"] = dm;
            }
            if (e.rule == ScheduleEntry::Rule::Dates)
                ej["dates"] = std::vector<int> (e.dates.begin(), e.dates.end());
            else
            {
                ej["weekdays"] = e.weekdays;
                ej["from"] = e.from;
                ej["to"] = e.to;
                ej["exceptions"] = std::vector<int> (e.exceptions.begin(), e.exceptions.end());
            }
            sch.push_back (ej);
        }
        root["settings"]["schedule"] = sch;
    }
    if (! settings.macros.empty())
    {
        json ms = json::array();
        for (auto& m : settings.macros)
        {
            json steps = json::array();
            for (auto& st : m.steps)
            {
                json sj = json::object();
                sj["cue"] = st.cue;
                sj["play"] = st.play;
                steps.push_back (sj);
            }
            json mj = json::object();
            mj["id"] = m.id;
            mj["name"] = m.name;
            mj["steps"] = steps;
            ms.push_back (mj);
        }
        root["settings"]["macros"] = ms;
    }
    if (! rehearsalNotes.empty())
    {
        json notes = json::array();
        for (auto& n : rehearsalNotes)
            notes.push_back ({ { "id", n.id }, { "cue", n.cue }, { "cueLabel", n.cueLabel }, { "time", n.time }, { "text", n.text }, { "done", n.done } });
        root["rehearsalNotes"] = notes;
    }
    // ungültige Zeichen (z. B. aus Dateinamen oder MIDI-Gerätenamen) ersetzen statt abzubrechen
    return root.dump (pretty ? 2 : -1, ' ', false, json::error_handler_t::replace);
}

bool Workspace::fromJson (const std::string& text, std::string& error)
{
    // Ein Feld mit falschem Typ löst in nlohmann::json eine Ausnahme aus. Beschädigte Dateien dürfen nie das Programm beenden;
    // der Arbeitsstand wird erst am Ende von fromJsonImpl ersetzt, bei einer Ausnahme bleibt also alles unverändert.
    try { return fromJsonImpl (text, error); }
    catch (const std::exception& e) { error = std::string ("Die Datei enthält ungültige Werte: ") + e.what(); }
    catch (...) { error = "Die Datei enthält ungültige Werte."; }
    return false;
}

bool Workspace::fromJsonImpl (const std::string& text, std::string& error)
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
        for (auto& sp : pj.value ("speakers", json::array()))
            if (sp.is_array() && sp.size() == 2 && sp[0].is_number() && sp[1].is_number())
                p.speakers.push_back ({ std::clamp (sp[0].get<double>(), -1.0, 1.0), std::clamp (sp[1].get<double>(), -1.0, 1.0) });
        if (pj.contains ("effects")) p.effects = effectsFromJson (pj["effects"]);
        p.device = get<std::string> (pj, "device", "");
        s.patches.push_back (p);
    }
    for (auto& stj : sj.value ("stages", json::array()))
    {
        VideoStage st;
        st.id = get<std::string> (stj, "id", makeId());
        st.name = get<std::string> (stj, "name", "Stage");
        st.width = std::clamp (get (stj, "width", 1920), 16, 16384);
        st.height = std::clamp (get (stj, "height", 1080), 16, 16384);
        st.ndiName = get<std::string> (stj, "ndi", "");
        st.spoutName = get<std::string> (stj, "spout", "");
        st.outputs.clear();
        for (auto& oj : stj.value ("outputs", json::array()))
        {
            StageOutput o;
            o.displayIndex = get (oj, "display", 1);
            o.fullscreen = get (oj, "fullscreen", true);
            auto r = get (oj, "rect", std::vector<int> {});
            if (r.size() == 4) { o.x = r[0]; o.y = r[1]; o.width = r[2]; o.height = r[3]; }
            if (auto cj = oj.value ("corners", json::array()); cj.is_array() && cj.size() == 8)
            {
                o.cornerPin = true;
                for (size_t k = 0; k < 8; ++k) o.corners[k] = cj[k].is_number() ? std::clamp (cj[k].get<double>(), -1.0, 2.0) : o.corners[k];
            }
            if (auto bj = oj.value ("blend", json::object()); bj.is_object())
            {
                auto e = get (bj, "edges", std::vector<int> {});
                if (e.size() == 4)
                {
                    o.blendLeft = std::clamp (e[0], 0, 16384); o.blendRight = std::clamp (e[1], 0, 16384);
                    o.blendTop = std::clamp (e[2], 0, 16384); o.blendBottom = std::clamp (e[3], 0, 16384);
                }
                o.blendGamma = std::clamp (getNum (bj, "gamma", 2.2), 0.5, 4.0);
            }
            if (auto m = get<std::string> (oj, "mask", ""); ! m.empty()) o.mask = resolvePath (m);
            st.outputs.push_back (o);
        }
        s.stages.push_back (st);
    }
    s.auditionPatch = get<std::string> (sj, "auditionPatch", "");
    s.talkbackPatch = get<std::string> (sj, "talkbackPatch", "");
    s.panicDuration = std::clamp (getNum (sj, "panicDuration", 1.0), 0.0, 60.0);
    s.defaultFadeDuration = std::max (0.0, getNum (sj, "defaultFade", 5.0));
    s.minimumGoInterval = std::max (0.0, getNum (sj, "minimumGoInterval", 0.0));
    s.audioDeviceType = get<std::string> (sj, "audioDeviceType", "");
    s.audioDeviceName = get<std::string> (sj, "audioDeviceName", "");
    s.sampleRate = getNum (sj, "sampleRate", 48000.0);
    s.bufferSize = get (sj, "bufferSize", 256);
    s.deviceOutputs = std::clamp (get (sj, "deviceOutputs", 2), 1, 256);
    s.deviceInputs = std::clamp (get (sj, "deviceInputs", 0), 0, 256);
    for (auto& nj : sj.value ("networkPatches", json::array()))
    {
        NetworkPatch n;
        n.id = get<std::string> (nj, "id", makeId());
        n.name = get<std::string> (nj, "name", "Netzwerk");
        n.host = get<std::string> (nj, "host", "127.0.0.1");
        n.port = std::clamp (get (nj, "port", 53000), 1, 65535);
        n.osc = get (nj, "osc", true);
        n.tcp = get (nj, "tcp", false);
        n.enabled = get (nj, "enabled", true);
        n.avantis = get (nj, "avantis", false);
        n.console = std::clamp (get (nj, "console", 0), 0, 6);
        n.midiChannel = std::clamp (get (nj, "midiChannel", 12), 1, 16);
        s.networkPatches.push_back (n);
    }
    if (auto lj2 = sj.value ("light", json::object()); lj2.is_object())
    {
        s.light.artnet = get (lj2, "artnet", true);
        s.light.sacn = get (lj2, "sacn", false);
        s.light.artnetHost = get<std::string> (lj2, "artnetHost", "255.255.255.255");
        for (auto& fj : lj2.value ("fixtures", json::array()))
        {
            Fixture f;
            f.id = get<std::string> (fj, "id", makeId());
            f.name = get<std::string> (fj, "name", "1");
            f.universe = std::clamp (get (fj, "universe", 0), 0, 32767);
            f.address = std::clamp (get (fj, "address", 1), 1, 512);
            f.channels = get (fj, "channels", std::vector<std::string> { "intensity" });
            f.type = get<std::string> (fj, "type", "");
            s.light.fixtures.push_back (f);
        }
        for (auto& gj : lj2.value ("groups", json::array()))
            s.light.groups.push_back ({ get<std::string> (gj, "name", ""), get (gj, "members", std::vector<std::string> {}) });
        for (auto& dj : lj2.value ("definitions", json::array()))
            s.light.definitions.push_back ({ get<std::string> (dj, "name", ""), get (dj, "channels", std::vector<std::string> {}) });
    }
    if (sj.contains ("masterEffects")) s.masterEffects = effectsFromJson (sj["masterEffects"]);
    if (auto tj = sj.value ("templates", json::object()); tj.is_object())
        for (auto& [key, t] : tj.items())
        {
            CueType type;
            if (parseEnum (key, type) && t.is_object()) s.cueTemplates[type] = t.dump();
        }
    s.startSimple = get (sj, "startSimple", false);
    s.memoColumns.clear();
    if (auto mj = sj.find ("memoColumns"); mj != sj.end() && mj->is_array())
        for (auto& m : *mj)
            if (s.memoColumns.size() < kMaxMemoColumns)
                s.memoColumns.push_back (m.is_string() ? m.get<std::string>() : std::string());
    s.scheduleWarnMinutes = 5;
    if (auto wj = sj.find ("scheduleWarnMinutes"); wj != sj.end() && wj->is_number())
        s.scheduleWarnMinutes = std::clamp (wj->get<int>(), 0, 120);
    s.schedule.clear();
    if (auto scj = sj.find ("schedule"); scj != sj.end() && scj->is_array())
        for (auto& ej : *scj)
        {
            if (! ej.is_object()) continue;
            ScheduleEntry e;
            e.id = get<std::string> (ej, "id", makeId());
            e.name = get<std::string> (ej, "name", "");
            e.enabled = get (ej, "enabled", true);
            e.time = std::clamp (getNum (ej, "time", 19.5 * 3600.0), 0.0, 86399.999);
            e.rule = get<std::string> (ej, "rule", "dates") == "weekly" ? ScheduleEntry::Rule::Weekly : ScheduleEntry::Rule::Dates;
            e.cue = get<std::string> (ej, "cue", "");
            e.weekdays = get (ej, "weekdays", 0x7f) & 0x7f;
            e.from = get (ej, "from", 0);
            e.to = get (ej, "to", 0);
            if (e.from != 0 && ! isValidDay (e.from)) e.from = 0;
            if (e.to != 0 && ! isValidDay (e.to)) e.to = 0;
            auto days = [&] (const char* key, std::set<DayKey>& out)
            {
                if (auto dj = ej.find (key); dj != ej.end() && dj->is_array())
                    for (auto& d : *dj)
                        if (d.is_number_integer() && isValidDay (d.get<int>())) out.insert (d.get<int>());
            };
            days ("dates", e.dates);
            days ("exceptions", e.exceptions);
            e.macro = get<std::string> (ej, "macro", "");
            if (auto dm = ej.find ("dayMacros"); dm != ej.end() && dm->is_object())
                for (auto it = dm->begin(); it != dm->end(); ++it)
                {
                    int d = 0;
                    try { d = std::stoi (it.key()); } catch (...) { continue; }
                    if (isValidDay (d) && it.value().is_string()) e.dayMacros[d] = it.value().get<std::string>();
                }
            s.schedule.push_back (std::move (e));
        }
    s.macros.clear();
    if (auto mj = sj.find ("macros"); mj != sj.end() && mj->is_array())
        for (auto& m : *mj)
        {
            if (! m.is_object()) continue;
            Macro macro;
            macro.id = get<std::string> (m, "id", makeId());
            macro.name = get<std::string> (m, "name", "");
            if (auto st = m.find ("steps"); st != m.end() && st->is_array())
                for (auto& x : *st)
                    if (x.is_object() && x.contains ("cue") && x["cue"].is_string())
                        macro.steps.push_back ({ x["cue"].get<std::string>(), get (x, "play", false) });
            s.macros.push_back (std::move (macro));
        }
    if (sj.contains ("columns") && sj["columns"].is_object())
    {
        const auto& cj = sj["columns"];
        s.columns.target = get (cj, "target", true);
        s.columns.preWait = get (cj, "preWait", true);
        s.columns.action = get (cj, "action", true);
        s.columns.postWait = get (cj, "postWait", true);
        s.columns.notes = get (cj, "notes", false);
    }
    if (auto kj = sj.value ("lock", json::object()); kj.is_object())
    {
        s.lock.passcodeHash = get<std::string> (kj, "passcode", "");
        s.lock.protectSettings = get (kj, "protectSettings", true);
    }
    if (auto cj = sj.value ("control", json::object()); cj.is_object())
    {
        s.control.oscEnabled = get (cj, "osc", true);
        s.control.oscPort = std::clamp (get (cj, "oscPort", 53000), 1, 65535);
        s.control.mscBroadcast = get (cj, "mscBroadcast", false);
        s.control.mscBroadcastDevice = std::clamp (get (cj, "mscBroadcastDevice", 0x7F), 0, 0x7F);
        s.control.mscBroadcastFormat = std::clamp (get (cj, "mscBroadcastFormat", 0x10), 0, 0x7F);
        s.control.remoteEnabled = get (cj, "remote", false);
        s.control.remotePort = std::clamp (get (cj, "remotePort", 8080), 1, 65535);
        s.control.remotePin = get<std::string> (cj, "remotePin", "");
        s.control.accessCodes = parseAccessCodes (get<std::string> (cj, "accessCodes", ""));
        s.control.backupEnabled = get (cj, "backup", false);
        s.control.backupHost = get<std::string> (cj, "backupHost", "192.168.1.2");
        s.control.backupPort = std::clamp (get (cj, "backupPort", 53000), 1, 65535);
        s.control.backupSync = get (cj, "backupSync", true);
        s.control.backupReceive = get (cj, "backupReceive", false);
        s.control.backupTakeover = get (cj, "backupTakeover", true);
        s.control.backupTimeout = std::clamp (get (cj, "backupTimeout", 1.5), 0.3, 30.0);
        s.control.midiInput = get<std::string> (cj, "midiInput", "");
        s.control.midiOutput = get<std::string> (cj, "midiOutput", "");
        s.control.mscReceive = get (cj, "mscReceive", true);
        s.control.mscDeviceId = std::clamp (get (cj, "mscDevice", 0), 0, 127);
        s.control.timecodeEnabled = get (cj, "timecode", false);
        s.control.timecodeChase = get (cj, "timecodeChase", false);
        s.control.timecodeFreewheel = get (cj, "timecodeFreewheel", false);
        s.control.ltcInput = std::clamp (get (cj, "ltcInput", -1), -1, 255);
        s.control.ltcFormat = getEnum (cj, "ltcFormat", TimecodeFormat::Fps25);
    }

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
    rehearsalNotes.clear();
    for (auto& nj : root.value ("rehearsalNotes", json::array()))
    {
        RehearsalNote n;
        n.id = get<std::string> (nj, "id", makeId());
        n.cue = get<std::string> (nj, "cue", "");
        n.cueLabel = get<std::string> (nj, "cueLabel", "");
        n.time = get<std::string> (nj, "time", "");
        n.text = get<std::string> (nj, "text", "");
        n.done = get (nj, "done", false);
        rehearsalNotes.push_back (std::move (n));
    }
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
    try
    {
        for (auto& cj : root.value ("cues", json::array()))
            out.push_back (cueFromJson (cj, same, newIds));
    }
    catch (...) { out.clear(); } // beschädigte Zwischenablage: nichts einfügen statt abzustürzen
    return out;
}

bool Workspace::save (const std::string& path, std::string& error)
{
    const std::string oldPath = filePath;
    filePath = path;
    if (writeFile (path, toJson (true), error)) return true;
    filePath = oldPath;
    return false;
}

bool Workspace::writeFile (const std::string& path, const std::string& text, std::string& error)
{
    // erst in eine temporäre Datei schreiben, dann ersetzen – eine abgebrochene Speicherung zerstört nie die alte Datei
    const fs::path target = toPath (path);
    const fs::path tmp = toPath (path + ".tmp");
    {
        std::ofstream out (tmp, std::ios::binary | std::ios::trunc);
        if (! out)
        {
            error = "Datei kann nicht geschrieben werden: " + path;
            return false;
        }
        out << text;
        out.flush();
        if (! out)
        {
            error = "Schreiben fehlgeschlagen (Datenträger voll?): " + path;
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
