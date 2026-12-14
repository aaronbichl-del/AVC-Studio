// SPDX-License-Identifier: AGPL-3.0-or-later
#include "CueTools.h"

#include <algorithm>
#include <cctype>

namespace avc
{
namespace
{
    bool visual (CueType t) { return t == CueType::Video || t == CueType::Camera || t == CueType::Text; }
    bool hasAudioLevels (CueType t) { return t == CueType::Audio || t == CueType::Video; }

    std::string lower (std::string s)
    {
        for (auto& ch : s) ch = (char) std::tolower ((unsigned char) ch);
        return s;
    }
}

bool pasteCueProperties (const Cue& src, Cue& d, unsigned g)
{
    bool changed = false;
    auto set = [&changed] (auto& dst, const auto& v) { changed = true; dst = v; };
    if (g & PropBasics)
    {
        set (d.preWait, src.preWait);
        set (d.postWait, src.postWait);
        set (d.continueMode, src.continueMode);
        set (d.color, src.color);
        set (d.secondTrigger, src.secondTrigger);
    }
    if (g & PropTriggers)
    {
        set (d.hotkey, src.hotkey);
        set (d.midiTrigger, src.midiTrigger);
        set (d.oscTrigger, src.oscTrigger);
        set (d.timecodeTrigger, src.timecodeTrigger);
        set (d.wallClockTrigger, src.wallClockTrigger);
        set (d.wallClockDays, src.wallClockDays);
    }
    if ((g & PropLevels) && hasAudioLevels (src.type) && hasAudioLevels (d.type))
    {
        const bool sa = src.type == CueType::Audio, da = d.type == CueType::Audio;
        set (da ? d.audio.mainDb : d.video.mainDb, sa ? src.audio.mainDb : src.video.mainDb);
        set (da ? d.audio.outputDb : d.video.outputDb, sa ? src.audio.outputDb : src.video.outputDb);
        if (sa && da)
        {
            set (d.audio.crosspoints, src.audio.crosspoints);
            set (d.audio.trimDb, src.audio.trimDb);
            set (d.audio.objectAudio, src.audio.objectAudio);
            set (d.audio.objects, src.audio.objects);
            set (d.audio.objectSpread, src.audio.objectSpread);
        }
    }
    if ((g & PropLevels) && src.type == CueType::Mic && d.type == CueType::Mic)
    {
        set (d.mic.mainDb, src.mic.mainDb);
        set (d.mic.outputDb, src.mic.outputDb);
        set (d.mic.crosspoints, src.mic.crosspoints);
    }
    const bool srcTimed = src.type == CueType::Audio || src.type == CueType::Video;
    const bool dstTimed = d.type == CueType::Audio || d.type == CueType::Video;
    if ((g & PropTiming) && srcTimed && dstTimed)
    {
        const auto& t = src.type == CueType::Audio ? src.audio.timing : src.video.timing;
        auto& dt = d.type == CueType::Audio ? d.audio.timing : d.video.timing;
        // Dateilänge gehört zur Datei, nicht zu den Einstellungen
        auto copy = t;
        copy.fileDuration = dt.fileDuration;
        set (dt, copy);
        if (src.type == CueType::Audio && d.type == CueType::Audio) set (d.audio.preservePitch, src.audio.preservePitch);
    }
    if ((g & PropFades) && srcTimed && dstTimed)
    {
        set (d.fadeInTime, src.fadeInTime);
        set (d.fadeOutTime, src.fadeOutTime);
    }
    if ((g & PropGeometry) && visual (src.type) && visual (d.type))
    {
        if (d.type == CueType::Text && src.type == CueType::Text)
        {
            set (d.text.geometry, src.text.geometry);
            set (d.text.opacity, src.text.opacity);
            set (d.text.stage, src.text.stage);
            set (d.text.layer, src.text.layer);
        }
        else if (d.type != CueType::Text && src.type != CueType::Text)
        {
            set (d.video.geometry, src.video.geometry);
            set (d.video.opacity, src.video.opacity);
            set (d.video.stage, src.video.stage);
            set (d.video.layer, src.video.layer);
            set (d.video.blend, src.video.blend);
        }
    }
    if ((g & PropVideoFx) && (src.type == CueType::Video || src.type == CueType::Camera) && (d.type == CueType::Video || d.type == CueType::Camera))
        set (d.video.effects, src.video.effects);
    if ((g & PropFadeShape) && src.type == CueType::Fade && d.type == CueType::Fade)
    {
        set (d.fade.duration, src.fade.duration);
        set (d.fade.curve, src.fade.curve);
        set (d.fade.relative, src.fade.relative);
        set (d.fade.stopTargetWhenDone, src.fade.stopTargetWhenDone);
    }
    return changed;
}

double cueParamValue (const Cue& c, const ParamId& p)
{
    const bool text = c.type == CueType::Text;
    const bool audio = c.type == CueType::Audio;
    const Geometry& geo = text ? c.text.geometry : c.video.geometry;
    switch (p.kind)
    {
        case ParamId::Kind::MainLevel:
            return audio ? c.audio.mainDb : c.type == CueType::Mic ? c.mic.mainDb : c.video.mainDb;
        case ParamId::Kind::OutputLevel:
        {
            const auto& o = audio ? c.audio.outputDb : c.type == CueType::Mic ? c.mic.outputDb : c.video.outputDb;
            return p.a >= 0 && p.a < (int) o.size() ? o[(size_t) p.a] : 0.0;
        }
        case ParamId::Kind::Crosspoint:
        {
            const auto& xs = audio ? c.audio.crosspoints : c.mic.crosspoints;
            for (auto& x : xs)
                if (x.input == p.a && x.output == p.b) return x.db;
            if (! xs.empty()) return kSilentDb;
            // Standardmatrix: Mono auf beide ersten Ausgänge, sonst Kanal n → Ausgang n
            const int ch = audio ? c.audio.fileChannels : 1;
            return (ch <= 1 ? p.a == 0 && p.b < 2 : p.a == p.b) ? 0.0 : kSilentDb;
        }
        case ParamId::Kind::Opacity: return text ? c.text.opacity : c.video.opacity;
        case ParamId::Kind::TranslateX: return geo.translateX;
        case ParamId::Kind::TranslateY: return geo.translateY;
        case ParamId::Kind::ScaleX: return geo.scaleX;
        case ParamId::Kind::ScaleY: return geo.scaleY;
        case ParamId::Kind::RotateX: return geo.rotateX;
        case ParamId::Kind::RotateY: return geo.rotateY;
        case ParamId::Kind::RotateZ: return geo.rotateZ;
        case ParamId::Kind::Rate: return audio ? c.audio.timing.rate : c.video.timing.rate;
        case ParamId::Kind::ObjectX:
        case ParamId::Kind::ObjectY:
            if (p.a >= 0 && p.a < (int) c.audio.objects.size())
                return p.kind == ParamId::Kind::ObjectX ? c.audio.objects[(size_t) p.a].x : c.audio.objects[(size_t) p.a].y;
            return 0.0;
        case ParamId::Kind::EffectParam:
            return 0.0; // steckt im Plugin-Zustand, nicht im Cue
    }
    return 0.0;
}

std::vector<FadeTarget> fadeTargetsFromCue (const Cue& t, bool levels, bool geometry, int cueOutputs)
{
    std::vector<FadeTarget> out;
    auto add = [&] (ParamId p) { out.push_back ({ p, cueParamValue (t, p) }); };
    if (levels && (t.type == CueType::Audio || t.type == CueType::Video || t.type == CueType::Mic))
    {
        add ({ ParamId::Kind::MainLevel });
        for (int o = 0; o < cueOutputs; ++o) add ({ ParamId::Kind::OutputLevel, o });
    }
    if (geometry && visual (t.type))
    {
        using K = ParamId::Kind;
        for (auto k : { K::Opacity, K::TranslateX, K::TranslateY, K::ScaleX, K::ScaleY, K::RotateX, K::RotateY, K::RotateZ })
            add ({ k });
    }
    return out;
}

bool canSetActionDuration (const Cue& c)
{
    switch (c.type)
    {
        case CueType::Fade: case CueType::Wait: case CueType::Text: case CueType::Mic: case CueType::Light: case CueType::Timecode:
            return true;
        case CueType::Network: return c.network.fade.enabled;
        case CueType::Midi: return c.midi.fade.enabled;
        default: return false;
    }
}

bool setActionDuration (Cue& c, double s)
{
    if (! canSetActionDuration (c) || ! std::isfinite (s) || s < 0.0) return false;
    switch (c.type)
    {
        case CueType::Fade: c.fade.duration = s; break;
        case CueType::Wait: c.control.waitDuration = s; break;
        case CueType::Text: c.text.duration = s; break;
        case CueType::Mic: c.mic.duration = s; break;
        case CueType::Light: c.light.fadeTime = s; break;
        case CueType::Timecode: c.timecode.duration = s; break;
        case CueType::Network: c.network.fade.duration = s; break;
        case CueType::Midi: c.midi.fade.duration = s; break;
        default: return false;
    }
    return true;
}

bool cueMatches (const Cue& c, const std::string& needle, unsigned fields)
{
    if (needle.empty()) return false;
    const auto n = lower (needle);
    auto has = [&n] (const std::string& s) { return lower (s).find (n) != std::string::npos; };
    if ((fields & SearchNumber) && has (c.number)) return true;
    if ((fields & SearchName) && has (c.name)) return true;
    if ((fields & SearchNotes) && has (c.notes)) return true;
    if (fields & SearchFile)
    {
        const std::string& f = c.type == CueType::Audio ? c.audio.file : c.type == CueType::Video ? c.video.file : std::string();
        if (has (f)) return true;
    }
    return false;
}

int replaceInCue (Cue& c, const std::string& find, const std::string& with, unsigned fields)
{
    if (find.empty()) return 0;
    int count = 0;
    auto rep = [&] (std::string& s)
    {
        // ohne Groß-/Kleinschreibung suchen, Fundstellen ersetzen
        std::string l = lower (s);
        const std::string f = lower (find);
        std::string out;
        size_t pos = 0;
        for (size_t hit; (hit = l.find (f, pos)) != std::string::npos; pos = hit + f.size())
        {
            out += s.substr (pos, hit - pos) + with;
            ++count;
        }
        out += s.substr (pos);
        s = out;
    };
    if (fields & SearchName) rep (c.name);
    if (fields & SearchNotes) rep (c.notes);
    return count;
}

bool wallClockDue (const Cue& c, double prev, double now, int weekday)
{
    if (c.wallClockTrigger < 0.0 || ((c.wallClockDays >> std::clamp (weekday, 0, 6)) & 1) == 0)
        return false;
    // Mitternacht: prev liegt am Vortag (größer als now)
    if (now < prev) return c.wallClockTrigger <= now;
    return c.wallClockTrigger > prev && c.wallClockTrigger <= now;
}
} // namespace avc

namespace avc
{
namespace
{
    void collectCues (Cue* c, std::vector<Cue*>& out)
    {
        if (std::find (out.begin(), out.end(), c) == out.end()) out.push_back (c);
        for (auto& child : c->children) collectCues (child.get(), out);
    }
}

int adjustLevels (const std::vector<Cue*>& cues, double db, bool relative)
{
    std::vector<Cue*> all;
    for (Cue* c : cues) collectCues (c, all);
    int changed = 0;
    for (Cue* c : all)
    {
        double* level = c->type == CueType::Audio ? &c->audio.mainDb
                      : c->type == CueType::Video ? &c->video.mainDb
                      : c->type == CueType::Mic ? &c->mic.mainDb : nullptr;
        if (level == nullptr) continue;
        const double next = std::min (12.0, relative ? *level + db : db);
        if (next != *level) { *level = next; ++changed; }
    }
    return changed;
}
} // namespace avc
