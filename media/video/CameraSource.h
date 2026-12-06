// AVC Studio – Live-Kamera (Camera-Cue): Aufnahmegerät über FFmpeg (Windows: DirectShow, Linux: V4L2)
// Ein Gerät wird nur einmal geöffnet und von allen Cues geteilt, die es zeigen.
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "VideoDecoder.h"

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace avc::media
{
class CameraSource
{
public:
    struct Device
    {
        std::string label;  // Anzeige
        std::string device; // wie in CameraParams::device gespeichert
    };

    // Gerät öffnen bzw. laufende Quelle teilen; öffnet im eigenen Thread (blockiert nicht)
    static std::shared_ptr<CameraSource> acquire (const std::string& device);
    // Angeschlossene Geräte (kann einen Moment dauern) – plus Testbild
    static std::vector<Device> listDevices ();

    explicit CameraSource (std::string device);
    ~CameraSource();

    VideoFramePtr latest () const;
    const std::string& deviceName () const { return device; }
    std::string error () const;
    // Für Tests: wartet auf das n-te Bild
    bool waitForFrames (int n, int timeoutMs) const;

private:
    void run ();
    void runNdi ();
    void runSpout ();
    void runBrowser ();

    std::string device;
    std::thread worker;
    std::atomic<bool> quit { false };
    mutable std::mutex lock;
    VideoFramePtr frame;
    std::string err;
    std::atomic<int> frames { 0 };
};
} // namespace avc::media
