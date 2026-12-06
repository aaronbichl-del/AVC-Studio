// AVC Studio – Sprachausgabe für Talkback-Ansagen
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Speech.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <cmath>

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX // sonst überdeckt windows.h std::min/std::max
 #endif
 #include <windows.h>
 #include <sapi.h>
 #pragma comment (lib, "sapi.lib")
 #pragma comment (lib, "ole32.lib")
#endif

namespace avc::app
{
namespace
{
// Hinweiston „Ding-Dong“ (wenn keine Sprachausgabe verfügbar ist)
media::AudioDataPtr chime ()
{
    auto d = std::make_shared<media::AudioData>();
    d->sampleRate = 48000.0;
    const int n = (int) (0.9 * d->sampleRate);
    d->samples.setSize (1, n);
    for (int i = 0; i < n; ++i)
    {
        const double t = i / d->sampleRate;
        const double f = t < 0.45 ? 988.0 : 784.0; // H5, G5
        const double local = t < 0.45 ? t : t - 0.45;
        const double env = std::exp (-local * 6.0) * (std::min) (1.0, local * 200.0);
        d->samples.setSample (0, i, (float) (0.35 * env * std::sin (2.0 * juce::MathConstants<double>::pi * f * t)));
    }
    return d;
}

#if JUCE_WINDOWS
// Text über SAPI in eine temporäre WAV-Datei sprechen (deutsche Stimme, wenn installiert)
bool speakToWav (const juce::String& text, const juce::File& wav, std::string& error)
{
    const HRESULT init = CoInitializeEx (nullptr, COINIT_MULTITHREADED);
    bool ok = false;
    ISpVoice* voice = nullptr;
    ISpStream* stream = nullptr;
    if (SUCCEEDED (CoCreateInstance (CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice, (void**) &voice))
        && SUCCEEDED (CoCreateInstance (CLSID_SpStream, nullptr, CLSCTX_ALL, IID_ISpStream, (void**) &stream)))
    {
        WAVEFORMATEX fmt {};
        fmt.wFormatTag = WAVE_FORMAT_PCM;
        fmt.nChannels = 1;
        fmt.nSamplesPerSec = 22050;
        fmt.wBitsPerSample = 16;
        fmt.nBlockAlign = 2;
        fmt.nAvgBytesPerSec = 44100;
        if (SUCCEEDED (stream->BindToFile (wav.getFullPathName().toWideCharPointer(), SPFM_CREATE_ALWAYS, &SPDFID_WaveFormatEx, &fmt, 0))
            && SUCCEEDED (voice->SetOutput (stream, TRUE)))
        {
            ok = SUCCEEDED (voice->Speak (text.toWideCharPointer(), SPF_DEFAULT, nullptr));
            stream->Close();
        }
    }
    if (stream != nullptr) stream->Release();
    if (voice != nullptr) voice->Release();
    if (SUCCEEDED (init)) CoUninitialize();
    if (! ok) error = "Windows-Sprachausgabe nicht verfügbar";
    return ok;
}
#endif
} // namespace

media::AudioDataPtr synthesizeAnnouncement (const juce::String& text, bool& usedSpeech, std::string& error)
{
    usedSpeech = false;
#if JUCE_WINDOWS
    const auto wav = juce::File::createTempFile (".wav");
    if (speakToWav (text, wav, error))
    {
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        std::unique_ptr<juce::AudioFormatReader> reader (fm.createReaderFor (wav));
        if (reader != nullptr && reader->lengthInSamples > 0)
        {
            auto d = std::make_shared<media::AudioData>();
            d->sampleRate = reader->sampleRate;
            d->samples.setSize ((int) reader->numChannels, (int) reader->lengthInSamples);
            reader->read (&d->samples, 0, (int) reader->lengthInSamples, 0, true, true);
            reader.reset();
            wav.deleteFile();
            usedSpeech = true;
            return d;
        }
        error = "Ansage konnte nicht gelesen werden";
    }
    wav.deleteFile();
#else
    juce::ignoreUnused (text);
    error = "Sprachausgabe gibt es nur unter Windows – Hinweiston";
#endif
    return chime();
}
} // namespace avc::app
