// SPDX-License-Identifier: AGPL-3.0-or-later
#include "AppHost.h"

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
            const juce::File f = fileOf (c.audio.file);
            if (! f.existsAsFile()) return "Datei fehlt";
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
            return video.brokenReason (c);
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
    kinds[id] = c.type;
    if (c.type == CueType::Audio)
    {
        auto s = audioSetup (c);
        s.data = files.get (c.audio.file);
        if (s.data == nullptr)
        {
            // noch nicht geladen: einmalig blockierend laden (sollte durch Vorladen nicht vorkommen)
            std::string err;
            s.data = files.loadNow (c.audio.file, err);
        }
        audio.start (id, s, atTime, offset);
        return;
    }
    if (c.type == CueType::Video || c.type == CueType::Text)
    {
        video.start (id, c, atTime, offset);
        if (videoHasAudio (c))
        {
            auto s = audioSetup (c);
            s.data = files.get (c.video.file);
            if (s.data != nullptr)
                audio.start (id, s, atTime, offset);
        }
    }
}

void AppHost::audition (InstanceId id, const Cue& c, double atTime)
{
    if (c.type != CueType::Audio) return;
    auto s = audioSetup (c);
    if (! ws.settings.auditionPatch.empty())
        s.patch = ws.settings.auditionPatch;
    s.data = files.get (c.audio.file);
    if (s.data != nullptr)
        audio.start (id, s, atTime, 0.0);
}

void AppHost::stop (InstanceId id, double at)
{
    audio.stop (id, at);
    video.stop (id, at);
}

void AppHost::pause (InstanceId id, double at)
{
    audio.pause (id, at);
    video.pause (id, at);
}

void AppHost::resume (InstanceId id, double at)
{
    audio.resume (id, at);
    video.resume (id, at);
}

void AppHost::automate (InstanceId id, const ParamRamp& r)
{
    if (r.param.isLevel())
        audio.automate (id, r);
    else
        video.automate (id, r);
}

void AppHost::devamp (InstanceId id, DevampMode m, double at)
{
    audio.devamp (id, m, at);
    video.devamp (id, m, at);
}

void AppHost::cueEdited (InstanceId id, const Cue& c)
{
    if (c.type == CueType::Audio || c.type == CueType::Video)
        audio.updateLevels (id, audioSetup (c));
    if (c.type == CueType::Video || c.type == CueType::Text)
        video.cueEdited (id, c);
}

std::optional<double> AppHost::finishedAt (InstanceId id)
{
    auto it = kinds.find (id);
    const CueType t = it != kinds.end() ? it->second : CueType::Audio;
    std::optional<double> r;
    if (t == CueType::Audio)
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
