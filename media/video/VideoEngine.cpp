// SPDX-License-Identifier: AGPL-3.0-or-later
#include "VideoEngine.h"

#include "../audio/EngineClock.h"
#include "FfmpegUtil.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>

namespace avc::media
{
struct VideoEngine::Instance
{
    avc::InstanceId id = 0;
    bool isText = false;
    std::string stage;
    DecoderPtr decoder;
    std::shared_ptr<CameraSource> camera;
    avc::MediaTiming timing;
    double rate = 1.0;
    avc::RateTimeline rateLine;            // Medienposition aus Aktionszeit (Rate-Fades)
    bool holdAtEnd = false;
    bool still = false;
    double fixedDuration = avc::kInfinite; // Standbild- bzw. Textdauer
    double startAt = 0.0;
    double offset = 0.0;                   // Echtzeit-Sekunden in die Aktion
    double pausedTotal = 0.0;
    std::optional<double> pausedAt;
    std::optional<double> stopAt;
    std::uint64_t startOrder = 0;

    avc::AutomatedValue opacity, tx, ty, sx, sy, rx, ry, rz;
    avc::Geometry geometry;
    int layer = 500;
    avc::BlendMode blend = avc::BlendMode::Normal;
    avc::VideoEffects effects;
    bool smooth = true;
    std::shared_ptr<const avc::TextParams> text;
    std::uint64_t textVersion = 0;
    int mediaW = 0, mediaH = 0;

    avc::AutomatedValue* param (avc::ParamId::Kind k)
    {
        using K = avc::ParamId::Kind;
        switch (k)
        {
            case K::Opacity: return &opacity;
            case K::TranslateX: return &tx;
            case K::TranslateY: return &ty;
            case K::ScaleX: return &sx;
            case K::ScaleY: return &sy;
            case K::RotateX: return &rx;
            case K::RotateY: return &ry;
            case K::RotateZ: return &rz;
            default: return nullptr;
        }
    }

    void setBase (const avc::Geometry& g, double op, bool immediateAll, double t = 0.0)
    {
        auto set = [&] (avc::AutomatedValue& v, double x, double t)
        {
            // laufende Rampen nicht überschreiben
            if (immediateAll || ! v.isRamping (t)) v.setImmediate (x);
        };
        set (opacity, op, t);
        set (tx, g.translateX, t); set (ty, g.translateY, t);
        set (sx, g.scaleX, t); set (sy, g.scaleY, t);
        set (rx, g.rotateX, t); set (ry, g.rotateY, t); set (rz, g.rotateZ, t);
        geometry = g;
    }
};

namespace
{
    double steadySeconds ()
    {
        return std::chrono::duration<double> (std::chrono::steady_clock::now().time_since_epoch()).count();
    }
}

VideoEngine::VideoEngine (const EngineClock* c) : clock (c)
{
    reaper = std::thread ([this]
    {
        std::unique_lock<std::mutex> g (reaperLock);
        while (true)
        {
            reaperWake.wait (g, [this] { return reaperQuit || ! graveyard.empty(); });
            auto batch = std::move (graveyard);
            graveyard.clear();
            g.unlock();
            batch.clear(); // Dekoder-Threads hier beenden
            g.lock();
            if (reaperQuit && graveyard.empty()) break;
        }
    });
}

VideoEngine::~VideoEngine()
{
    {
        std::lock_guard<std::mutex> g (lock);
        for (auto& [id, in] : instances)
            retireInstance (*in);
        for (auto& [id, p] : prepared)
            if (p.decoder) retire (std::move (p.decoder));
        instances.clear();
        prepared.clear();
    }
    {
        std::lock_guard<std::mutex> g (reaperLock);
        reaperQuit = true;
    }
    reaperWake.notify_all();
    if (reaper.joinable()) reaper.join();
}

void VideoEngine::retireInstance (Instance& in)
{
    retire (std::move (in.decoder));
    retire (std::move (in.camera));
}

void VideoEngine::retire (std::shared_ptr<void> d)
{
    if (! d) return;
    {
        std::lock_guard<std::mutex> g (reaperLock);
        graveyard.push_back (std::move (d));
    }
    reaperWake.notify_all();
}

void VideoEngine::setStages (const std::vector<avc::VideoStage>& s)
{
    std::lock_guard<std::mutex> g (lock);
    stages = s;
}

std::string VideoEngine::resolveStage (const std::string& id) const
{
    if (id.empty())
    {
        for (auto& s : stages)
            if (s.id != avc::kAuditionStageId) return s.id; // die Vorhör-Stage ist nie die Vorgabe
        return {};
    }
    for (auto& s : stages)
        if (s.id == id) return id;
    return {};
}

MediaInfo VideoEngine::info (const std::string& path)
{
    const double now = steadySeconds();
    std::lock_guard<std::mutex> g (probeLock);
    auto& e = probes[path];
    if (e.checked != 0.0 && now - e.checked < 2.0)
        return e.info;
    e.checked = now;
    std::error_code ec;
    const auto p = ff::toPath (path);
    long long mtime = 0, size = 0;
    if (! path.empty() && std::filesystem::is_regular_file (p, ec))
    {
        mtime = (long long) std::filesystem::last_write_time (p, ec).time_since_epoch().count();
        size = (long long) std::filesystem::file_size (p, ec);
    }
    if (e.info.ok || ! e.info.error.empty())
        if (mtime == e.mtime && size == e.size && mtime != 0)
            return e.info;
    e.mtime = mtime;
    e.size = size;
    e.info = probeMedia (path);
    return e.info;
}

void VideoEngine::applyMediaInfo (avc::Cue& cue, const MediaInfo& mi)
{
    if (! mi.ok) return;
    cue.video.timing.fileDuration = mi.duration;
    cue.video.videoWidth = mi.width;
    cue.video.videoHeight = mi.height;
    cue.video.isStill = mi.isStill;
}

std::string VideoEngine::brokenReason (const avc::Cue& cue)
{
    if (cue.type == avc::CueType::Text)
    {
        std::lock_guard<std::mutex> g (lock);
        return resolveStage (cue.text.stage).empty() ? "Keine Stage gewählt" : "";
    }
    if (cue.type == avc::CueType::Camera)
    {
        if (cue.camera.device.empty()) return "Keine Kamera gewählt";
        std::lock_guard<std::mutex> g (lock);
        return resolveStage (cue.video.stage).empty() ? "Keine Stage gewählt" : "";
    }
    if (cue.type != avc::CueType::Video)
        return {};
    if (cue.video.file.empty())
        return "Keine Datei gewählt";
    {
        std::lock_guard<std::mutex> g (lock);
        if (resolveStage (cue.video.stage).empty())
            return "Keine Stage gewählt";
    }
    const MediaInfo mi = info (cue.video.file);
    if (! mi.ok)
        return mi.error;
    if (! mi.hasVideo)
        return "Keine Bildspur in der Datei";
    if (! mi.isStill)
    {
        avc::MediaTiming t = cue.video.timing;
        if (t.fileDuration <= 0.0) t.fileDuration = mi.duration;
        const auto why = t.validate();
        if (! why.empty()) return why;
    }
    return {};
}

VideoEngine::DecoderPtr VideoEngine::openDecoder (const avc::Cue& cue, double offset, std::string& error)
{
    auto d = std::make_shared<VideoDecoder>();
    if (! d->open (cue.video.file, error))
        return nullptr;
    avc::MediaTiming t = cue.video.timing;
    if (t.fileDuration <= 0.0) t.fileDuration = d->fileDuration();
    d->start (t, std::max (0.0, offset) * std::max (t.rate, 1e-6));
    return d;
}

void VideoEngine::prepare (const avc::Cue& cue, double offset)
{
    if (cue.type != avc::CueType::Video || cue.video.file.empty())
        return;
    {
        std::lock_guard<std::mutex> g (lock);
        auto it = prepared.find (cue.id);
        if (it != prepared.end() && it->second.file == cue.video.file && std::abs (it->second.offset - offset) < 1e-6)
        {
            it->second.used = ++prepareCounter;
            return;
        }
    }
    std::string err;
    auto d = openDecoder (cue, offset, err);
    std::lock_guard<std::mutex> g (lock);
    auto& p = prepared[cue.id];
    retire (std::move (p.decoder));
    p.decoder = std::move (d);
    p.offset = offset;
    p.file = cue.video.file;
    p.used = ++prepareCounter;
    // lange Listen: nur die zuletzt gebrauchten offen halten (jeder Decoder belegt Speicher und einen Thread)
    while (prepared.size() > 8)
    {
        auto oldest = std::min_element (prepared.begin(), prepared.end(), [] (const auto& a, const auto& b) { return a.second.used < b.second.used; });
        retire (std::move (oldest->second.decoder));
        prepared.erase (oldest);
    }
}

void VideoEngine::start (avc::InstanceId id, const avc::Cue& cue, double atTime, double offset)
{
    if (cue.type != avc::CueType::Video && cue.type != avc::CueType::Text && cue.type != avc::CueType::Camera)
        return;
    auto in = std::make_unique<Instance>();
    in->id = id;
    in->startAt = atTime;
    in->offset = std::max (0.0, offset);

    DecoderPtr dec;
    if (cue.type == avc::CueType::Video)
    {
        {
            std::lock_guard<std::mutex> g (lock);
            auto it = prepared.find (cue.id);
            if (it != prepared.end())
            {
                if (it->second.decoder && it->second.file == cue.video.file && std::abs (it->second.offset - in->offset) < 1e-6)
                    dec = std::move (it->second.decoder);
                else
                    retire (std::move (it->second.decoder));
                prepared.erase (it);
            }
        }
        if (! dec)
        {
            std::string err;
            dec = openDecoder (cue, in->offset, err);
            if (! dec)
                return; // kaputt: Engine hat brokenReason schon geprüft
        }
        const auto& v = cue.video;
        in->decoder = dec;
        in->timing = v.timing;
        if (in->timing.fileDuration <= 0.0) in->timing.fileDuration = dec->fileDuration();
        in->rate = std::max (v.timing.rate, 1e-6);
        in->rateLine.reset (in->rate);
        in->holdAtEnd = v.holdAtEnd;
        in->still = dec->isStill() || v.isStill;
        in->fixedDuration = in->still ? v.imageDuration : avc::kInfinite;
        in->layer = v.layer;
        in->blend = v.blend;
        in->effects = v.effects;
        in->smooth = v.smooth;
        in->stage = v.stage;
        in->mediaW = dec->width();
        in->mediaH = dec->height();
        in->setBase (v.geometry, v.opacity, true);
    }
    else if (cue.type == avc::CueType::Camera)
    {
        const auto& v = cue.video;
        in->camera = CameraSource::acquire (cue.camera.device);
        in->layer = v.layer;
        in->blend = v.blend;
        in->effects = v.effects;
        in->smooth = v.smooth;
        in->stage = v.stage;
        in->setBase (v.geometry, v.opacity, true);
    }
    else
    {
        const auto& t = cue.text;
        in->isText = true;
        in->text = std::make_shared<const avc::TextParams> (t);
        in->fixedDuration = t.duration;
        in->layer = t.layer;
        in->blend = t.blend;
        in->stage = t.stage;
        in->setBase (t.geometry, t.opacity, true);
    }

    std::lock_guard<std::mutex> g (lock);
    in->stage = resolveStage (in->stage);
    in->startOrder = ++startCounter;
    in->textVersion = ++textVersions;
    collectGarbage (atTime);
    auto old = instances.find (id);
    if (old != instances.end())
        retireInstance (*old->second);
    instances[id] = std::move (in);
}

void VideoEngine::stop (avc::InstanceId id, double at)
{
    std::lock_guard<std::mutex> g (lock);
    auto it = instances.find (id);
    if (it == instances.end()) return;
    if (! it->second->stopAt || at < *it->second->stopAt)
        it->second->stopAt = at;
}

void VideoEngine::stopAllNow ()
{
    std::lock_guard<std::mutex> g (lock);
    for (auto& [id, in] : instances)
        retireInstance (*in);
    instances.clear();
}

void VideoEngine::pause (avc::InstanceId id, double at)
{
    std::lock_guard<std::mutex> g (lock);
    auto it = instances.find (id);
    if (it == instances.end() || it->second->pausedAt) return;
    it->second->pausedAt = at;
}

void VideoEngine::resume (avc::InstanceId id, double at)
{
    std::lock_guard<std::mutex> g (lock);
    auto it = instances.find (id);
    if (it == instances.end() || ! it->second->pausedAt) return;
    auto& in = *it->second;
    in.pausedTotal += std::max (0.0, at - *in.pausedAt);
    in.pausedAt.reset();
}

void VideoEngine::automate (avc::InstanceId id, const avc::ParamRamp& r)
{
    std::lock_guard<std::mutex> g (lock);
    auto it = instances.find (id);
    if (it == instances.end()) return;
    if (r.param.kind == avc::ParamId::Kind::Rate)
    {
        // Rate-Fade: Zeiten in Aktionszeit umrechnen, Medienposition folgt dem Integral der Rate
        auto& in = *it->second;
        if (in.still || in.isText || in.camera) return;
        avc::ParamRamp rr = r;
        rr.startTime = elapsedAt (in, r.startTime);
        if (! rr.hasFrom) { rr.hasFrom = true; rr.from = in.rateLine.rateAt (rr.startTime); }
        if (rr.relative) { rr.relative = false; rr.to = rr.from + r.to; }
        in.rateLine.applyRamp (rr);
        return;
    }
    if (auto* v = it->second->param (r.param.kind))
    {
        avc::ParamRamp rr = r;
        if (r.param.kind == avc::ParamId::Kind::Opacity)
        {
            rr.to = std::clamp (rr.to, rr.relative ? -1.0 : 0.0, 1.0);
            if (rr.hasFrom) rr.from = std::clamp (rr.from, 0.0, 1.0);
        }
        v->applyRamp (rr);
    }
}

double VideoEngine::elapsedAt (const Instance& in, double t)
{
    double a = (in.pausedAt ? std::min (t, *in.pausedAt) : t) - in.startAt - in.pausedTotal + in.offset;
    return std::max (0.0, a);
}

void VideoEngine::devamp (avc::InstanceId id, avc::DevampMode mode, double at)
{
    std::lock_guard<std::mutex> g (lock);
    auto it = instances.find (id);
    if (it == instances.end() || ! it->second->decoder || it->second->still) return;
    auto& in = *it->second;
    in.decoder->devamp (mode, in.rateLine.positionAt (elapsedAt (in, at)));
}

void VideoEngine::jumpToSlice (avc::InstanceId id, int slice, bool relative, double at)
{
    std::lock_guard<std::mutex> g (lock);
    auto it = instances.find (id);
    if (it == instances.end() || ! it->second->decoder || it->second->still) return;
    auto& in = *it->second;
    in.decoder->jumpToSlice (slice, relative, in.rateLine.positionAt (elapsedAt (in, at)));
}

void VideoEngine::cueEdited (avc::InstanceId id, const avc::Cue& cue)
{
    std::lock_guard<std::mutex> g (lock);
    auto it = instances.find (id);
    if (it == instances.end()) return;
    auto& in = *it->second;
    const double now = clock != nullptr ? clock->now() : 1e300; // ohne Uhr: Rampen gelten als beendet
    if (in.isText && cue.type == avc::CueType::Text)
    {
        in.text = std::make_shared<const avc::TextParams> (cue.text);
        in.textVersion = ++textVersions;
        in.layer = cue.text.layer;
        in.blend = cue.text.blend;
        in.setBase (cue.text.geometry, cue.text.opacity, false, now);
        in.fixedDuration = cue.text.duration;
    }
    else if (! in.isText && (cue.type == avc::CueType::Video || cue.type == avc::CueType::Camera))
    {
        in.layer = cue.video.layer;
        in.blend = cue.video.blend;
        in.effects = cue.video.effects;
        in.smooth = cue.video.smooth;
        in.holdAtEnd = cue.video.holdAtEnd;
        if (in.camera && in.camera->deviceName() != cue.camera.device)
        {
            retire (std::move (in.camera));
            in.camera = CameraSource::acquire (cue.camera.device);
        }
        in.setBase (cue.video.geometry, cue.video.opacity, false, now);
        if (in.still) in.fixedDuration = cue.video.imageDuration;
    }
}

std::optional<double> VideoEngine::naturalEnd (const Instance& in)
{
    if (in.pausedAt) return std::nullopt;
    if (in.isText || in.still)
    {
        if (! std::isfinite (in.fixedDuration)) return std::nullopt;
        return in.startAt + in.pausedTotal + std::max (0.0, in.fixedDuration - in.offset);
    }
    if (in.holdAtEnd || ! in.decoder) return std::nullopt;
    const double end = in.decoder->endElapsed();
    if (end < 0.0) return std::nullopt;
    return in.startAt + in.pausedTotal + std::max (0.0, in.rateLine.elapsedForPosition (end) - in.offset);
}

std::optional<double> VideoEngine::finishedAt (avc::InstanceId id)
{
    std::lock_guard<std::mutex> g (lock);
    auto it = instances.find (id);
    if (it == instances.end()) return std::nullopt;
    auto end = naturalEnd (*it->second);
    if (! end) return std::nullopt;
    if (clock != nullptr && clock->now() < *end) return std::nullopt;
    return end;
}

void VideoEngine::collectGarbage (double now)
{
    for (auto it = instances.begin(); it != instances.end();)
    {
        auto& in = *it->second;
        std::optional<double> gone = in.stopAt;
        if (auto e = naturalEnd (in); e && (! gone || *e < *gone)) gone = e;
        if (gone && now > *gone + 2.0)
        {
            retireInstance (in);
            it = instances.erase (it);
        }
        else
            ++it;
    }
}

int VideoEngine::activeCount () const
{
    std::lock_guard<std::mutex> g (lock);
    return (int) instances.size();
}

std::vector<VideoEngine::Layer> VideoEngine::layersFor (const std::string& stageId, double time)
{
    std::vector<Layer> out;
    std::lock_guard<std::mutex> g (lock);
    for (auto& [id, ptr] : instances)
    {
        auto& in = *ptr;
        if (in.stage != stageId || time < in.startAt) continue;
        if (in.stopAt && time >= *in.stopAt) continue;
        if (auto e = naturalEnd (in); e && time >= *e) continue;

        Layer l;
        l.id = in.id;
        l.layer = in.layer;
        l.startOrder = in.startOrder;
        l.stage = in.stage;
        l.blend = in.blend;
        l.effects = in.effects;
        l.smooth = in.smooth;
        l.opacity = std::clamp (in.opacity.valueAt (time), 0.0, 1.0);
        l.geometry = in.geometry;
        l.geometry.translateX = in.tx.valueAt (time);
        l.geometry.translateY = in.ty.valueAt (time);
        l.geometry.scaleX = in.sx.valueAt (time);
        l.geometry.scaleY = in.sy.valueAt (time);
        l.geometry.rotateX = in.rx.valueAt (time);
        l.geometry.rotateY = in.ry.valueAt (time);
        l.geometry.rotateZ = in.rz.valueAt (time);
        if (in.isText)
        {
            l.text = in.text;
            l.textVersion = in.textVersion;
        }
        else if (in.camera)
        {
            l.frame = in.camera->latest();
            if (! l.frame) continue; // Kamera liefert noch nichts
            l.mediaWidth = l.frame->width;
            l.mediaHeight = l.frame->height;
        }
        else
        {
            if (! in.decoder) continue;
            l.frame = in.still ? in.decoder->lastFrame() : in.decoder->frameFor (in.rateLine.positionAt (elapsedAt (in, time)));
            if (! l.frame) continue; // erstes Bild noch nicht da
            l.mediaWidth = l.frame->width;
            l.mediaHeight = l.frame->height;
        }
        out.push_back (std::move (l));
    }
    std::sort (out.begin(), out.end(), [] (const Layer& a, const Layer& b)
               { return a.layer != b.layer ? a.layer < b.layer : a.startOrder < b.startOrder; });
    collectGarbage (time);
    return out;
}
} // namespace avc::media
