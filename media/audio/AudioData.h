// AVC Studio – Audiodaten im Speicher und Datei-Cache
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <atomic>
#include <condition_variable>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace avc::media
{
// Vollständig dekodierte Audiodatei (float, nicht verschachtelt)
struct AudioData
{
    juce::AudioBuffer<float> samples;  // leer, wenn gestreamt
    double sampleRate = 0.0;
    std::string path;
    // Lange WAV-/AIFF-Dateien werden nicht in den Speicher geladen, sondern direkt aus der
    // (speicherabgebildeten) Datei gelesen
    std::shared_ptr<juce::MemoryMappedAudioFormatReader> stream;
    std::int64_t streamFrames = 0;
    int streamChannels = 0;

    bool isStreamed () const { return stream != nullptr; }
    int numChannels () const { return stream ? streamChannels : samples.getNumChannels(); }
    std::int64_t numFrames () const { return stream ? streamFrames : (std::int64_t) samples.getNumSamples(); }
    double duration () const { return sampleRate > 0.0 ? (double) numFrames() / sampleRate : 0.0; }
};
using AudioDataPtr = std::shared_ptr<const AudioData>;

// Zusätzlicher Dekoder für Formate, die JUCE nicht liest (z. B. FFmpeg für M4A/AAC/MP4/MOV)
using AudioDecoderFn = std::function<AudioDataPtr (const std::string& path, std::string& error)>;

struct AudioFileInfo
{
    bool ok = false;
    std::string error;
    int channels = 0;
    double sampleRate = 0.0;
    double duration = 0.0;
    std::string format;
};

// Lädt Audiodateien im Hintergrund und hält sie im Speicher.
// Threadsicher; get() blockiert nie (wichtig für den Engine-Thread).
class AudioFileCache
{
public:
    AudioFileCache();
    ~AudioFileCache();

    void setFallbackDecoder (AudioDecoderFn fn);

    enum class State { Unknown, Loading, Ready, Error };

    // Liefert die Daten, wenn geladen; startet sonst das Laden im Hintergrund und liefert nullptr
    AudioDataPtr get (const std::string& path);
    // Lädt sofort (blockierend) – für Tests und Werkzeuge
    AudioDataPtr loadNow (const std::string& path, std::string& error);
    State state (const std::string& path, std::string* error = nullptr) const;
    // wartende Datei als nächste laden (ein Cue braucht sie jetzt)
    void prioritize (const std::string& path);
    // Wartet, bis alle angeforderten Dateien geladen sind (Tests, Workspace-Öffnen)
    bool waitIdle (int timeoutMs);
    // Datei neu einlesen (z. B. nach Ersetzen oder wenn sie wieder auftaucht)
    void invalidate (const std::string& path);
    // Gibt Dateien frei, die von keinem Cue mehr benutzt werden
    void retainOnly (const std::vector<std::string>& paths);

    std::size_t memoryBytes () const;
    // Dateien ab dieser Länge (Sekunden) werden gestreamt statt geladen (nur WAV/AIFF)
    void setStreamingThreshold (double seconds) { streamThreshold = seconds; }

    // Schnelle Kopfdaten-Abfrage ohne vollständiges Dekodieren
    AudioFileInfo probe (const std::string& path);

private:
    AudioDataPtr decode (const std::string& path, std::string& error);
    void workerLoop ();

    struct Entry
    {
        State state = State::Unknown;
        AudioDataPtr data;
        std::string error;
        juce::int64 fileTime = 0;
        juce::int64 fileSize = 0;
    };

    juce::AudioFormatManager formats;
    std::mutex formatLock;
    AudioDecoderFn fallback;
    std::atomic<double> streamThreshold { 120.0 };
    mutable std::mutex lock;
    std::condition_variable wake, idle;
    std::map<std::string, Entry> entries;
    std::vector<std::string> queue;
    bool quit = false;
    int busy = 0;
    std::thread worker;
};
} // namespace avc::media
