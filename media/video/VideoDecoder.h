// AVC Studio – Video-Dekoder mit eigenem Thread (FFmpeg)
// Der Dekoder folgt einem PlaybackProgram (Start/Ende, Loops, Slices, Devamp) und
// stempelt jedes Bild mit der „Spielzeit“ (Dateisekunden seit Wiedergabebeginn,
// Schleifen eingerechnet). Der Renderer fragt nur nach Spielzeit – Sprünge sind so unsichtbar.
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "avc/Timing.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace avc::media
{
// Ein dekodiertes Bild (RGBA8, Zeilen ohne Lücken, nicht vormultipliziertes Alpha)
struct VideoFrame
{
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;
    double pts = 0.0;      // Dateisekunden
    double stamp = 0.0;    // Spielzeit (Dateisekunden seit Wiedergabebeginn)
    std::uint64_t serial = 0; // eindeutig (für Textur-Caches)
    int compressed = 0;       // ≠ 0: rgba enthält komprimierte Blöcke (hap::Texture: 1 DXT1, 2 DXT5, 3 YCoCg-DXT5)
};
using VideoFramePtr = std::shared_ptr<const VideoFrame>;

class VideoDecoder
{
public:
    VideoDecoder();
    ~VideoDecoder();
    VideoDecoder (const VideoDecoder&) = delete;
    VideoDecoder& operator= (const VideoDecoder&) = delete;

    // Öffnet Datei und Codec (blockiert kurz). Fehlertext deutsch.
    bool open (const std::string& utf8Path, std::string& error);
    // Startet den Dekoder-Thread ab Spielzeit elapsed (Dateisekunden)
    void start (const MediaTiming& timing, double elapsed);

    // Bild mit größtem Stempel ≤ elapsed (nullptr, wenn noch keins da ist). Blockiert nicht nennenswert.
    VideoFramePtr frameFor (double elapsed);
    // Devamp ab Spielzeit elapsed
    void devamp (DevampMode mode, double elapsed);
    // zu einem Slice-Abschnitt springen (relative: gegenüber dem aktuellen)
    void jumpToSlice (int slice, bool relative, double elapsed);
    // Spielzeit, zu der die Wiedergabe endet (< 0 = noch unbekannt)
    double endElapsed () const { return endStamp.load(); }
    // Letztes Bild (für „Hold at end“ und Standbilder)
    VideoFramePtr lastFrame ();

    bool isStill () const { return still; }
    bool hasFailed () const { return failed.load(); }
    static constexpr int kMaxStillSize = 8192; // größere Fotos werden verkleinert
    int width () const { return w; }
    int height () const { return h; }
    double fileDuration () const { return duration; }
    double frameDuration () const { return frameDur; }
    // Für Tests: wartet, bis ein Bild mit Stempel ≥ elapsed vorliegt oder das Ende erreicht ist
    bool waitFor (double elapsed, int timeoutMs);

private:
    struct Impl;
    void threadLoop ();
    bool decodeSegment (PlaybackProgram& prog, double& base, std::uint64_t gen);
    void push (VideoFramePtr f, std::uint64_t gen);
    bool shouldRestart (std::uint64_t gen) const { return generation.load() != gen || quit.load(); }

    std::unique_ptr<Impl> impl;
    std::string path;
    bool still = false;
    VideoFramePtr stillFrame; // nur im Dekoder-Thread benutzt
    int w = 0, h = 0;
    double duration = 0.0, frameDur = 1.0 / 25.0;
    int capacity = 8;

    MediaTiming timing;
    // Verlauf von Devamps und Slice-Sprüngen, zum Nachspielen beim Neuaufsetzen
    struct ProgramEvent
    {
        double at = 0.0;
        DevampMode mode = DevampMode::NextSlice;
        bool jump = false, relative = false;
        int slice = 0;
    };
    std::vector<ProgramEvent> devamps;
    void addEvent (const ProgramEvent& e);
    double restartAt = 0.0;

    std::thread worker;
    mutable std::mutex lock;
    std::condition_variable cv;    // Dekoder wartet auf Platz / Neustart
    std::condition_variable fresh; // neue Bilder (Tests)
    std::deque<VideoFramePtr> ring;
    VideoFramePtr last;
    double consumerAt = 0.0;
    std::atomic<std::uint64_t> generation { 0 };
    std::atomic<bool> quit { false };
    std::atomic<bool> failed { false }; // Dekodieren abgebrochen (Speichermangel o. Ä.)
    std::atomic<double> endStamp { -1.0 };
    std::atomic<std::uint64_t> serials { 1 };
};
} // namespace avc::media
