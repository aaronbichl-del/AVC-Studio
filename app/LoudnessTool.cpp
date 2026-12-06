// AVC Studio – Lautheit angleichen
// SPDX-License-Identifier: AGPL-3.0-or-later
#include "LoudnessTool.h"

#include "ShowController.h"
#include "Theme.h"
#include "audio/AudioData.h"

#include <avc/Loudness.h>

#include <cmath>

namespace avc::ui
{
namespace
{
struct Job
{
    CueId id;
    std::string file, label;
    double lufs = -INFINITY, peak = -INFINITY, trim = 0.0;
    std::string error;
};

// Datei messen: im Speicher liegende Daten direkt, gestreamte Dateien in Blöcken
void measure (media::AudioFileCache& files, Job& j, const std::function<bool()>& cancelled)
{
    std::string err;
    auto data = files.loadNow (j.file, err);
    if (data == nullptr) { j.error = err.empty() ? "Datei nicht lesbar" : err; return; }
    if (data->stream != nullptr)
    {
        const int nc = data->streamChannels;
        LoudnessMeter m (nc, data->sampleRate);
        juce::AudioBuffer<float> buf (nc, 65536);
        for (std::int64_t pos = 0; pos < data->streamFrames && ! cancelled(); pos += buf.getNumSamples())
        {
            const int n = (int) std::min<std::int64_t> (buf.getNumSamples(), data->streamFrames - pos);
            data->stream->read (&buf, 0, n, pos, true, true);
            m.process (buf.getArrayOfReadPointers(), n);
        }
        j.lufs = m.integrated();
        j.peak = m.peakDb();
        return;
    }
    const auto& s = data->samples;
    LoudnessMeter m (s.getNumChannels(), data->sampleRate);
    m.process (s.getArrayOfReadPointers(), s.getNumSamples());
    j.lufs = m.integrated();
    j.peak = m.peakDb();
}

class Worker : public juce::ThreadWithProgressWindow
{
public:
    Worker (app::ShowController& c, std::vector<Job> jobs, double target)
        : juce::ThreadWithProgressWindow (tr ("Lautheit wird gemessen …"), true, true), controller (c), jobs (std::move (jobs)), target (target) {}

    void run () override
    {
        for (size_t i = 0; i < jobs.size() && ! threadShouldExit(); ++i)
        {
            setProgress ((double) i / (double) jobs.size());
            setStatusMessage (juce::String::fromUTF8 (jobs[i].label.c_str()));
            measure (controller.files(), jobs[i], [this] { return threadShouldExit(); });
            jobs[i].trim = loudnessTrim (jobs[i].lufs, target, jobs[i].peak);
        }
    }

    void threadComplete (bool cancelled) override
    {
        if (cancelled) { delete this; return; }
        int changed = 0;
        controller.edit (tr ("Lautheit angleichen"), [&] (Workspace& w)
        {
            for (auto& j : jobs)
                if (j.error.empty() && std::isfinite (j.lufs))
                    if (Cue* c = w.find (j.id)) { c->audio.trimDb = std::round (j.trim * 10.0) / 10.0; ++changed; }
        });
        juce::String report;
        for (auto& j : jobs)
        {
            report << juce::String::fromUTF8 (j.label.c_str()) << ":  ";
            if (! j.error.empty()) report << juce::String::fromUTF8 (j.error.c_str());
            else if (! std::isfinite (j.lufs)) report << tr ("still – unverändert");
            else
                report << juce::String (j.lufs, 1) << " LUFS, Spitze " << juce::String (j.peak, 1) << tr (" dBFS  →  Trim ")
                       << (j.trim >= 0 ? "+" : "") << juce::String (j.trim, 1) << " dB"
                       << (j.trim < target - j.lufs - 0.05 ? tr ("  (durch Spitze begrenzt)") : juce::String());
            report << "\n";
        }
        controller.log (tr ("Lautheit angeglichen auf ") + juce::String (target, 1) + " LUFS: " + juce::String (changed) + tr (" Cues"));
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon,
            tr ("Lautheit angeglichen (Ziel ") + juce::String (target, 1) + " LUFS)", report);
        delete this;
    }

private:
    app::ShowController& controller;
    std::vector<Job> jobs;
    double target;
};
} // namespace

void runLoudnessMatch (app::ShowController& c, std::vector<CueId> cues)
{
    std::vector<Job> jobs;
    {
        app::ShowController::Guard g (c.modelLock());
        auto add = [&] (const Cue& x)
        {
            if (x.type != CueType::Audio || x.audio.file.empty()) return;
            jobs.push_back ({ x.id, x.audio.file, x.number.empty() ? x.displayName() : x.number + "  " + x.displayName() });
        };
        if (cues.empty()) c.workspace().forEach ([&] (Cue& x) { add (x); });
        else
            for (auto& id : cues)
                if (const Cue* x = c.workspace().find (id))
                {
                    add (*x);
                    if (x->type == CueType::Group) // Gruppen: alle enthaltenen Audio-Cues
                        for (auto& ch : x->children) add (*ch);
                }
    }
    if (jobs.empty())
    {
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, tr ("Lautheit angleichen"), tr ("Keine Audio-Cues ausgewählt."));
        return;
    }
    auto* w = new juce::AlertWindow (tr ("Lautheit angleichen"),
        juce::String (jobs.size()) + tr (" Audio-Cues werden gemessen (EBU R 128) und ihr Trim so gesetzt, dass sie gleich laut klingen. "
                                         "Die Spitze bleibt unter −1 dBFS."), juce::MessageBoxIconType::NoIcon);
    w->addTextEditor ("target", "-23", tr ("Ziel-Lautheit (LUFS)"));
    w->addButton (tr ("Messen und angleichen"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    w->addButton (tr ("Abbrechen"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    w->enterModalState (true, juce::ModalCallbackFunction::create ([&c, w, jobs] (int result) mutable
    {
        if (result != 1) return;
        const double target = juce::jlimit (-60.0, 0.0, w->getTextEditorContents ("target").replaceCharacter (',', '.').replace (juce::String::fromUTF8 ("−"), "-").getDoubleValue());
        (new Worker (c, std::move (jobs), target))->launchThread();
    }), true);
}
} // namespace avc::ui
