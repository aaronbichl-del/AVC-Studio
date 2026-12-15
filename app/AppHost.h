// AVC Studio – verbindet die Cue-Engine mit Audio- und Video-Wiedergabe
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "FileStatus.h"
#include "audio/AudioEngine.h"
#include "video/MediaProbe.h"
#include "video/VideoEngine.h"
#include "light/DmxEngine.h"

#include <avc/Engine.h>

#include <functional>
#include <map>
#include <mutex>

namespace avc::app
{
class ShowControl;
class PluginChain;

class AppHost : public MediaHost
{
public:
    AppHost (Workspace& ws, media::AudioEngine& audio, media::AudioFileCache& files, media::VideoEngine& video);

    std::string brokenReason (const Cue&) override;
    void prepare (const Cue&, double offset) override;
    void start (InstanceId, const Cue&, double atTime, double offset) override;
    void stop (InstanceId, double atTime) override;
    void pause (InstanceId, double atTime) override;
    void resume (InstanceId, double atTime) override;
    void automate (InstanceId, const ParamRamp&) override;
    void devamp (InstanceId, DevampMode, double atTime) override;
    void jumpToSlice (InstanceId id, int slice, bool relative, double at) override;
    void cueEdited (InstanceId, const Cue&) override;
    std::optional<double> finishedAt (InstanceId) override;
    bool startDeferred (InstanceId id) override { return waiting.count (id) > 0; }
    // wartende Starts ausführen, sobald ihre Datei geladen ist (aus dem Engine-Takt, unter modelLock)
    void poll (double now);
    void fire (const Cue&, double atTime) override;

    void setShowControl (ShowControl* sc) { control = sc; }
    void setDmx (media::DmxEngine* d) { dmx = d; }
    void setPreviewDmx (media::DmxEngine* d) { previewDmx = d; }

    // Effektketten je Audio-Cue (frei = nur hier gehalten); unter modelLock vom Nachrichtenthread gesetzt
    std::map<CueId, std::vector<std::shared_ptr<PluginChain>>> effectPool;
    std::function<void (const juce::String&)> log;

    // Vorhören/Vorschau ohne Playhead/Engine: Audio über den Vorhör-Patch, Video/Text/Kamera in der Vorschau-Stage, Licht in der Vorschau-Engine
    void audition (InstanceId id, const Cue& c, double atTime);

    // Mediendaten (Kopfdaten) holen; Ergebnis wird je Datei und Änderungszeit zwischengespeichert
    media::MediaInfo probe (const std::string& path);
    // Kopfdaten in den Cue übernehmen (Dauer, Kanäle, Größe); liefert true bei Änderung
    bool refreshMediaInfo (Cue& c);

    // Bekannte Medien vorladen (nach Öffnen/Bearbeiten)
    void preload ();

private:
    media::VoiceSetup audioSetup (const Cue& c) const;
    void scheduleIntegratedFades (InstanceId id, const Cue& c, double atTime, double offset);
    bool videoHasAudio (const Cue& c);

    Workspace& ws;
    media::AudioEngine& audio;
    media::AudioFileCache& files;
    media::VideoEngine& video;
    ShowControl* control = nullptr;
    media::DmxEngine* dmx = nullptr;
    media::DmxEngine* previewDmx = nullptr; // Licht-Vorschau ohne Netzwerkausgabe

    struct ProbeEntry
    {
        juce::int64 time = 0, size = -1;
        media::MediaInfo info;
    };
    std::mutex probeLock;
    std::map<std::string, ProbeEntry> probes;
    std::map<InstanceId, CueType> kinds;

    struct Waiting
    {
        std::shared_ptr<const Cue> cue;
        media::VoiceSetup setup;
        double offset = 0.0;
        bool paused = false;
        std::vector<ParamRamp> ramps; // Fades, die vor dem Start ankamen
        std::vector<std::function<void()>> commands; // Devamp und Slice-Sprung ebenso
    };
    std::map<InstanceId, Waiting> waiting;
    media::FileStatus fileStatus;
};
} // namespace avc::app
