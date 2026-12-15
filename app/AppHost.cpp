// SPDX-License-Identifier: AGPL-3.0-or-later
#include "AppHost.h"

#include <avc/ObjectAudio.h>

#include "ShowControl.h"
#include "PluginHost.h"

#include <juce_core/juce_core.h>

namespace avc::app
{
namespace
{
    juce::File fileOf (const std::string& p) { return juce::File (juce::String::fromUTF8 (p.c_str())); }
}

AppHost::AppHost (Workspace& w, media::AudioEngine& a, media::AudioFileCache& f, media::VideoEngine& v)
    : ws (w), audio (a), files (f), video (v)
{
}

media::MediaInfo AppHost::probe (const std::string& path)
{
    const juce::File f = fileOf (path);
    const juce::int64 t = f.getLastModificationTime().toMilliseconds();
    const juce::int64 s = f.existsAsFile() ? f.getSize() : -1;
    {
        std::lock_guard<std::mutex> g (probeLock);
        auto it = probes.find (path);
        if (it != probes.end() && it->second.time == t && it->second.size == s)
            return it->second.info;
    }
    media::MediaInfo info = media::probeMedia (path);
    std::lock_guard<std::mutex> g (probeLock);
    probes[path] = { t, s, info };
    return info;
}

bool AppHost::refreshMediaInfo (Cue& c)
{
    bool changed = false;
    auto set = [&changed] (auto& field, auto value)
    {
        if (field != value) { field = value; changed = true; }
    };
    if (c.type == CueType::Audio && ! c.audio.file.empty())
    {
        auto info = files.probe (c.audio.file);
        if (info.ok)
        {
            set (c.audio.timing.fileDuration, info.duration);
            set (c.audio.fileChannels, info.channels);
            set (c.audio.fileSampleRate, info.sampleRate);
        }
        else
        {
            auto m = probe (c.audio.file);
            if (m.ok && m.hasAudio)
            {
                set (c.audio.timing.fileDuration, m.duration);
                set (c.audio.fileChannels, m.audioChannels);
                set (c.audio.fileSampleRate, m.audioSampleRate);
            }
        }
    }
    if (c.type == CueType::MidiFile && ! c.midiFile.file.empty())
    {
        ShowControl::MidiEvents ev;
        double dur = 0.0;
        std::string err;
        if (ShowControl::loadMidiFile (c.midiFile.file, ev, dur, err))
            set (c.midiFile.fileDuration, dur);
    }
    if (c.type == CueType::Video && ! c.video.file.empty())
    {
        auto m = probe (c.video.file);
        if (m.ok)
        {
            set (c.video.timing.fileDuration, m.isStill ? 0.0 : m.duration);
            set (c.video.videoWidth, m.width);
            set (c.video.videoHeight, m.height);
            set (c.video.isStill, m.isStill);
        }
    }
    return changed;
}

bool AppHost::videoHasAudio (const Cue& c)
{
    if (c.type != CueType::Video || c.video.file.empty() || c.video.patch.empty() || c.video.isStill)
        return false;
    auto m = probe (c.video.file);
    return m.ok && m.hasAudio;
}

void AppHost::preload ()
{
    ws.forEach ([this] (Cue& c)
    {
        if (c.type == CueType::Audio && ! c.audio.file.empty())
            files.get (c.audio.file);
        if (videoHasAudio (c))
            files.get (c.video.file);
    });
}

std::string AppHost::brokenReason (const Cue& c)
{
    switch (c.type)
    {
        case CueType::Audio:
        {
            if (c.audio.file.empty()) return "Keine Audiodatei gewählt";
            if (! fileStatus.exists (c.audio.file)) return "Datei fehlt";
            std::string err;
            auto st = files.state (c.audio.file, &err);
            if (st == media::AudioFileCache::State::Error)
            {
                files.invalidate (c.audio.file); // beim nächsten Mal erneut versuchen (Datei ersetzt?)
                return err.empty() ? "Datei kann nicht gelesen werden" : err;
            }
            if (ws.findPatch (c.audio.patch) == nullptr) return "Kein Audio-Patch gewählt";
            auto v = c.audio.timing.validate();
            if (! v.empty()) return v;
            return {};
        }
        case CueType::Video:
        case CueType::Text:
        case CueType::Camera:
            return video.brokenReason (c);
        case CueType::Light:
            return dmx != nullptr ? dmx->brokenReason (c) : "Licht nicht verfügbar";
        case CueType::Mic:
            if (c.mic.inputs.empty()) return "Keine Eingänge gewählt";
            if (ws.findPatch (c.mic.patch) == nullptr) return "Kein Audio-Patch gewählt";
            return {};
        case CueType::MidiFile:
            if (c.midiFile.file.empty()) return "Keine Datei gewählt";
            if (! fileStatus.exists (c.midiFile.file)) return "Datei fehlt";
            return control != nullptr ? control->brokenReason (c) : "Show Control nicht verfügbar";
        case CueType::Timecode:
            if (c.timecode.output == TimecodeOutput::Ltc)
            {
                const auto* p = ws.findPatch (c.timecode.patch);
                if (p == nullptr) return "Kein Audio-Patch gewählt";
                if (c.timecode.channel >= p->cueOutputs) return "Ausgang gibt es im Patch nicht";
                return {};
            }
            [[fallthrough]];
        case CueType::Network:
        case CueType::Midi:
        case CueType::Script:
            return control != nullptr ? control->brokenReason (c) : "Show Control nicht verfügbar";
        default:
            return {};
    }
}

media::VoiceSetup AppHost::audioSetup (const Cue& c) const
{
    media::VoiceSetup s;
    if (c.type == CueType::Audio)
    {
        s.patch = c.audio.patch;
        s.timing = c.audio.timing;
        s.mainDb = c.audio.mainDb;
        s.outputDb = c.audio.outputDb;
        s.crosspoints = c.audio.crosspoints;
        s.trimDb = c.audio.trimDb;
        s.preservePitch = c.audio.preservePitch;
        if (c.audio.objectAudio)
        {
            s.objects = c.audio.objects.empty() ? defaultObjects (std::max (1, c.audio.fileChannels)) : c.audio.objects;
            s.objectSpread = c.audio.objectSpread;
        }
    }
    else
    {
        s.patch = c.video.patch;
        s.timing = c.video.timing;
        s.mainDb = c.video.mainDb;
        s.outputDb = c.video.outputDb;
    }
    return s;
}

void AppHost::prepare (const Cue& c, double offset)
{
    if (c.type == CueType::Audio)
        files.get (c.audio.file);
    else if (c.type == CueType::Video || c.type == CueType::Text)
    {
        video.prepare (c, offset);
        if (videoHasAudio (c))
            files.get (c.video.file);
    }
}

void AppHost::start (InstanceId id, const Cue& c, double atTime, double offset)
{
    // LTC läuft als Stimme der AudioEngine und endet dort
    kinds[id] = c.type == CueType::Timecode && c.timecode.output == TimecodeOutput::Ltc ? CueType::Mic : c.type;
    if (c.type == CueType::Audio)
    {
        auto s = audioSetup (c);
        s.data = files.get (c.audio.file);
        if (! c.audio.effects.empty())
        {
            // freie Effektkette (nur im Pool gehalten) für diese Stimme nehmen
            if (auto it = effectPool.find (c.id); it != effectPool.end())
                for (auto& chain : it->second)
                    if (chain.use_count() == 1)
                    {
                        chain->restoreIfFaded(); // Parameter-Fades der letzten Wiedergabe zurücknehmen
                        s.effects = chain;
                        break;
                    }
            if (s.effects == nullptr && log)
                log (juce::String::fromUTF8 ("Effekte nicht bereit für Cue ") + juce::String::fromUTF8 (c.number.c_str()) + juce::String::fromUTF8 (" – spielt ohne Effekte"));
        }
        if (s.data == nullptr)
        {
            // noch nicht geladen: nie hier dekodieren (GO, Stopp und Fades müssen weiterlaufen)
            files.prioritize (c.audio.file);
            waiting[id] = { std::shared_ptr<const Cue> (c.clone (false)), s, offset, false, {} };
            if (log) log (juce::String::fromUTF8 ("Datei lädt noch, Cue ") + juce::String::fromUTF8 (c.number.c_str()) + juce::String::fromUTF8 (" startet gleich danach"));
            return;
        }
        audio.start (id, s, atTime, offset);
        scheduleIntegratedFades (id, c, atTime, offset);
        return;
    }
    if (c.type == CueType::Mic)
    {
        media::MicSetup m;
        m.patch = c.mic.patch;
        m.inputs = c.mic.inputs;
        m.mainDb = c.mic.mainDb;
        m.outputDb = c.mic.outputDb;
        m.crosspoints = c.mic.crosspoints;
        audio.startMic (id, m, atTime);
        return;
    }
    if (c.type == CueType::Timecode && c.timecode.output == TimecodeOutput::Ltc)
    {
        media::LtcSetup l;
        l.patch = c.timecode.patch;
        l.channel = c.timecode.channel;
        // Übersteuerung „Timecode“: Cue läuft stumm (Zeitverhalten bleibt gleich)
        l.levelDb = control != nullptr && control->overrides.timecode.load() ? kSilentDb : c.timecode.levelDb;
        l.format = c.timecode.format;
        l.startSeconds = c.timecode.startTime + offset;
        l.duration = std::isfinite (c.timecode.duration) ? std::max (0.0, c.timecode.duration - offset) : kInfinite;
        audio.startLtc (id, l, atTime);
        return;
    }
    if (c.type == CueType::Timecode)
    {
        if (control != nullptr) control->startTimecode (id, c, atTime, offset);
        return;
    }
    if (c.type == CueType::MidiFile)
    {
        if (control != nullptr) control->startMidiFile (id, c, atTime, offset);
        return;
    }
    if (c.type == CueType::Network || c.type == CueType::Midi) // mit Fade (sonst fire)
    {
        if (control != nullptr) control->startValueFade (id, c, atTime, offset);
        return;
    }
    if (c.type == CueType::Light)
    {
        if (dmx != nullptr) dmx->start (id, c, atTime, offset);
        return;
    }
    if (c.type == CueType::Video || c.type == CueType::Text || c.type == CueType::Camera)
    {
        video.start (id, c, atTime, offset);
        if (videoHasAudio (c))
        {
            auto s = audioSetup (c);
            s.data = files.get (c.video.file);
            if (s.data != nullptr)
                audio.start (id, s, atTime, offset);
        }
        scheduleIntegratedFades (id, c, atTime, offset);
    }
}

void AppHost::scheduleIntegratedFades (InstanceId id, const Cue& c, double atTime, double offset)
{
    // Ein-/Ausblendung direkt im Cue: als Rampen auf Pegel und Deckkraft
    const double fin = c.fadeInTime, fout = c.fadeOutTime;
    if (fin <= 0.0 && fout <= 0.0) return;
    const double mainDb = c.type == CueType::Audio ? c.audio.mainDb : c.video.mainDb;
    const double opacity = c.type == CueType::Text ? c.text.opacity : c.video.opacity;
    auto ramp = [&] (ParamId::Kind k, bool hasFrom, double from, double to, double start, double dur)
    {
        ParamRamp r;
        r.param = { k };
        r.hasFrom = hasFrom;
        r.from = from;
        r.to = to;
        r.startTime = start;
        r.duration = dur;
        r.curve = FadeCurve::SCurve;
        automate (id, r);
    };
    if (fin > offset)
    {
        const double remaining = fin - offset;
        const double progress = offset / fin;
        ramp (ParamId::Kind::MainLevel, true, kMinFadeDb + (mainDb - kMinFadeDb) * progress, mainDb, atTime, remaining);
        if (c.type != CueType::Audio) ramp (ParamId::Kind::Opacity, true, opacity * progress, opacity, atTime, remaining);
    }
    const double dur = c.actionDuration();
    if (fout > 0.0 && std::isfinite (dur) && dur - offset > 0.0)
    {
        const double start = atTime + std::max (0.0, dur - offset - fout);
        ramp (ParamId::Kind::MainLevel, false, 0.0, kSilentDb, start, std::min (fout, dur - offset));
        if (c.type != CueType::Audio) ramp (ParamId::Kind::Opacity, false, 0.0, 0.0, start, std::min (fout, dur - offset));
    }
}

void AppHost::fire (const Cue& c, double atTime)
{
    if (control != nullptr) control->fire (c, atTime);
}

void AppHost::audition (InstanceId id, const Cue& c, double atTime)
{
    if (c.type == CueType::Light)
    {
        if (previewDmx != nullptr) previewDmx->start (id, c, atTime);
        return;
    }
    if (c.type == CueType::Video || c.type == CueType::Text || c.type == CueType::Camera)
    {
        auto copy = c.clone (false);
        copy->video.stage = kAuditionStageId;
        copy->text.stage = kAuditionStageId;
        video.start (id, *copy, atTime, 0.0);
        if (videoHasAudio (*copy))
        {
            auto s = audioSetup (*copy);
            if (! ws.settings.auditionPatch.empty())
                s.patch = ws.settings.auditionPatch;
            s.data = files.get (copy->video.file);
            if (s.data != nullptr)
                audio.start (id, s, atTime, 0.0);
        }
        return;
    }
    if (c.type != CueType::Audio) return;
    auto s = audioSetup (c);
    if (! ws.settings.auditionPatch.empty())
        s.patch = ws.settings.auditionPatch;
    s.data = files.get (c.audio.file);
    if (s.data != nullptr)
        audio.start (id, s, atTime, 0.0);
}

void AppHost::poll (double now)
{
    for (auto it = waiting.begin(); it != waiting.end();)
    {
        if (it->second.paused) { ++it; continue; }
        const auto& file = it->second.cue->audio.file;
        std::string err;
        auto data = files.get (file);
        if (data == nullptr && files.state (file, &err) != media::AudioFileCache::State::Error) { ++it; continue; }

        // erst austragen: ab hier gehen Fades direkt an die Stimme
        const InstanceId id = it->first;
        Waiting w = std::move (it->second);
        it = waiting.erase (it);
        if (data == nullptr) // finishedAt beendet den Cue, weil keine Stimme läuft
        {
            if (log) log (juce::String::fromUTF8 ("Cue ") + juce::String::fromUTF8 (w.cue->number.c_str()) + juce::String::fromUTF8 (" spielt nicht: ") + juce::String::fromUTF8 (err.c_str()));
            continue;
        }
        w.setup.data = data;
        const double at = now + 0.03;
        audio.start (id, w.setup, at, w.offset);
        scheduleIntegratedFades (id, *w.cue, at, w.offset);
        for (auto& r : w.ramps) audio.automate (id, r); // zuletzt: Fade-Cues gehen vor
        for (auto& command : w.commands) command();
    }
}

void AppHost::stop (InstanceId id, double at)
{
    waiting.erase (id);
    audio.stop (id, at);
    video.stop (id, at);
    if (control != nullptr) { control->stopTimecode (id, at); control->stopMidiFile (id, at); control->stopValueFade (id, at); }
    if (dmx != nullptr) dmx->stop (id, at);
}

void AppHost::pause (InstanceId id, double at)
{
    if (auto w = waiting.find (id); w != waiting.end()) w->second.paused = true;
    audio.pause (id, at);
    video.pause (id, at);
    if (control != nullptr) { control->pauseTimecode (id, at); control->pauseMidiFile (id, at); control->pauseValueFade (id, at); }
    if (dmx != nullptr) dmx->pause (id, at);
}

void AppHost::resume (InstanceId id, double at)
{
    if (auto w = waiting.find (id); w != waiting.end()) w->second.paused = false;
    audio.resume (id, at);
    video.resume (id, at);
    if (control != nullptr) { control->resumeTimecode (id, at); control->resumeMidiFile (id, at); control->resumeValueFade (id, at); }
    if (dmx != nullptr) dmx->resume (id, at);
}

void AppHost::automate (InstanceId id, const ParamRamp& r)
{
    if (auto w = waiting.find (id); w != waiting.end()) { w->second.ramps.push_back (r); return; }
    if (r.param.isAudio())
        audio.automate (id, r);
    else if (r.param.kind == ParamId::Kind::Rate)
    {
        // Rate-Fades: Audio-Cues in der AudioEngine; Video-Cues im Bild und – falls vorhanden – im Ton der Videodatei
        // (beide integrieren dieselbe Kurve, Bild und Ton bleiben dadurch zusammen)
        auto it = kinds.find (id);
        if (it == kinds.end()) return;
        if (it->second == CueType::Audio) audio.automate (id, r);
        else if (it->second == CueType::Video) { video.automate (id, r); audio.automate (id, r); }
    }
    else
        video.automate (id, r);
}

void AppHost::devamp (InstanceId id, DevampMode m, double at)
{
    if (auto w = waiting.find (id); w != waiting.end()) { w->second.commands.push_back ([this, id, m, at] { audio.devamp (id, m, at); }); return; }
    audio.devamp (id, m, at);
    video.devamp (id, m, at);
}

void AppHost::jumpToSlice (InstanceId id, int slice, bool relative, double at)
{
    if (auto w = waiting.find (id); w != waiting.end()) { w->second.commands.push_back ([this, id, slice, relative, at] { audio.jumpToSlice (id, slice, relative, at); }); return; }
    audio.jumpToSlice (id, slice, relative, at);
    video.jumpToSlice (id, slice, relative, at);
}

void AppHost::cueEdited (InstanceId id, const Cue& c)
{
    if (auto w = waiting.find (id); w != waiting.end())
    {
        auto setup = audioSetup (c);
        setup.effects = w->second.setup.effects;
        w->second.setup = setup;
        w->second.cue = std::shared_ptr<const Cue> (c.clone (false));
        return;
    }
    if (c.type == CueType::Audio || c.type == CueType::Video)
        audio.updateLevels (id, audioSetup (c));
    if (c.type == CueType::Mic)
    {
        media::VoiceSetup s;
        s.mainDb = c.mic.mainDb;
        s.outputDb = c.mic.outputDb;
        s.crosspoints = c.mic.crosspoints;
        audio.updateLevels (id, s);
    }
    if (c.type == CueType::Video || c.type == CueType::Text || c.type == CueType::Camera)
        video.cueEdited (id, c);
}

std::optional<double> AppHost::finishedAt (InstanceId id)
{
    if (waiting.count (id) > 0) return std::nullopt;
    auto it = kinds.find (id);
    const CueType t = it != kinds.end() ? it->second : CueType::Audio;
    std::optional<double> r;
    if (t == CueType::Light)
        r = dmx != nullptr ? dmx->finishedAt (id) : std::optional<double> (0.0);
    else if (t == CueType::Timecode)
        r = control != nullptr ? control->timecodeFinishedAt (id) : std::optional<double> (0.0);
    else if (t == CueType::MidiFile)
        r = control != nullptr ? control->midiFileFinishedAt (id) : std::optional<double> (0.0);
    else if (t == CueType::Network || t == CueType::Midi)
        r = control != nullptr ? control->valueFadeFinishedAt (id) : std::optional<double> (0.0);
    else if (t == CueType::Audio || t == CueType::Mic)
    {
        r = audio.finishedAt (id);
        if (! r && ! audio.isPlaying (id))
            r = 0.0; // Stimme wurde nie gestartet (Datei nicht lesbar, keine Stimme frei)
    }
    else
    {
        r = video.finishedAt (id);
        if (r)
            audio.stop (id, *r); // Ton der Videodatei endet mit dem Bild
    }
    if (r)
        kinds.erase (id);
    return r;
}
} // namespace avc::app
