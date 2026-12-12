// SPDX-License-Identifier: AGPL-3.0-or-later
#include "AudioData.h"

#include <algorithm>
#include <new>
#include <stdexcept>
#include <chrono>

namespace avc::media
{
namespace
{
    juce::File fileOf (const std::string& path) { return juce::File (juce::String::fromUTF8 (path.c_str())); }
}

AudioFileCache::AudioFileCache()
{
    formats.registerBasicFormats();
    worker = std::thread ([this] { workerLoop(); });
}

AudioFileCache::~AudioFileCache()
{
    {
        std::lock_guard<std::mutex> g (lock);
        quit = true;
    }
    wake.notify_all();
    if (worker.joinable())
        worker.join();
}

void AudioFileCache::setFallbackDecoder (AudioDecoderFn fn)
{
    std::lock_guard<std::mutex> g (formatLock);
    fallback = std::move (fn);
}

AudioDataPtr AudioFileCache::decode (const std::string& path, std::string& error)
{
    const juce::File f = fileOf (path);
    if (! f.existsAsFile())
    {
        error = "Datei fehlt";
        return nullptr;
    }

    std::unique_ptr<juce::AudioFormatReader> reader;
    AudioDecoderFn fb;
    {
        std::lock_guard<std::mutex> g (formatLock);
        reader.reset (formats.createReaderFor (f));
        fb = fallback;
    }
    if (reader == nullptr)
    {
        if (fb)
            return fb (path, error);
        error = "Dateiformat wird nicht unterstützt";
        return nullptr;
    }

    // Lange WAV/AIFF: streamen (speicherabgebildet), statt alles in den Speicher zu laden.
    // Nicht von USB-Stick oder Netzlaufwerk: reißt die Verbindung ab, stürzt das Lesen aus dem Abbild ab –
    // solche Dateien (bis 1,5 GB im Speicher) werden ganz geladen.
    const bool removable = (f.isOnRemovableDrive() || ! f.isOnHardDisk())
                           && reader->lengthInSamples * (juce::int64) reader->numChannels * 4 < (juce::int64) 1500 * 1024 * 1024;
    if (! removable && reader->sampleRate > 0 && (double) reader->lengthInSamples / reader->sampleRate >= streamThreshold.load())
    {
        const auto ext = f.getFileExtension().toLowerCase();
        std::unique_ptr<juce::MemoryMappedAudioFormatReader> mapped;
        if (ext == ".wav" || ext == ".wave")
            mapped.reset (juce::WavAudioFormat().createMemoryMappedReader (f));
        else if (ext == ".aif" || ext == ".aiff")
            mapped.reset (juce::AiffAudioFormat().createMemoryMappedReader (f));
        if (mapped != nullptr && mapped->mapEntireFile() && mapped->lengthInSamples > 0)
        {
            auto data = std::make_shared<AudioData>();
            data->path = path;
            data->sampleRate = mapped->sampleRate;
            data->streamFrames = mapped->lengthInSamples;
            data->streamChannels = (int) mapped->numChannels;
            // Anfang vorab in den Speicher holen, damit der Start sofort klingt
            for (juce::int64 i = 0; i < std::min<juce::int64> (mapped->lengthInSamples, (juce::int64) (mapped->sampleRate * 20)); i += 512)
                mapped->touchSample (i);
            data->stream = std::move (mapped);
            return data;
        }
    }
    const juce::int64 frames = reader->lengthInSamples;
    const int channels = (int) reader->numChannels;
    if (channels <= 0 || frames <= 0)
    {
        error = "Datei enthält keine Audiodaten";
        return nullptr;
    }
    if (frames > (juce::int64) std::numeric_limits<int>::max())
    {
        error = "Datei ist zu lang";
        return nullptr;
    }

    auto data = std::make_shared<AudioData>();
    data->path = path;
    data->sampleRate = reader->sampleRate;
    try
    {
        data->samples.setSize (channels, (int) frames);
    }
    catch (const std::bad_alloc&)
    {
        error = "Nicht genug Arbeitsspeicher für diese Datei";
        return nullptr;
    }
    if (! reader->read (&data->samples, 0, (int) frames, 0, true, true))
    {
        error = "Datei konnte nicht gelesen werden";
        return nullptr;
    }
    return data;
}

AudioDataPtr AudioFileCache::loadNow (const std::string& path, std::string& error)
{
    {
        std::lock_guard<std::mutex> g (lock);
        auto it = entries.find (path);
        if (it != entries.end() && it->second.state == State::Ready)
            return it->second.data;
    }
    AudioDataPtr data;
    try { data = decode (path, error); }
    catch (const std::bad_alloc&) { error = "Nicht genug Arbeitsspeicher für diese Datei"; }
    catch (const std::exception& ex) { error = std::string ("Datei kann nicht gelesen werden: ") + ex.what(); }
    catch (...) { error = "Datei kann nicht gelesen werden"; }
    const juce::File f = fileOf (path);
    std::lock_guard<std::mutex> g (lock);
    auto& e = entries[path];
    e.data = data;
    e.state = data ? State::Ready : State::Error;
    e.error = data ? std::string {} : error;
    e.fileTime = f.getLastModificationTime().toMilliseconds();
    e.fileSize = f.getSize();
    return data;
}

AudioDataPtr AudioFileCache::get (const std::string& path)
{
    if (path.empty())
        return nullptr;
    std::lock_guard<std::mutex> g (lock);
    auto& e = entries[path];
    if (e.state == State::Ready)
        return e.data;
    if (e.state == State::Unknown)
    {
        e.state = State::Loading;
        queue.push_back (path);
        wake.notify_one();
    }
    return nullptr;
}

void AudioFileCache::prioritize (const std::string& path)
{
    std::lock_guard<std::mutex> g (lock);
    if (auto it = std::find (queue.begin(), queue.end(), path); it != queue.end())
        std::rotate (queue.begin(), it, it + 1);
}

AudioFileCache::State AudioFileCache::state (const std::string& path, std::string* error) const
{
    std::lock_guard<std::mutex> g (lock);
    auto it = entries.find (path);
    if (it == entries.end())
        return State::Unknown;
    if (error != nullptr)
        *error = it->second.error;
    return it->second.state;
}

bool AudioFileCache::waitIdle (int timeoutMs)
{
    std::unique_lock<std::mutex> g (lock);
    return idle.wait_for (g, std::chrono::milliseconds (timeoutMs), [this] { return queue.empty() && busy == 0; });
}

void AudioFileCache::invalidate (const std::string& path)
{
    std::lock_guard<std::mutex> g (lock);
    auto it = entries.find (path);
    if (it != entries.end() && it->second.state != State::Loading)
        entries.erase (it);
}

void AudioFileCache::retainOnly (const std::vector<std::string>& paths)
{
    std::lock_guard<std::mutex> g (lock);
    for (auto it = entries.begin(); it != entries.end();)
    {
        if (it->second.state != State::Loading && std::find (paths.begin(), paths.end(), it->first) == paths.end())
            it = entries.erase (it);
        else
            ++it;
    }
}

std::size_t AudioFileCache::memoryBytes () const
{
    std::lock_guard<std::mutex> g (lock);
    std::size_t sum = 0;
    for (auto& [p, e] : entries)
        if (e.data && ! e.data->isStreamed())
            sum += (std::size_t) e.data->numFrames() * (std::size_t) e.data->numChannels() * sizeof (float);
    return sum;
}

AudioFileInfo AudioFileCache::probe (const std::string& path)
{
    AudioFileInfo info;
    const juce::File f = fileOf (path);
    if (! f.existsAsFile())
    {
        info.error = "Datei fehlt";
        return info;
    }
    std::unique_ptr<juce::AudioFormatReader> reader;
    {
        std::lock_guard<std::mutex> g (formatLock);
        reader.reset (formats.createReaderFor (f));
    }
    if (reader == nullptr)
    {
        info.error = "Dateiformat wird nicht unterstützt";
        return info;
    }
    info.ok = true;
    info.channels = (int) reader->numChannels;
    info.sampleRate = reader->sampleRate;
    info.duration = reader->sampleRate > 0 ? (double) reader->lengthInSamples / reader->sampleRate : 0.0;
    info.format = reader->getFormatName().toStdString();
    return info;
}

void AudioFileCache::workerLoop ()
{
    for (;;)
    {
        std::string path;
        {
            std::unique_lock<std::mutex> g (lock);
            wake.wait (g, [this] { return quit || ! queue.empty(); });
            if (quit)
                return;
            path = queue.front();
            queue.erase (queue.begin());
            ++busy;
        }
        std::string error;
        AudioDataPtr data;
        // Kein Absturz bei Speichermangel oder kaputten Dateien: der Cue wird als defekt gemeldet
        try { data = decode (path, error); }
        catch (const std::bad_alloc&) { data = nullptr; error = "Nicht genug Arbeitsspeicher für diese Datei"; }
        catch (const std::exception& ex) { data = nullptr; error = std::string ("Datei kann nicht gelesen werden: ") + ex.what(); }
        catch (...) { data = nullptr; error = "Datei kann nicht gelesen werden"; }
        const juce::File f = fileOf (path);
        {
            std::lock_guard<std::mutex> g (lock);
            auto& e = entries[path];
            e.data = data;
            e.state = data ? State::Ready : State::Error;
            e.error = data ? std::string {} : error;
            e.fileTime = f.getLastModificationTime().toMilliseconds();
            e.fileSize = f.getSize();
            --busy;
        }
        idle.notify_all();
    }
}
} // namespace avc::media
