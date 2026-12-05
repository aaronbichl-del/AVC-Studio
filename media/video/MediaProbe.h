// AVC Studio – Mediendateien untersuchen (Dauer, Auflösung, Codecs)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <string>

namespace avc::media
{
struct MediaInfo
{
    bool ok = false;
    std::string error;
    double duration = 0.0;     // Sekunden (0 bei Standbildern)
    bool hasVideo = false;
    bool isStill = false;
    int width = 0, height = 0;
    double fps = 0.0;
    std::string videoCodec;
    bool hasAudio = false;
    int audioChannels = 0;
    double audioSampleRate = 0.0;
    int audioStreams = 0;
};

// Untersucht eine Datei (UTF-8-Pfad). Fehlertexte sind deutsch.
MediaInfo probeMedia (const std::string& utf8Path);

constexpr int kMaxVideoDimension = 16000;
} // namespace avc::media
