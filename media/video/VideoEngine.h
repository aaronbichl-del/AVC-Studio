// AVC Studio – Video-Engine: laufende Video-, Bild- und Text-Cues verwalten
// Steuerung vom Engine-Thread, Abfrage der Ebenen vom Render-Thread (threadsicher).
// Zeiten sind Sekunden auf der Engine-Uhr (Audio ist Master).
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "CameraSource.h"
#include "MediaProbe.h"
#include "VideoDecoder.h"

#include "avc/Cue.h"
#include "avc/Workspace.h"

#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace avc::media
{
class EngineClock;

class VideoEngine
{
public:
    // clock (optional): finishedAt meldet ein Ende erst, wenn es auf der Uhr erreicht ist
    explicit VideoEngine (const EngineClock* clock = nullptr);
    ~VideoEngine();

    struct Layer
    {
        avc::InstanceId id = 0;
        int layer = 0;
        std::uint64_t startOrder = 0;
        std::string stage;
        VideoFramePtr frame;                          // nullptr bei Text
        std::shared_ptr<const avc::TextParams> text;  // nur bei Text-Cues
        std::uint64_t textVersion = 0;
        avc::Geometry geometry;                       // mit angewandter Automation
        double opacity = 1.0;
        avc::BlendMode blend = avc::BlendMode::Normal;
        avc::VideoEffects effects;
        bool smooth = true;
        int mediaWidth = 0, mediaHeight = 0;
    };

    void setStages (const std::vector<avc::VideoStage>& stages);
    std::string brokenReason (const avc::Cue& cue);
    void prepare (const avc::Cue& cue, double offset);
    void start (avc::InstanceId id, const avc::Cue& cue, double atTime, double offset);
    void stop (avc::InstanceId id, double at);
    void pause (avc::InstanceId id, double at);
    void resume (avc::InstanceId id, double at);
    void automate (avc::InstanceId id, const avc::ParamRamp& ramp);
    void devamp (avc::InstanceId id, avc::DevampMode mode, double at);
    void jumpToSlice (avc::InstanceId id, int slice, bool relative, double at);
    void cueEdited (avc::InstanceId id, const avc::Cue& cue);
    std::optional<double> finishedAt (avc::InstanceId id);
    void stopAllNow ();

    // Ebenen einer Stage zum Zeitpunkt time, sortiert unten → oben
    std::vector<Layer> layersFor (const std::string& stageId, double time);

    // Kopfdaten einer Datei (zwischengespeichert, prüft Änderungen höchstens alle 2 s)
    MediaInfo info (const std::string& path);
    // Trägt Dauer, Größe und Standbild-Kennung in einen Video-Cue ein
    static void applyMediaInfo (avc::Cue& cue, const MediaInfo& info);

    int activeCount () const;
    std::string resolveStage (const std::string& stageId) const; // leer → erste Stage

private:
    struct Instance;
    using DecoderPtr = std::shared_ptr<VideoDecoder>;

    DecoderPtr openDecoder (const avc::Cue& cue, double offset, std::string& error);
    void retire (std::shared_ptr<void> d);
    void retireInstance (Instance& in);
    void collectGarbage (double now);
    static double elapsedAt (const Instance& in, double t);
    static std::optional<double> naturalEnd (const Instance& in);

    const EngineClock* clock;
    mutable std::mutex lock;
    std::vector<avc::VideoStage> stages;
    std::map<avc::InstanceId, std::unique_ptr<Instance>> instances;
    struct Prepared { DecoderPtr decoder; double offset = 0.0; std::string file; std::uint64_t used = 0; };
    std::uint64_t prepareCounter = 0;
    std::map<avc::CueId, Prepared> prepared;
    struct ProbeEntry { MediaInfo info; long long mtime = 0; long long size = 0; double checked = 0.0; };
    std::map<std::string, ProbeEntry> probes;
    std::mutex probeLock;
    std::uint64_t startCounter = 0;
    std::uint64_t textVersions = 0;

    // Dekoder werden in einem eigenen Thread beendet, damit Stop nie blockiert
    std::thread reaper;
    std::mutex reaperLock;
    std::condition_variable reaperWake;
    std::vector<std::shared_ptr<void>> graveyard; // Dekoder und Kameras
    bool reaperQuit = false;
};
} // namespace avc::media
