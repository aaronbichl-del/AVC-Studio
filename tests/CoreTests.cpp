// AVC Studio – Tests des Cue-Kerns (ohne JUCE)
// SPDX-License-Identifier: AGPL-3.0-or-later
#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <avc/Avantis.h>
#include <avc/Gel.h>
#include <avc/Stability.h>
#include <avc/LightCapture.h>
#include <doctest/doctest.h>

#include "avc/Engine.h"
#include "avc/CueTools.h"
#include "avc/CueProperties.h"
#include "avc/CueEdit.h"
#include "avc/CueSheet.h"
#include "avc/Loudness.h"
#include "avc/Rehearsal.h"
#include "avc/MidiFilePlayback.h"
#include "avc/Osc.h"
#include "avc/StageMath.h"
#include "avc/LightLibrary.h"
#include "avc/LightCommand.h"
#include "avc/ObjectAudio.h"
#include "avc/Timecode.h"
#include "avc/Schedule.h"
#include "avc/Macro.h"
#include "avc/SessionState.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>

using namespace avc;

namespace
{
struct FakeHost : MediaHost
{
    bool deferred = false;
    bool startDeferred (InstanceId) override { return deferred; }
    struct Run
    {
        std::string number;
        double startAt = -1, offset = 0, stopAt = -1, pauseAt = -1, resumeAt = -1;
        std::vector<ParamRamp> ramps;
        std::vector<DevampMode> devamps;
    };
    std::map<InstanceId, Run> runs;
    std::map<InstanceId, double> finished;
    std::set<std::string> broken; // Cue-Nummern

    std::string brokenReason (const Cue& c) override { return broken.count (c.number) ? "Datei fehlt" : ""; }
    void start (InstanceId id, const Cue& c, double at, double offset) override { Run r; r.number = c.number; r.startAt = at; r.offset = offset; runs[id] = r; }
    void stop (InstanceId id, double at) override { runs[id].stopAt = at; }
    void pause (InstanceId id, double at) override { runs[id].pauseAt = at; }
    void resume (InstanceId id, double at) override { runs[id].resumeAt = at; }
    void automate (InstanceId id, const ParamRamp& r) override { runs[id].ramps.push_back (r); }
    void devamp (InstanceId id, DevampMode m, double) override { runs[id].devamps.push_back (m); }
    std::optional<double> finishedAt (InstanceId id) override
    {
        auto it = finished.find (id);
        if (it != finished.end()) return it->second;
        return std::nullopt;
    }

    std::vector<const Run*> started (const std::string& number) const
    {
        std::vector<const Run*> v;
        for (auto& [id, r] : runs)
            if (r.number == number) v.push_back (&r);
        return v;
    }
    const Run* first (const std::string& number) const
    {
        auto v = started (number);
        return v.empty() ? nullptr : v.front();
    }
    InstanceId idOf (const std::string& number) const
    {
        for (auto& [id, r] : runs)
            if (r.number == number) return id;
        return 0;
    }
};

Cue* addAudio (Cue& parent, const std::string& number, double duration)
{
    auto c = makeCue (CueType::Audio);
    c->number = number;
    c->audio.file = "/media/" + number + ".wav";
    c->audio.timing.fileDuration = duration;
    return parent.addChild (std::move (c));
}

Cue* add (Cue& parent, CueType t, const std::string& number)
{
    auto c = makeCue (t);
    c->number = number;
    return parent.addChild (std::move (c));
}

struct Rig
{
    Workspace ws;
    FakeHost host;
    std::unique_ptr<Engine> engine;
    Cue& list;
    double now = 0.0;
    std::vector<std::string> logs;

    Rig() : list (*ws.lists.front()) {}

    Engine& e ()
    {
        if (! engine)
        {
            engine = std::make_unique<Engine> (ws, host);
            engine->setLookahead (0.0);
            engine->setLogger ([this] (const std::string& m) { logs.push_back (m); });
        }
        return *engine;
    }
    void run (double until, double step = 0.001)
    {
        while (now < until - 1e-9)
        {
            now += step;
            e().tick (now);
        }
    }
    void go () { e().go (list.id, now); }
    std::string playheadNumber () { auto* c = ws.find (e().playhead (list.id)); return c ? c->number : ""; }
};
} // namespace

// ============================================================== Zeitrechnung

TEST_CASE ("Kurven beginnen bei 0 und enden bei 1")
{
    for (auto c : { FadeCurve::Linear, FadeCurve::SCurve, FadeCurve::Sharp, FadeCurve::Slow })
    {
        CHECK (shapeCurve (c, 0.0) == doctest::Approx (0.0));
        CHECK (shapeCurve (c, 1.0) == doctest::Approx (1.0));
        CHECK (shapeCurve (c, 0.5) > 0.0);
        CHECK (shapeCurve (c, 0.5) < 1.0);
    }
    CHECK (shapeCurve (FadeCurve::SCurve, 0.5) == doctest::Approx (0.5));
}

TEST_CASE ("Pegelrampe nach −∞ endet exakt stumm")
{
    ParamRamp r;
    r.param = { ParamId::Kind::MainLevel };
    r.to = kSilentDb;
    r.startTime = 1.0;
    r.duration = 2.0;
    r.curve = FadeCurve::Linear;
    CHECK (evaluateRamp (r, 0.0, 0.5) == doctest::Approx (0.0));
    CHECK (evaluateRamp (r, 0.0, 2.0) == doctest::Approx (kMinFadeDb / 2));
    CHECK (std::isinf (evaluateRamp (r, 0.0, 3.0)));
}

TEST_CASE ("Automation: neue Rampe startet beim aktuellen Wert der alten")
{
    AutomatedValue v;
    v.reset (0.0);
    ParamRamp a;
    a.param = { ParamId::Kind::Opacity };
    a.to = 1.0; a.startTime = 0.0; a.duration = 2.0; a.curve = FadeCurve::Linear;
    v.applyRamp (a);
    CHECK (v.valueAt (1.0) == doctest::Approx (0.5));
    ParamRamp b = a;
    b.to = 0.0; b.startTime = 1.0; b.duration = 1.0;
    v.applyRamp (b);
    CHECK (v.valueAt (1.0) == doctest::Approx (0.5));
    CHECK (v.valueAt (1.5) == doctest::Approx (0.25));
    CHECK (v.valueAt (5.0) == doctest::Approx (0.0));
    // relative Rampe
    ParamRamp c = a;
    c.relative = true; c.to = 0.3; c.startTime = 6.0; c.duration = 0.0;
    v.applyRamp (c);
    CHECK (v.valueAt (6.0) == doctest::Approx (0.3));
}

TEST_CASE ("Mediendauer: Start, Ende, Wiederholungen, Rate, Slices")
{
    MediaTiming t;
    t.fileDuration = 10.0;
    CHECK (t.actionDuration() == doctest::Approx (10.0));
    t.startTime = 2.0; t.endTime = 8.0;
    CHECK (t.actionDuration() == doctest::Approx (6.0));
    t.playCount = 3;
    CHECK (t.actionDuration() == doctest::Approx (18.0));
    t.rate = 2.0;
    CHECK (t.actionDuration() == doctest::Approx (9.0));
    t.playCount = -1;
    CHECK (std::isinf (t.actionDuration()));
    t.playCount = 1; t.rate = 1.0;
    t.sliceMarkers = { 4.0, 6.0 };
    t.sliceCounts = { 1, 3, 1 }; // 2 s + 3×2 s + 2 s
    CHECK (t.actionDuration() == doctest::Approx (10.0));
    t.sliceCounts = { 1, 0, 1 };
    CHECK (t.actionDuration() == doctest::Approx (4.0));
    t.sliceCounts = { 1, -1, 1 };
    CHECK (std::isinf (t.actionDuration()));
    CHECK (t.validate().empty());
    t.sliceCounts = { 0, 0, 0 };
    CHECK_FALSE (t.validate().empty());
}

TEST_CASE ("Wiedergabeprogramm folgt Slices und Devamp")
{
    MediaTiming t;
    t.fileDuration = 10.0;
    t.sliceMarkers = { 4.0, 6.0 };
    t.sliceCounts = { 1, -1, 1 };
    PlaybackProgram p;
    p.setup (t);
    std::vector<std::pair<double, double>> reads;
    auto rec = [&] (double a, double len) { reads.push_back ({ a, len }); };
    p.advance (5.0, rec); // 0–4, dann 4–5
    CHECK (p.position() == doctest::Approx (5.0));
    CHECK (p.segmentIndex() == 1);
    p.advance (3.0, rec); // 5–6, 4–6 → zurück an den Slice-Anfang
    CHECK (p.position() == doctest::Approx (4.0));
    CHECK (p.segmentIndex() == 1); // Endlosschleife
    p.devamp (DevampMode::NextSlice);
    p.advance (1.0, rec); // aktuelle Runde 4–5 … läuft noch bis 6
    CHECK (p.segmentIndex() == 1);
    p.advance (1.5, rec); // 5–6, dann 6–6.5 im letzten Abschnitt
    CHECK (p.segmentIndex() == 2);
    CHECK (p.position() == doctest::Approx (6.5));
    p.advance (10.0, rec);
    CHECK (p.finished());

    PlaybackProgram q;
    t.sliceCounts = { 1, 2, 1 };
    q.setup (t);
    CHECK (q.seek (7.0)); // 4 s Slice 0, 2 s Slice 1, 1 s in Runde 2
    CHECK (q.segmentIndex() == 1);
    CHECK (q.position() == doctest::Approx (5.0));
    CHECK_FALSE (q.seek (20.0));
}

// ============================================================== Engine

TEST_CASE ("GO startet den Standby-Cue und rückt den Playhead weiter")
{
    Rig f;
    addAudio (f.list, "1", 5.0);
    addAudio (f.list, "2", 5.0);
    f.e();
    CHECK (f.playheadNumber() == "1");
    f.go();
    REQUIRE (f.host.first ("1") != nullptr);
    CHECK (f.host.first ("1")->startAt == doctest::Approx (0.0));
    CHECK (f.playheadNumber() == "2");
    f.run (1.0);
    f.go();
    CHECK (f.host.first ("2")->startAt == doctest::Approx (1.0));
    CHECK (f.playheadNumber() == "");
}

TEST_CASE ("Pre-Wait verzögert die Aktion, Vorlauf liefert den genauen Zeitpunkt")
{
    Rig f;
    addAudio (f.list, "1", 5.0)->preWait = 0.5;
    f.e().setLookahead (0.05);
    f.go();
    CHECK (f.host.first ("1") == nullptr);
    f.run (0.46, 0.003);
    REQUIRE (f.host.first ("1") != nullptr);
    CHECK (f.host.first ("1")->startAt == doctest::Approx (0.5)); // genauer Zeitpunkt, obwohl früher gemeldet
    CHECK (f.now < 0.5);
}

TEST_CASE ("Auto-Continue und Auto-Follow: Zeiten und Playhead")
{
    Rig f;
    auto* a = addAudio (f.list, "1", 4.0);
    a->continueMode = ContinueMode::AutoContinue;
    a->postWait = 1.5;
    auto* b = addAudio (f.list, "2", 3.0);
    b->continueMode = ContinueMode::AutoFollow;
    b->preWait = 0.25;
    addAudio (f.list, "3", 2.0);
    addAudio (f.list, "4", 2.0);
    f.go();
    CHECK (f.playheadNumber() == "4"); // 2 und 3 laufen automatisch mit
    f.run (6.0);
    REQUIRE (f.host.first ("2") != nullptr);
    CHECK (f.host.first ("2")->startAt == doctest::Approx (1.75)); // 1.5 Post-Wait + 0.25 Pre-Wait
    REQUIRE (f.host.first ("3") != nullptr);
    CHECK (f.host.first ("3")->startAt == doctest::Approx (4.75));  // Ende von 2
    CHECK (f.host.first ("4") == nullptr);
}

TEST_CASE ("Deaktivierte und kaputte Cues spielen nicht, die Kette läuft weiter")
{
    Rig f;
    auto* a = addAudio (f.list, "1", 4.0);
    a->armed = false;
    a->continueMode = ContinueMode::AutoFollow;
    auto* b = addAudio (f.list, "2", 4.0);
    b->continueMode = ContinueMode::AutoContinue;
    addAudio (f.list, "3", 1.0);
    f.host.broken.insert ("2");
    f.go();
    f.run (0.1);
    CHECK (f.host.first ("1") == nullptr);
    CHECK (f.host.first ("2") == nullptr);
    REQUIRE (f.host.first ("3") != nullptr);
    CHECK (f.logs.size() == 1);
}

TEST_CASE ("Erneuter Start: Standard ignoriert, Parallel startet zweite Instanz, Pause wird fortgesetzt")
{
    Rig f;
    auto* a = addAudio (f.list, "1", 10.0);
    f.e().startCue (a->id, 0.0);
    f.e().startCue (a->id, 0.5);
    CHECK (f.host.started ("1").size() == 1);
    a->secondTrigger = SecondTrigger::Parallel;
    f.e().startCue (a->id, 0.6);
    CHECK (f.host.started ("1").size() == 2);
    f.e().pauseCue (a->id, 1.0);
    CHECK (f.e().status (*a, 1.0) == CueStatus::Paused);
    a->secondTrigger = SecondTrigger::DoNothing;
    f.e().startCue (a->id, 2.0);
    CHECK (f.e().status (*a, 2.0) == CueStatus::Running);
    CHECK (f.host.started ("1").size() == 2);
}

TEST_CASE ("Pause verschiebt alle Wartezeiten")
{
    Rig f;
    auto* a = addAudio (f.list, "1", 10.0);
    a->continueMode = ContinueMode::AutoContinue;
    a->postWait = 2.0;
    addAudio (f.list, "2", 1.0);
    f.go();
    f.run (1.0);
    f.e().pauseCue (a->id, f.now);
    f.run (4.0);
    CHECK (f.host.first ("2") == nullptr);
    f.e().resumeCue (a->id, f.now);
    f.run (5.5);
    REQUIRE (f.host.first ("2") != nullptr);
    CHECK (f.host.first ("2")->startAt == doctest::Approx (5.0)); // 2 s Post-Wait + 3 s Pause
    CHECK (f.host.first ("1")->pauseAt == doctest::Approx (1.0));
    CHECK (f.host.first ("1")->resumeAt == doctest::Approx (4.0));
}

TEST_CASE ("Fade-Cue übergibt Rampen und stoppt das Ziel auf Wunsch")
{
    Rig f;
    auto* a = addAudio (f.list, "1", 60.0);
    a->continueMode = ContinueMode::AutoContinue;
    auto* fade = add (f.list, CueType::Fade, "2");
    fade->target = a->id;
    fade->preWait = 1.0;
    fade->fade.duration = 3.0;
    fade->fade.stopTargetWhenDone = true;
    fade->fade.targets.push_back ({ { ParamId::Kind::MainLevel }, kSilentDb });
    f.go();
    f.run (2.0);
    auto* run = f.host.first ("1");
    REQUIRE (run != nullptr);
    REQUIRE (run->ramps.size() == 1);
    CHECK (run->ramps[0].startTime == doctest::Approx (1.0));
    CHECK (run->ramps[0].duration == doctest::Approx (3.0));
    CHECK (run->stopAt < 0.0);
    f.run (4.1);
    CHECK (run->stopAt == doctest::Approx (4.0));
    CHECK_FALSE (f.e().anyActive());
}

TEST_CASE ("Panik blendet aus und stoppt, doppelte Panik stoppt sofort")
{
    Rig f;
    f.ws.settings.panicDuration = 2.0;
    auto* a = addAudio (f.list, "1", 60.0);
    auto* b = addAudio (f.list, "2", 60.0);
    b->preWait = 10.0;
    f.e().startCue (a->id, 0.0);
    f.e().startCue (b->id, 0.0);
    f.run (1.0);
    f.e().panic (f.now);
    CHECK_FALSE (f.e().isActive (*b)); // wartender Cue fällt sofort weg
    auto* run = f.host.first ("1");
    REQUIRE (run->ramps.size() == 2);
    CHECK (std::isinf (run->ramps[0].to));
    f.run (2.0);
    CHECK (run->stopAt < 0.0);
    f.e().panic (f.now);
    CHECK (run->stopAt == doctest::Approx (2.0));
    CHECK_FALSE (f.e().anyActive());
}

TEST_CASE ("Gruppe Start First And Enter: Playhead betritt die Gruppe")
{
    Rig f;
    auto* g = add (f.list, CueType::Group, "G");
    addAudio (*g, "1", 2.0);
    addAudio (*g, "2", 2.0);
    addAudio (f.list, "3", 2.0);
    f.e();
    f.go();
    CHECK (f.host.first ("1") != nullptr);
    CHECK (f.playheadNumber() == "2");
    f.run (0.5);
    f.go();
    CHECK (f.host.first ("2") != nullptr);
    CHECK (f.playheadNumber() == "3");
    CHECK (f.e().status (*g, f.now) == CueStatus::Running);
}

TEST_CASE ("Gruppe Start First: Kinder per Continue, Playhead springt hinter die Gruppe")
{
    Rig f;
    auto* g = add (f.list, CueType::Group, "G");
    g->group.mode = GroupMode::StartFirst;
    g->continueMode = ContinueMode::AutoFollow;
    auto* c1 = addAudio (*g, "1", 2.0);
    c1->continueMode = ContinueMode::AutoFollow;
    addAudio (*g, "2", 3.0);
    addAudio (f.list, "3", 1.0);
    addAudio (f.list, "4", 1.0);
    f.go();
    CHECK (f.playheadNumber() == "4");
    f.run (2.5);
    CHECK (f.host.first ("2")->startAt == doctest::Approx (2.0));
    f.host.finished[f.host.idOf ("1")] = 2.0;
    f.run (5.5);
    f.host.finished[f.host.idOf ("2")] = 5.0;
    f.run (6.0);
    REQUIRE (f.host.first ("3") != nullptr);
    CHECK (f.host.first ("3")->startAt == doctest::Approx (5.0)); // Gruppe folgt nach dem letzten Kind
}

TEST_CASE ("Gruppe Timeline startet alle Kinder mit ihrem Pre-Wait")
{
    Rig f;
    auto* g = add (f.list, CueType::Group, "G");
    g->group.mode = GroupMode::Timeline;
    addAudio (*g, "1", 2.0)->preWait = 1.0;
    auto* c2 = addAudio (*g, "2", 2.0);
    c2->continueMode = ContinueMode::AutoContinue; // wird ignoriert
    addAudio (*g, "3", 2.0)->preWait = 0.5;
    f.go();
    f.run (1.5);
    CHECK (f.host.first ("1")->startAt == doctest::Approx (1.0));
    CHECK (f.host.first ("2")->startAt == doctest::Approx (0.0));
    CHECK (f.host.first ("3")->startAt == doctest::Approx (0.5));
    CHECK (f.host.started ("3").size() == 1);
    CHECK (g->actionDuration() == doctest::Approx (3.0));
}

TEST_CASE ("Gruppe Start Random spielt jedes Kind einmal, bevor sich eines wiederholt")
{
    Rig f;
    auto* g = add (f.list, CueType::Group, "G");
    g->group.mode = GroupMode::StartRandom;
    for (int i = 1; i <= 4; ++i) addAudio (*g, std::to_string (i), 0.01);
    f.e().setRandomSeed (42);
    for (int round = 0; round < 4; ++round)
    {
        f.e().startCue (g->id, f.now);
        f.run (f.now + 0.05);
        for (auto& [id, r] : f.host.runs) f.host.finished[id] = r.startAt + 0.01;
        f.run (f.now + 0.05);
    }
    for (int i = 1; i <= 4; ++i)
        CHECK (f.host.started (std::to_string (i)).size() == 1);
}

TEST_CASE ("Playlist spielt nacheinander, mit Crossfade überlappend")
{
    Rig f;
    auto* g = add (f.list, CueType::Group, "P");
    g->group.mode = GroupMode::Playlist;
    g->group.crossfade = 1.0;
    addAudio (*g, "1", 5.0);
    addAudio (*g, "2", 5.0);
    addAudio (*g, "3", 5.0);
    f.go();
    f.run (4.5);
    REQUIRE (f.host.first ("2") != nullptr);
    CHECK (f.host.first ("2")->startAt == doctest::Approx (4.0));
    auto* r1 = f.host.first ("1");
    REQUIRE (! r1->ramps.empty());
    CHECK (r1->ramps[0].startTime == doctest::Approx (4.0));
    auto* r2 = f.host.first ("2");
    REQUIRE (r2->ramps.size() == 2);
    CHECK (r2->ramps[0].hasFrom);
    CHECK (std::isinf (r2->ramps[0].from));
    f.host.finished[f.host.idOf ("1")] = 5.0;
    f.run (8.5);
    CHECK (f.host.first ("3")->startAt == doctest::Approx (8.0));
    f.host.finished[f.host.idOf ("2")] = 9.0;
    f.run (13.5);
    f.host.finished[f.host.idOf ("3")] = 13.0;
    f.run (14.0);
    CHECK_FALSE (f.e().isActive (*g));
    CHECK (g->actionDuration() == doctest::Approx (13.0));
}

TEST_CASE ("Steuer-Cues: GoTo, Arm/Disarm, Target, Load, Devamp, Stop, Start")
{
    Rig f;
    auto* a = addAudio (f.list, "1", 10.0);
    auto* b = addAudio (f.list, "2", 10.0);
    auto* c = addAudio (f.list, "3", 10.0);
    auto* goTo = add (f.list, CueType::GoTo, "10");
    goTo->target = c->id;
    auto* disarm = add (f.list, CueType::Disarm, "11");
    disarm->target = b->id;
    auto* tgt = add (f.list, CueType::Target, "12");
    auto* start = add (f.list, CueType::Start, "13");
    start->target = a->id;
    tgt->target = start->id;
    tgt->control.newTarget = c->id;
    auto* load = add (f.list, CueType::Load, "14");
    load->target = c->id;
    load->control.loadTime = 3.0;
    auto* dev = add (f.list, CueType::Devamp, "15");
    dev->target = c->id;
    auto* stop = add (f.list, CueType::Stop, "16");
    stop->target = c->id;

    f.e().startCue (goTo->id, 0.0);
    CHECK (f.playheadNumber() == "3");
    f.e().startCue (disarm->id, 0.0);
    CHECK_FALSE (b->armed);
    f.e().startCue (tgt->id, 0.0);
    f.e().startCue (load->id, 0.0);
    CHECK (f.e().status (*c, 0.0) == CueStatus::Loaded);
    f.e().startCue (start->id, 1.0); // Ziel umgelenkt auf Cue 3
    CHECK (f.host.first ("1") == nullptr);
    REQUIRE (f.host.first ("3") != nullptr);
    CHECK (f.host.first ("3")->offset == doctest::Approx (3.0));
    f.e().startCue (dev->id, 2.0);
    CHECK (f.host.first ("3")->devamps.size() == 1);
    f.e().startCue (stop->id, 2.5);
    CHECK (f.host.first ("3")->stopAt == doctest::Approx (2.5));
}

TEST_CASE ("Endlosschleife ohne Wartezeit wird erkannt und abgebrochen")
{
    Rig f;
    auto* a = add (f.list, CueType::Memo, "1");
    a->continueMode = ContinueMode::AutoContinue;
    auto* s = add (f.list, CueType::Start, "2");
    s->target = a->id;
    f.go();
    f.run (0.01);
    CHECK_FALSE (f.logs.empty());
    CHECK_FALSE (f.e().anyActive());
}

TEST_CASE ("Gelöschte Cues werden beim Rebind gestoppt")
{
    Rig f;
    auto* a = addAudio (f.list, "1", 10.0);
    f.go();
    const InstanceId id = f.host.idOf ("1");
    f.list.removeChild (a);
    f.e().rebind (1.0);
    CHECK (f.host.runs[id].stopAt == doctest::Approx (1.0));
    CHECK_FALSE (f.e().anyActive());
}

// ============================================================== Workspace

TEST_CASE ("Nummerierung: nächste freie Nummer")
{
    Workspace ws;
    auto& l = *ws.lists.front();
    CHECK (ws.nextNumber (nullptr) == "1");
    addAudio (l, "1", 1)->number = "1";
    auto* c2 = addAudio (l, "2", 1);
    CHECK (ws.nextNumber (c2) == "3");
    auto* c1 = ws.findByNumber ("1");
    CHECK (ws.nextNumber (c1) == "1.1");
    addAudio (l, "1.1", 1);
    CHECK (ws.nextNumber (c1) == "1.2");
    CHECK (Workspace::formatNumber (2.50) == "2.5");
}

TEST_CASE ("Workspace speichern und laden: alles bleibt erhalten, Pfade relativ")
{
    namespace fs = std::filesystem;
    const auto dir = fs::temp_directory_path() / "avc-test-ws";
    fs::create_directories (dir / "Audio");
    const std::string file = (dir / "Show.avcs").string();

    Workspace ws;
    auto& l = *ws.lists.front();
    auto* a = addAudio (l, "1", 12.5);
    a->audio.file = (dir / "Audio" / "Donner äöü.wav").string();
    a->audio.mainDb = -6.0;
    a->audio.outputDb = { 0.0, kSilentDb };
    a->audio.crosspoints = { { 0, 1, -3.0 } };
    a->audio.timing.sliceMarkers = { 2.0, 4.0 };
    a->audio.timing.sliceCounts = { 1, -1, 1 };
    a->name = "Gewitter";
    a->notes = "Zeile 1\nZeile 2";
    a->color = { 200, 30, 30, 255 };
    a->continueMode = ContinueMode::AutoFollow;
    auto* g = add (l, CueType::Group, "2");
    g->group.mode = GroupMode::Playlist;
    g->group.crossfade = 2.0;
    auto* v = add (*g, CueType::Video, "2.1");
    v->video.file = "/elsewhere/clip.mov";
    v->video.geometry.rotateZ = 45.0;
    v->video.blend = BlendMode::Screen;
    auto* fd = add (l, CueType::Fade, "3");
    fd->target = a->id;
    fd->fade.targets.push_back ({ { ParamId::Kind::Crosspoint, 0, 1 }, -12.0 });
    fd->fade.targets.push_back ({ { ParamId::Kind::Opacity }, 0.0 });
    auto* t = add (l, CueType::Text, "4");
    t->text.text = "Willkommen";
    t->text.duration = 8.0;
    t->memos = { "Licht 12", "", "Vorhang" };
    ws.settings.memoColumns = { "Licht", "Ton", "Bühne" };
    ScheduleEntry se;
    se.id = "s1";
    se.name = "Abendvorstellung";
    se.time = 19.5 * 3600.0;
    se.dates = { 20261224, 20261231 };
    ws.settings.schedule.push_back (se);
    ScheduleEntry wk;
    wk.id = "s2";
    wk.rule = ScheduleEntry::Rule::Weekly;
    wk.weekdays = 0x60;
    wk.from = 20260101;
    wk.exceptions = { 20261226 };
    wk.cue = t->id;
    ws.settings.schedule.push_back (wk);
    ws.addList (CueType::CueCart);

    std::string err;
    REQUIRE (ws.save (file, err));
    std::string json = ws.toJson();
    CHECK (json.find ("\"Audio/Donner") != std::string::npos);
    CHECK (json.find ("/elsewhere/clip.mov") != std::string::npos);

    Workspace w2 (false);
    REQUIRE (w2.load (file, err));
    REQUIRE (w2.lists.size() == 2);
    auto* a2 = w2.find (a->id);
    REQUIRE (a2 != nullptr);
    CHECK (a2->audio.file == a->audio.file);
    CHECK (a2->audio.mainDb == doctest::Approx (-6.0));
    CHECK (std::isinf (a2->audio.outputDb[1]));
    CHECK (a2->audio.crosspoints.size() == 1);
    CHECK (a2->audio.timing.sliceCounts[1] == -1);
    CHECK (a2->notes == a->notes);
    CHECK (a2->color == a->color);
    CHECK (a2->continueMode == ContinueMode::AutoFollow);
    auto* g2 = w2.find (g->id);
    REQUIRE (g2 != nullptr);
    CHECK (g2->group.mode == GroupMode::Playlist);
    REQUIRE (g2->children.size() == 1);
    CHECK (g2->children[0]->video.blend == BlendMode::Screen);
    CHECK (g2->children[0]->parent == g2);
    auto* fd2 = w2.find (fd->id);
    CHECK (fd2->fade.targets.size() == 2);
    CHECK (fd2->fade.targets[0].param == ParamId { ParamId::Kind::Crosspoint, 0, 1 });
    CHECK (w2.find (t->id)->text.duration == doctest::Approx (8.0));
    CHECK (w2.find (t->id)->memos == std::vector<std::string> { "Licht 12", "", "Vorhang" });
    CHECK (w2.find (t->id)->clone (true)->memos.size() == 3);
    CHECK (w2.settings.memoColumns.size() == 3);
    REQUIRE (w2.settings.schedule.size() == 2);
    CHECK (w2.settings.schedule[0].dates == std::set<DayKey> { 20261224, 20261231 });
    CHECK (w2.settings.schedule[0].name == "Abendvorstellung");
    CHECK (w2.settings.schedule[1].rule == ScheduleEntry::Rule::Weekly);
    CHECK (w2.settings.schedule[1].weekdays == 0x60);
    CHECK (w2.settings.schedule[1].exceptions.count (20261226) == 1);
    CHECK (w2.settings.schedule[1].cue == t->id);
    CHECK (w2.toJson() == json);

    // zweites Speichern legt eine Sicherung an
    REQUIRE (w2.save (file, err));
    CHECK (fs::exists (file + ".bak"));
    fs::remove_all (dir);
}

TEST_CASE ("Fehlerhafte Dateien werden abgelehnt, der Workspace bleibt unverändert")
{
    Workspace ws;
    addAudio (*ws.lists.front(), "1", 1);
    std::string err;
    CHECK_FALSE (ws.fromJson ("{kaputt", err));
    CHECK_FALSE (err.empty());
    CHECK_FALSE (ws.fromJson ("{\"format\":\"anders\"}", err));
    CHECK (ws.lists.front()->children.size() == 1);
}

TEST_CASE ("Cues kopieren und einfügen mit neuen Kennungen")
{
    Workspace ws;
    auto& l = *ws.lists.front();
    auto* g = add (l, CueType::Group, "1");
    addAudio (*g, "1.1", 3);
    const std::string clip = ws.cuesToJson ({ g });
    auto pasted = ws.cuesFromJson (clip, true);
    REQUIRE (pasted.size() == 1);
    CHECK (pasted[0]->id != g->id);
    REQUIRE (pasted[0]->children.size() == 1);
    CHECK (pasted[0]->children[0]->audio.file == "/media/1.1.wav");
}

// ===================================================================== Timecode / LTC

TEST_CASE ("Timecode: Drop-Frame lässt Bild 0 und 1 jeder Minute aus, außer jeder 10. Minute")
{
    const auto f = TimecodeFormat::Fps2997Drop;
    auto lbl = [f] (std::int64_t n) { auto l = timecodeLabelFromFrame (n, f); return std::array<int, 4> { l.hours, l.minutes, l.seconds, l.frames }; };
    CHECK (lbl (1799) == std::array<int, 4> { 0, 0, 59, 29 });
    CHECK (lbl (1800) == std::array<int, 4> { 0, 1, 0, 2 });
    CHECK (lbl (17981) == std::array<int, 4> { 0, 9, 59, 29 });
    CHECK (lbl (17982) == std::array<int, 4> { 0, 10, 0, 0 });
    for (std::int64_t n : { 0, 1799, 1800, 17982, 107892, 2589407 })
        CHECK (timecodeFrameFromLabel (timecodeLabelFromFrame (n, f), f) == n);
    // Eine Stunde Drop-Frame-Timecode entspricht (fast genau) einer Stunde Echtzeit
    CHECK (timecodeToSeconds ({ 1, 0, 0, 0 }, f) == doctest::Approx (3600.0).epsilon (1e-5));
    CHECK (timecodeToSeconds ({ 1, 0, 0, 0 }, TimecodeFormat::Fps25) == 3600.0);
}

TEST_CASE ("LTC: erzeugtes Signal wird bei allen Bildraten wieder erkannt")
{
    for (auto f : { TimecodeFormat::Fps24, TimecodeFormat::Fps25, TimecodeFormat::Fps2997Drop, TimecodeFormat::Fps30 })
        for (double sr : { 44100.0, 48000.0, 96000.0 })
        {
            CAPTURE (enumName (f));
            CAPTURE (sr);
            auto enc = std::make_unique<LtcEncoder>();
            const double start = timecodeToSeconds ({ 0, 59, 59, 20 }, f);
            enc->reset (sr, f, start, 0.3f);
            auto dec = std::make_unique<LtcDecoder> (sr);
            std::int64_t expect = -1;
            int frames = 0, errors = 0;
            for (int i = 0; i < (int) (sr * 2.0); ++i)
            {
                TimecodeLabel l;
                bool drop = false;
                if (dec->push (enc->next(), l, drop))
                {
                    const auto n = timecodeFrameFromLabel (l, f);
                    if (expect >= 0 && n != expect) ++errors;
                    // Erkannt wird ein Rahmen erst an seinem Ende: Zeitpunkt passt auf ein Bild genau
                    const double at = i / sr, labelAt = timecodeToSeconds (l, f) - start + 1.0 / timecodeFps (f);
                    CHECK (std::abs (at - labelAt) < 1.0 / sr * 2.0 + 1e-6);
                    CHECK (drop == (f == TimecodeFormat::Fps2997Drop));
                    expect = n + 1;
                    ++frames;
                }
            }
            CHECK (errors == 0);
            CHECK (frames >= (int) (timecodeFps (f) * 2.0) - 2);
        }
}

// ===================================================================== Objekt-Audio

TEST_CASE ("Objekt-Audio: Pegelverteilung folgt der Position, Leistung bleibt gleich")
{
    const double sx[] = { -1.0, 1.0 }, sy[] = { 1.0, 1.0 };
    float g[2];
    objectPanGains (0.0, 1.0, 0.0, sx, sy, 2, g);
    CHECK (g[0] == doctest::Approx (g[1]));
    CHECK (g[0] * g[0] + g[1] * g[1] == doctest::Approx (1.0f));
    objectPanGains (-1.0, 1.0, 0.0, sx, sy, 2, g);
    CHECK (g[0] > 0.99f);
    CHECK (g[1] < 0.15f);
    // Breite: mehr Anteil auf dem fernen Lautsprecher
    float wide[2];
    objectPanGains (-1.0, 1.0, 1.0, sx, sy, 2, wide);
    CHECK (wide[1] > g[1] * 3.0f);
    CHECK (wide[0] * wide[0] + wide[1] * wide[1] == doctest::Approx (1.0f));

    // Standardaufstellung: Stereo vorn, 4 Ausgänge im Kreis
    CHECK (defaultSpeakerPosition (0, 2).x == -1.0);
    CHECK (defaultSpeakerPosition (1, 2).x == 1.0);
    auto rearRight = defaultSpeakerPosition (2, 4);
    CHECK (rearRight.x == doctest::Approx (0.7071).epsilon (1e-3));
    CHECK (rearRight.y == doctest::Approx (-0.7071).epsilon (1e-3));
    CHECK (defaultObjects (2).size() == 2);
    CHECK (defaultObjects (2)[1].channels == std::vector<int> { 1 });
}

TEST_CASE ("Objekt-Audio: Objekte und Lautsprecher werden gespeichert und geladen")
{
    auto ws = std::make_unique<Workspace>();
    AudioPatch p;
    p.cueOutputs = 4;
    p.speakers = { { -1, 1 }, { 1, 1 }, { 1, -1 }, { -1, -1 } };
    ws->settings.patches = { p };
    auto c = std::make_unique<Cue>();
    c->type = CueType::Audio;
    c->audio.objectAudio = true;
    c->audio.objectSpread = 0.25;
    c->audio.objects = { { "Regen", -0.5, 0.25, { 0, 1 } } };
    auto* list = ws->lists.front().get();
    list->addChild (std::move (c));
    auto ws2 = std::make_unique<Workspace>();
    std::string err;
    REQUIRE (ws2->fromJson (ws->toJson (false), err));
    const auto& a = ws2->lists.front()->children.front()->audio;
    CHECK (a.objectAudio);
    CHECK (a.objectSpread == 0.25);
    REQUIRE (a.objects.size() == 1);
    CHECK (a.objects[0].name == "Regen");
    CHECK (a.objects[0].x == -0.5);
    CHECK (a.objects[0].channels == std::vector<int> { 0, 1 });
    CHECK (ws2->settings.patches.front().speakers.size() == 4);
    CHECK (ws2->settings.patches.front().speakers[2].y == -1.0);
}

// ===================================================================== Werkzeuge

TEST_CASE ("Werkzeuge: Fade-Aktion zurücknehmen setzt die eigenen Werte des Ziels")
{
    Rig f;
    auto* a = addAudio (f.list, "1", 60.0);
    a->audio.mainDb = -6.0;
    auto* fade = add (f.list, CueType::Fade, "2");
    fade->target = a->id;
    fade->fade.duration = 1.0;
    fade->fade.targets = { { { ParamId::Kind::MainLevel }, -30.0 }, { { ParamId::Kind::OutputLevel, 1 }, -10.0 } };
    f.e().startCue (a->id, 0.0);
    f.e().startCue (fade->id, 0.0);
    f.run (2.0);
    f.e().revertFade (fade->id, f.now, 0.5);
    auto* run = f.host.first ("1");
    REQUIRE (run->ramps.size() == 4);
    CHECK (run->ramps[2].to == -6.0);
    CHECK (run->ramps[3].to == 0.0);
    CHECK (run->ramps[2].duration == 0.5);
    CHECK_FALSE (run->ramps[2].relative);
}

TEST_CASE ("Werkzeuge: Eigenschaften einfügen überträgt nur passende Gruppen")
{
    Cue src, dst, text;
    src.type = dst.type = CueType::Audio;
    text.type = CueType::Text;
    src.preWait = 2.0;
    src.audio.mainDb = -12.0;
    src.audio.timing.rate = 1.5;
    src.audio.timing.fileDuration = 99.0;
    dst.audio.timing.fileDuration = 10.0;
    src.hotkey = "F5";
    CHECK (pasteCueProperties (src, dst, PropLevels | PropTiming));
    CHECK (dst.audio.mainDb == -12.0);
    CHECK (dst.audio.timing.rate == 1.5);
    CHECK (dst.audio.timing.fileDuration == 10.0); // Dateilänge bleibt
    CHECK (dst.preWait == 0.0);
    CHECK (dst.hotkey.empty());
    CHECK_FALSE (pasteCueProperties (src, text, PropLevels | PropGeometry)); // Text kennt keine Pegel
    CHECK (pasteCueProperties (src, text, PropBasics));
    CHECK (text.preWait == 2.0);
}

TEST_CASE ("Werkzeuge: Werte vom Ziel, Suchen/Ersetzen, Uhrzeit-Auslöser")
{
    Cue v;
    v.type = CueType::Video;
    v.video.opacity = 0.5;
    v.video.geometry.translateX = 120.0;
    v.video.outputDb = { -3.0 };
    auto t = fadeTargetsFromCue (v, true, true, 2);
    REQUIRE (t.size() == 11);
    CHECK (t[1].value == -3.0);
    CHECK (t[2].value == 0.0);
    CHECK (t[3].value == 0.5);
    CHECK (t[4].value == 120.0);
    Cue mono;
    mono.type = CueType::Audio;
    mono.audio.fileChannels = 1;
    CHECK (cueParamValue (mono, { ParamId::Kind::Crosspoint, 0, 1 }) == 0.0);
    CHECK (cueParamValue (mono, { ParamId::Kind::Crosspoint, 0, 2 }) == kSilentDb);

    Cue c;
    c.number = "12.5";
    c.name = "Donner laut";
    c.notes = "donner aus Lautsprecher DONNER";
    CHECK (cueMatches (c, "DONNER", SearchName));
    CHECK (cueMatches (c, "12.", SearchNumber));
    CHECK_FALSE (cueMatches (c, "12.", SearchName));
    CHECK (replaceInCue (c, "donner", "Blitz", SearchName | SearchNotes) == 3);
    CHECK (c.name == "Blitz laut");
    CHECK (c.notes == "Blitz aus Lautsprecher Blitz");

    Cue w;
    w.wallClockTrigger = 19 * 3600.0 + 30 * 60.0;
    w.wallClockDays = 0b0011111; // Mo–Fr
    CHECK (wallClockDue (w, 70199.0, 70200.0, 0));
    CHECK_FALSE (wallClockDue (w, 70200.0, 70201.0, 0)); // nur einmal
    CHECK_FALSE (wallClockDue (w, 70199.0, 70200.0, 5)); // Samstag
    Cue mid;
    mid.wallClockTrigger = 0.0;
    CHECK (wallClockDue (mid, 86399.5, 0.2, 2));
}

// ===================================================================== OSC

TEST_CASE ("OSC: Nachrichten und Bundles lesen und schreiben")
{
    OscMessage m;
    m.address = "/cue/12/name";
    m.args = { OscArg::text ("Donner"), OscArg::integer (-5), OscArg::number (0.25f), OscArg::boolean (true) };
    const auto bytes = encodeOsc (m);
    CHECK (bytes.size() % 4 == 0);
    std::vector<OscMessage> out;
    REQUIRE (decodeOsc (bytes.data(), bytes.size(), out));
    REQUIRE (out.size() == 1);
    CHECK (out[0].address == "/cue/12/name");
    REQUIRE (out[0].args.size() == 4);
    CHECK (out[0].args[0].s == "Donner");
    CHECK (out[0].args[1].i == -5);
    CHECK (out[0].args[2].f == 0.25f);
    CHECK (out[0].args[3].type == OscArg::Type::True);
    CHECK (out[0].args[2].asString() == "0.25");

    // Bundle mit zwei Nachrichten
    OscMessage go { "/go", {} };
    const auto a = encodeOsc (go), b = encodeOsc (m);
    std::vector<std::uint8_t> bundle { '#', 'b', 'u', 'n', 'd', 'l', 'e', 0, 0, 0, 0, 0, 0, 0, 0, 1 };
    for (auto* part : { &a, &b })
    {
        const auto n = (std::uint32_t) part->size();
        for (int k = 3; k >= 0; --k) bundle.push_back ((std::uint8_t) (n >> (k * 8)));
        bundle.insert (bundle.end(), part->begin(), part->end());
    }
    out.clear();
    REQUIRE (decodeOsc (bundle.data(), bundle.size(), out));
    REQUIRE (out.size() == 2);
    CHECK (out[0].address == "/go");
    CHECK (out[1].args[0].s == "Donner");

    // kaputte Daten
    std::vector<std::uint8_t> junk { '/', 'a', 0, 0, ',', 'i', 0, 0, 1, 2 };
    out.clear();
    CHECK_FALSE (decodeOsc (junk.data(), junk.size(), out));
    const std::uint8_t noSlash[] = { 'g', 'o', 0, 0 };
    CHECK_FALSE (decodeOsc (noSlash, 4, out));
}

// ===================================================================== Kurven und Pfade

TEST_CASE ("Fade-Kurven: parametrisch und 2D-Pfad")
{
    CHECK (shapeCurve (FadeCurve::Parametric, 0.5, 0.0) == doctest::Approx (0.5));
    CHECK (shapeCurve (FadeCurve::Parametric, 0.5, 1.0) == doctest::Approx (0.0625)); // t^4: langsamer Beginn
    CHECK (shapeCurve (FadeCurve::Parametric, 0.5, -1.0) == doctest::Approx (std::pow (0.5, 0.25)));
    CHECK (shapeCurve (FadeCurve::Parametric, 1.0, 0.7) == doctest::Approx (1.0));

    // Pfad: L-Form (0,0) → (100,0) → (100,100), nach Weglänge abgetastet
    ParamRamp rx, ry;
    samplePath ({ { 0, 0 }, { 100, 0 }, { 100, 100 } }, rx, ry);
    REQUIRE (rx.pathLen == kRampPathSamples);
    CHECK (rx.path[0] == 0.0f);
    CHECK (rx.path[(size_t) kRampPathSamples - 1] == 100.0f);
    CHECK (ry.path[(size_t) kRampPathSamples - 1] == 100.0f);
    rx.startTime = ry.startTime = 0.0;
    rx.duration = ry.duration = 2.0;
    rx.curve = ry.curve = FadeCurve::Linear;
    // Hälfte der Zeit = Ecke des Pfades
    CHECK (evaluateRamp (rx, 0.0, 1.0) == doctest::Approx (100.0).epsilon (0.02));
    CHECK (std::abs (evaluateRamp (ry, 0.0, 1.0)) < 2.0); // Abtastung: auf 2 % genau
    // Einblenden auf den Pfad: Startwert 50, nach 5 % halb auf dem Pfad
    CHECK (evaluateRamp (ry, 50.0, 0.0) == doctest::Approx (50.0));
    CHECK (evaluateRamp (ry, 50.0, 2.0) == doctest::Approx (100.0));
    // relativ: Versatz zum Startwert
    rx.relative = true;
    CHECK (evaluateRamp (rx, 10.0, 2.0) == doctest::Approx (110.0));
    AutomatedValue av;
    av.reset (10.0);
    av.applyRamp (rx);
    CHECK (av.target() == doctest::Approx (110.0));
    CHECK (av.valueAt (1.0) == doctest::Approx (110.0).epsilon (0.02));
}

TEST_CASE ("Fade-Cue mit Pfad schickt zwei Pfad-Rampen, Rate-Fade überlässt das Ende dem Host")
{
    Rig f;
    auto* a = addAudio (f.list, "1", 60.0);
    auto* fade = add (f.list, CueType::Fade, "2");
    fade->target = a->id;
    fade->fade.duration = 4.0;
    fade->fade.usePath = true;
    fade->fade.pathX = { ParamId::Kind::ObjectX, 0 };
    fade->fade.pathY = { ParamId::Kind::ObjectY, 0 };
    fade->fade.path = { { -1, 1 }, { 1, 1 }, { 1, -1 } };
    fade->fade.targets = { { { ParamId::Kind::MainLevel }, -10.0 }, { { ParamId::Kind::ObjectX, 0 }, 0.0 }, { { ParamId::Kind::Rate }, 0.5 } };
    f.e().startCue (a->id, 0.0);
    f.e().startCue (fade->id, 0.0);
    f.run (0.5);
    auto* run = f.host.first ("1");
    REQUIRE (run->ramps.size() == 4); // Pegel, Rate, Pfad X, Pfad Y (ObjectX nur über den Pfad)
    CHECK (run->ramps[2].param == ParamId { ParamId::Kind::ObjectX, 0 });
    CHECK (run->ramps[2].pathLen == kRampPathSamples);
    CHECK (run->ramps[3].param == ParamId { ParamId::Kind::ObjectY, 0 });
    // Ende kommt nun vom Host: auch nach der berechneten Dauer läuft der Cue weiter
    f.run (61.0);
    CHECK (f.e().isActive (*a));

    // JSON-Rundlauf
    auto ws2 = std::make_unique<Workspace>();
    std::string err;
    REQUIRE (ws2->fromJson (f.ws.toJson (false), err));
    const auto& p = ws2->find (fade->id)->fade;
    CHECK (p.usePath);
    CHECK (p.pathX == ParamId { ParamId::Kind::ObjectX, 0 });
    CHECK (p.path.size() == 3);
    CHECK (p.path[2][1] == -1.0);
}

// ===================================================================== MIDI-Datei

TEST_CASE ("MIDI-Datei: Tempo, Durchläufe, Pause und Einstieg mitten in der Datei")
{
    const std::vector<double> times { 0.0, 0.5, 1.0 };
    MidiFilePlayback p;
    p.start (&times, 1.5, 2.0, 2, 10.0, 0.0);
    std::vector<std::pair<double, size_t>> sent;
    bool ended = false;
    for (double t = 9.9; t < 12.0; t += 0.01)
        ended = p.run (t, [&] (size_t i) { sent.push_back ({ t, i }); }) || ended;
    CHECK (ended);
    REQUIRE (sent.size() == 6);
    CHECK (sent[1].first == doctest::Approx (10.25).epsilon (0.002)); // 0,5 s Datei bei Tempo 2
    CHECK (sent[3].second == 0);                                       // zweiter Durchlauf
    CHECK (sent[3].first == doctest::Approx (10.75).epsilon (0.002));
    CHECK (*p.finishedAt() == doctest::Approx (11.5));

    // Pause verschiebt alles
    MidiFilePlayback q;
    q.start (&times, 1.5, 1.0, 1, 0.0, 0.0);
    int n = 0;
    q.run (0.2, [&] (size_t) { ++n; });
    q.pause (0.2);
    q.run (5.0, [&] (size_t) { ++n; });
    CHECK (n == 1);
    q.resume (5.0);
    q.run (5.35, [&] (size_t) { ++n; });
    CHECK (n == 2); // 0,5 s Dateizeit nach 0,3 s Wiedergabe nach der Pause
    q.run (10.0, [&] (size_t) { ++n; });
    CHECK (*q.finishedAt() == doctest::Approx (6.3));

    // Laden bei Zeit: Einstieg bei 0,7 s, endlos
    MidiFilePlayback r;
    r.start (&times, 1.5, 1.0, -1, 0.0, 0.7);
    std::vector<size_t> idx;
    r.run (0.31, [&] (size_t i) { idx.push_back (i); });
    CHECK (idx == std::vector<size_t> { 2 });
    r.run (100.0, [&] (size_t i) { idx.push_back (i); });
    CHECK_FALSE (r.finishedAt().has_value());
    r.stop (100.0);
    CHECK (r.run (100.0, [] (size_t) {}));
}

TEST_CASE ("Cue-Vorlagen und Kennwortschutz überleben das Speichern")
{
    auto w = std::make_unique<Workspace>();
    auto tmpl = makeCue (CueType::Audio);
    tmpl->number = "7";
    tmpl->preWait = 1.5;
    tmpl->audio.mainDb = -6.0;
    tmpl->color = { 255, 128, 0, 255 };
    w->setTemplate (*tmpl);
    CHECK (w->hasTemplate (CueType::Audio));
    CHECK_FALSE (w->hasTemplate (CueType::Video));

    auto c = w->makeFromTemplate (CueType::Audio);
    CHECK (c->type == CueType::Audio);
    CHECK (c->number.empty());
    CHECK (c->id != tmpl->id);
    CHECK (c->preWait == doctest::Approx (1.5));
    CHECK (c->audio.mainDb == doctest::Approx (-6.0));
    CHECK (w->makeFromTemplate (CueType::Video)->preWait == 0.0);

    w->settings.lock.passcodeHash = Workspace::hashPasscode ("1234");
    w->settings.lock.protectSettings = false;
    CHECK (w->checkPasscode ("1234"));
    CHECK_FALSE (w->checkPasscode ("4321"));

    auto r = std::make_unique<Workspace> (false);
    std::string err;
    REQUIRE (r->fromJson (w->toJson(), err));
    CHECK (r->checkPasscode ("1234"));
    CHECK_FALSE (r->checkPasscode (""));
    CHECK_FALSE (r->settings.lock.protectSettings);
    CHECK (r->makeFromTemplate (CueType::Audio)->audio.mainDb == doctest::Approx (-6.0));
    CHECK (r->makeFromTemplate (CueType::Audio)->color == Color { 255, 128, 0, 255 });
    CHECK (std::make_unique<Workspace>()->checkPasscode ("")); // ohne Schutz immer offen
}

TEST_CASE ("Netzwerk- und MIDI-Fades: Dauer, Werte, OSC-Text, SLIP, Speichern")
{
    auto c = makeCue (CueType::Network);
    CHECK (c->actionDuration() == 0.0);
    CHECK_FALSE (c->playsInHost());
    c->network.message = "/fader/1 #v";
    c->network.fade = { true, 0.0, 1.0, 2.0, FadeCurve::Linear, 0.0, 20.0 };
    CHECK (c->actionDuration() == doctest::Approx (2.0));
    CHECK (c->playsInHost());
    CHECK (c->network.fade.valueAt (0.0) == doctest::Approx (0.0));
    CHECK (c->network.fade.valueAt (1.0) == doctest::Approx (0.5));
    CHECK (c->network.fade.valueAt (5.0) == doctest::Approx (1.0));

    CHECK (withFadeValue ("/fader/1 #v", 0.5) == "/fader/1 0.5");
    CHECK (withFadeValue ("/fader/1 #v 3", 1.0) == "/fader/1 1.0 3");
    CHECK (withFadeValue ("/level", -12.25) == "/level -12.25");

    OscMessage m;
    std::string err;
    REQUIRE (parseOscText ("/cue/5/name \"zwei Wörter\" 3 2.5 -1 text", m, err));
    CHECK (m.address == "/cue/5/name");
    REQUIRE (m.args.size() == 5);
    CHECK (m.args[0].type == OscArg::Type::String);
    CHECK (m.args[0].s == "zwei Wörter");
    CHECK (m.args[1].type == OscArg::Type::Int);
    CHECK (m.args[2].type == OscArg::Type::Float);
    CHECK (m.args[2].f == doctest::Approx (2.5));
    CHECK (m.args[3].i == -1);
    CHECK (m.args[4].s == "text");
    CHECK_FALSE (parseOscText ("cue/5/start", m, err));
    CHECK_FALSE (parseOscText ("/a \"offen", m, err));

    const std::vector<std::uint8_t> raw { 1, 0xC0, 2, 0xDB, 3 };
    CHECK (slipEncode (raw) == std::vector<std::uint8_t> { 0xC0, 1, 0xDB, 0xDC, 2, 0xDB, 0xDD, 3, 0xC0 });

    auto mc = makeCue (CueType::Midi);
    mc->midi.kind = MidiKind::NoteOn;
    mc->midi.fade.enabled = true;
    CHECK (mc->actionDuration() == 0.0); // Noten lassen sich nicht faden
    mc->midi.kind = MidiKind::PitchBend;
    mc->midi.fade = { true, 0.0, 16383.0, 3.0, FadeCurve::SCurve, 0.0, 50.0 };
    CHECK (mc->playsInHost());

    auto w = std::make_unique<Workspace>();
    NetworkPatch np;
    np.tcp = true;
    w->settings.networkPatches.push_back (np);
    w->lists.front()->addChild (std::move (c));
    w->lists.front()->addChild (std::move (mc));
    auto r = std::make_unique<Workspace> (false);
    REQUIRE (r->fromJson (w->toJson(), err));
    CHECK (r->settings.networkPatches.back().tcp);
    const Cue* rn = r->lists.front()->children[r->lists.front()->children.size() - 2].get();
    const Cue* rm = r->lists.front()->children.back().get();
    CHECK (rn->network.fade == ValueFade { true, 0.0, 1.0, 2.0, FadeCurve::Linear, 0.0, 20.0 });
    CHECK (rm->midi.fade.to == doctest::Approx (16383.0));
    CHECK (rm->midi.fade.curve == FadeCurve::SCurve);
}

TEST_CASE ("Engine: Netzwerk-Cue mit Fade läuft über den Host und endet nach der Dauer")
{
    Rig r;
    Cue* c = add (r.list, CueType::Network, "1");
    c->network.fade = { true, 0.0, 1.0, 2.0, FadeCurve::Linear, 0.0, 20.0 };
    add (r.list, CueType::Network, "2"); // ohne Fade: sofort
    r.go ();
    r.run (0.01);
    REQUIRE (r.host.first ("1") != nullptr);
    CHECK (r.e().isActive (*c));
    r.run (1.5);
    CHECK (r.e().isActive (*c));
    r.host.finished[r.host.idOf ("1")] = 2.0; // Host meldet das Ende
    r.run (2.1);
    CHECK_FALSE (r.e().isActive (*c));
    r.go ();
    r.run (2.2);
    CHECK (r.host.first ("2") == nullptr); // Sofort-Cue geht über fire(), nicht start()
}

TEST_CASE ("Eigene Fade-Kurve und Rate-Zeitlinie")
{
    FadeParams f;
    f.curve = FadeCurve::Custom;
    f.customCurve = { 0.0, 1.0, 0.0 }; // hoch und wieder runter
    ParamRamp r;
    r.param = { ParamId::Kind::Opacity };
    r.hasFrom = true;
    r.from = 0.0;
    r.to = 1.0;
    r.startTime = 0.0;
    r.duration = 2.0;
    f.applyCurve (r);
    CHECK (r.curve == FadeCurve::Custom);
    CHECK (evaluateRamp (r, 0.0, 1.0) == doctest::Approx (1.0));
    CHECK (evaluateRamp (r, 0.0, 0.5) == doctest::Approx (0.5));
    CHECK (evaluateRamp (r, 0.0, 1.99) == doctest::Approx (0.01).epsilon (0.02));
    FadeParams lin;
    lin.curve = FadeCurve::Custom; // ohne Punkte: linear
    lin.applyCurve (r);
    CHECK (evaluateRamp (r, 0.0, 0.5) == doctest::Approx (0.25));

    auto w = std::make_unique<Workspace>();
    auto c = makeCue (CueType::Fade);
    c->fade.curve = FadeCurve::Custom;
    c->fade.customCurve = { 0.0, 0.8, 1.0 };
    w->lists.front()->addChild (std::move (c));
    auto rw = std::make_unique<Workspace> (false);
    std::string err;
    REQUIRE (rw->fromJson (w->toJson(), err));
    CHECK (rw->lists.front()->children.back()->fade.customCurve == std::vector<double> { 0.0, 0.8, 1.0 });
    CHECK (rw->lists.front()->children.back()->fade.curve == FadeCurve::Custom);

    // Rate 1 → 2 linear über 2 s ab Sekunde 1: Position = 1 + 3 (Fläche) + danach 2/s
    RateTimeline t;
    t.reset (1.0);
    CHECK (t.positionAt (0.5) == doctest::Approx (0.5));
    ParamRamp rr;
    rr.param = { ParamId::Kind::Rate };
    rr.to = 2.0;
    rr.startTime = 1.0;
    rr.duration = 2.0;
    rr.curve = FadeCurve::Linear;
    t.applyRamp (rr);
    CHECK (t.positionAt (1.0) == doctest::Approx (1.0));
    CHECK (t.positionAt (2.0) == doctest::Approx (2.25));
    CHECK (t.positionAt (3.0) == doctest::Approx (4.0));
    CHECK (t.positionAt (4.0) == doctest::Approx (6.0));
    CHECK (t.elapsedForPosition (6.0) == doctest::Approx (4.0));
    CHECK (t.elapsedForPosition (2.25) == doctest::Approx (2.0));
    CHECK (t.elapsedForPosition (0.5) == doctest::Approx (0.5));
}

TEST_CASE ("Aktionsdauer direkt setzen (Taste D)")
{
    auto f = makeCue (CueType::Fade);
    CHECK (setActionDuration (*f, 3.5));
    CHECK (f->actionDuration() == doctest::Approx (3.5));
    auto w = makeCue (CueType::Wait);
    CHECK (setActionDuration (*w, 2.0));
    CHECK (w->actionDuration() == doctest::Approx (2.0));
    auto a = makeCue (CueType::Audio);
    CHECK_FALSE (canSetActionDuration (*a));
    CHECK_FALSE (setActionDuration (*a, 1.0));
    auto n = makeCue (CueType::Network);
    CHECK_FALSE (canSetActionDuration (*n));
    n->network.fade.enabled = true;
    CHECK (setActionDuration (*n, 4.0));
    CHECK (n->actionDuration() == doctest::Approx (4.0));
    CHECK_FALSE (setActionDuration (*f, -1.0));
}

TEST_CASE ("Video-Ausgänge: Eckpunkt-Gewichte, weiche Kanten, Speichern")
{
    // Rechteck: keine Perspektive → alle Gewichte 1
    auto q = quadProjectiveWeights ({ 0, 0, 1, 0, 1, 1, 0, 1 });
    for (double v : q) CHECK (v == doctest::Approx (1.0));
    // Trapez (oben halb so breit): Diagonalen schneiden sich bei 1/3 → unten doppeltes Gewicht
    q = quadProjectiveWeights ({ 0.25, 0, 0.75, 0, 1, 1, 0, 1 });
    CHECK (q[0] == doctest::Approx (q[1]));
    CHECK (q[2] == doctest::Approx (q[3]));
    CHECK (q[0] == doctest::Approx (1.0));
    CHECK (q[2] == doctest::Approx (2.0));
    // nicht konvex → neutral
    q = quadProjectiveWeights ({ 0, 0, 1, 0, 0.2, 0.2, 0, 1 });
    for (double v : q) CHECK (v == doctest::Approx (1.0));

    CHECK (edgeBlend (0.0, 2.2) == doctest::Approx (0.0));
    CHECK (edgeBlend (1.0, 2.2) == doctest::Approx (1.0));
    // Ohne Gamma (1): zwei gegenläufige Kanten ergeben überall 1
    for (double t : { 0.1, 0.3, 0.5, 0.8 })
        CHECK (edgeBlend (t, 1.0) + edgeBlend (1.0 - t, 1.0) == doctest::Approx (1.0));

    auto w = std::make_unique<Workspace>();
    auto& o = w->settings.stages.front().outputs.front();
    o.cornerPin = true;
    o.corners = { 0.1, 0.0, 0.9, 0.05, 1.0, 1.0, 0.0, 0.95 };
    o.blendRight = 240;
    o.blendGamma = 1.8;
    o.mask = "/tmp/maske.png";
    auto r = std::make_unique<Workspace> (false);
    std::string err;
    REQUIRE (r->fromJson (w->toJson(), err));
    CHECK (r->settings.stages.front().outputs.front() == o);
}

TEST_CASE ("Licht: Bibliothek, Auto-Patch, Gruppen")
{
    const auto* rgbw = findLightDefinition ("dimmer rgbw", {});
    REQUIRE (rgbw != nullptr);
    CHECK (rgbw->channels.size() == 5);
    std::vector<LightDefinition> own { { "Dimmer", { "intensity", "fine" } } };
    CHECK (findLightDefinition ("Dimmer", own)->channels.size() == 2); // eigener Typ hat Vorrang
    CHECK (findLightDefinition ("gibt es nicht", own) == nullptr);

    std::string err;
    auto fx = autoPatch ("11", 0, 500, rgbw->channels, rgbw->name, 4, err);
    REQUIRE (err.empty());
    REQUIRE (fx.size() == 4);
    CHECK (fx[0].name == "11");
    CHECK (fx[3].name == "14");
    CHECK (fx[0].address == 500);
    CHECK (fx[1].universe == 0);
    CHECK (fx[1].address == 505);
    CHECK (fx[2].universe == 1);  // 510–514 passt nicht mehr
    CHECK (fx[2].address == 1);
    CHECK (fx[3].address == 6);
    auto named = autoPatch ("Wash", 2, 1, { "intensity" }, "Dimmer", 2, err);
    CHECK (named[1].name == "Wash 2");
    CHECK (autoPatch ("X", 0, 1, {}, "", 1, err).empty());

    std::vector<Fixture> all = fx;
    all.push_back (named[0]);
    std::vector<LightGroup> groups { { "Front", { "11", "12", "Wash 1" } } };
    auto r = parseLightCommand ("front @ 50", all, groups);
    REQUIRE (r.ok());
    CHECK (r.levels.size() == 3);
    r = parseLightCommand ("front red @ 100", all, groups); // Wash 1 hat kein Rot: ausgelassen
    REQUIRE (r.ok());
    CHECK (r.levels.size() == 2);
    CHECK_FALSE (parseLightCommand ("hinten @ 50", all, groups).ok());

    auto w = std::make_unique<Workspace>();
    w->settings.light.fixtures = all;
    w->settings.light.groups = groups;
    w->settings.light.definitions = own;
    auto rw = std::make_unique<Workspace> (false);
    REQUIRE (rw->fromJson (w->toJson(), err));
    CHECK (rw->settings.light.groups == groups);
    CHECK (rw->settings.light.definitions == own);
    CHECK (rw->settings.light.fixtures[0].type == "Dimmer RGBW");
}

TEST_CASE ("Loop-Crossfade: Überblendzone, Rücksprung hinter das Ziel, Dauer")
{
    MediaTiming t;
    t.fileDuration = 10.0;
    t.playCount = 3;
    t.loopCrossfade = 1.0;
    // 3 Durchgänge à 10 s, zwei Rücksprünge à 1 s kürzer
    CHECK (t.actionDuration() == doctest::Approx (28.0));
    PlaybackProgram p;
    p.setup (t);
    double other, g;
    p.advance (8.5, [] (double, double) {});
    CHECK_FALSE (p.crossfadeAt (other, g));
    p.advance (1.0, [] (double, double) {}); // 9,5 s
    REQUIRE (p.crossfadeAt (other, g));
    CHECK (g == doctest::Approx (0.5));
    CHECK (other == doctest::Approx (0.5));
    p.advance (0.6, [] (double, double) {}); // über das Ende: weiter bei 1,0 + 0,1
    CHECK (p.position() == doctest::Approx (1.1));
    // letzter Durchgang: kein Rücksprung mehr → keine Überblendung
    p.advance (8.5, [] (double, double) {}); // 9,6 im zweiten Durchgang → Sprung in den dritten
    p.advance (8.0, [] (double, double) {});
    CHECK (p.position() == doctest::Approx (8.6));
    p.advance (1.0, [] (double, double) {}); // 9,6 im letzten Durchgang
    CHECK_FALSE (p.crossfadeAt (other, g));

    // Slice-Schleife: nur der wiederholte Abschnitt überblendet, Überblendung höchstens halbe Abschnittslänge
    MediaTiming s;
    s.fileDuration = 10.0;
    s.sliceMarkers = { 2.0, 3.0 };
    s.sliceCounts = { 1, 2, 1 };
    s.loopCrossfade = 2.0;
    PlaybackProgram q;
    q.setup (s);
    q.advance (2.6, [] (double, double) {}); // Abschnitt 2–3, Zone 2,5–3
    REQUIRE (q.crossfadeAt (other, g));
    CHECK (other == doctest::Approx (2.1));
    CHECK (s.actionDuration() == doctest::Approx (10.5)); // 2 + 1 + (1 − 0,5) + 7

    auto w = std::make_unique<Workspace>();
    auto c = makeCue (CueType::Audio);
    c->audio.timing.loopCrossfade = 0.25;
    w->lists.front()->addChild (std::move (c));
    auto r = std::make_unique<Workspace> (false);
    std::string err;
    REQUIRE (r->fromJson (w->toJson(), err));
    CHECK (r->lists.front()->children.back()->audio.timing.loopCrossfade == doctest::Approx (0.25));
}

TEST_CASE ("Netzwerk-Ziel ein/aus wird gespeichert")
{
    auto w = std::make_unique<Workspace>();
    NetworkPatch np;
    np.enabled = false;
    w->settings.networkPatches = { np };
    auto r = std::make_unique<Workspace> (false);
    std::string err;
    REQUIRE (r->fromJson (w->toJson(), err));
    CHECK_FALSE (r->settings.networkPatches.front().enabled);
}

TEST_CASE ("Playlist-Gruppe: Playhead bleibt in der Gruppe")
{
    Rig r;
    Cue* g = add (r.list, CueType::Group, "1");
    g->group.mode = GroupMode::Playlist;
    g->group.keepPlayhead = true;
    Cue* a = add (*g, CueType::Memo, "1.1");
    Cue* b = add (*g, CueType::Memo, "1.2");
    add (r.list, CueType::Memo, "2");
    r.e().setPlayhead (r.list.id, a->id);
    r.go();
    CHECK (r.e().playhead (r.list.id) == b->id);
    r.go();
    CHECK (r.e().playhead (r.list.id) == a->id); // am Ende wieder das erste Kind
    r.e().setPlayhead (r.list.id, g->id);
    r.go();
    CHECK (r.e().playhead (r.list.id) == g->id);
    g->group.keepPlayhead = false;
    r.go();
    CHECK (r.e().playhead (r.list.id) != g->id); // ohne Option: weiter zum nächsten Cue
}

TEST_CASE ("Slice-Sprung während der Wiedergabe")
{
    MediaTiming t;
    t.fileDuration = 10.0;
    t.sliceMarkers = { 2.0, 5.0 };
    t.sliceCounts = { 1, -1, 1 }; // Mitte endlos
    PlaybackProgram p;
    p.setup (t);
    p.advance (1.0, [] (double, double) {});
    p.jumpToSegment (1, true);
    CHECK (p.position() == doctest::Approx (2.0));
    p.jumpToSegment (1, true);
    CHECK (p.position() == doctest::Approx (5.0));
    p.jumpToSegment (-2, true);
    CHECK (p.position() == doctest::Approx (0.0));
    p.jumpToSegment (2, false);
    CHECK (p.segmentIndex() == 2);
    p.jumpToSegment (5, true); // darüber hinaus: bleibt im letzten
    CHECK (p.segmentIndex() == 2);
}

TEST_CASE ("Backup-Spiegelung und einfache Oberfläche werden gespeichert")
{
    auto w = std::make_unique<Workspace>();
    w->settings.control.backupEnabled = true;
    w->settings.control.backupHost = "10.0.0.7";
    w->settings.control.backupPort = 53001;
    w->settings.startSimple = true;
    auto r = std::make_unique<Workspace> (false);
    std::string err;
    REQUIRE (r->fromJson (w->toJson(), err));
    CHECK (r->settings.control.backupEnabled);
    CHECK (r->settings.control.backupHost == "10.0.0.7");
    CHECK (r->settings.control.backupPort == 53001);
    CHECK (r->settings.startSimple);
    CHECK (r->settings.control.backupSync);
    CHECK_FALSE (r->settings.control.backupReceive);

    // Übertragener Workspace: die Backup-Rolle des empfangenden Rechners bleibt erhalten
    ControlSettings local;
    local.backupReceive = true;
    local.backupEnabled = false;
    r->settings.control.oscPort = 54000;
    r->settings.control.keepBackupRole (local);
    CHECK (r->settings.control.backupReceive);
    CHECK_FALSE (r->settings.control.backupEnabled);
    CHECK (r->settings.control.backupHost == local.backupHost);
    CHECK (r->settings.control.oscPort == 54000);
}

TEST_CASE ("Cue-Eigenschaften: Pegel und Geometrie nach QLab-Namen lesen und setzen")
{
    Cue a;
    a.type = CueType::Audio;
    CHECK (*getCueProperty (a, { "sliderLevel", "0" }) == 0.0);
    CHECK (*getCueProperty (a, { "sliderLevel", "3" }) == 0.0); // nicht gesetzter Ausgang
    REQUIRE (setCueProperty (a, { "sliderLevel", "0" }, -6.0));
    CHECK (a.audio.mainDb == -6.0);
    REQUIRE (setCueProperty (a, { "level", "0", "2" }, 20.0));
    CHECK (a.audio.outputDb.size() == 2);
    CHECK (a.audio.outputDb[1] == 12.0); // begrenzt
    CHECK (a.audio.outputDb[0] == 0.0);
    REQUIRE (setCueProperty (a, { "sliderLevel" }, -70.0));
    CHECK (a.audio.mainDb == kSilentDb);
    CHECK_FALSE (setCueProperty (a, { "opacity" }, 0.5));   // Audio hat keine Deckkraft
    CHECK_FALSE (setCueProperty (a, { "sliderLevel", "x" }, 0.0));
    CHECK_FALSE (getCueProperty (a, { "translationX" }).has_value());

    Cue v;
    v.type = CueType::Video;
    REQUIRE (setCueProperty (v, { "translationX" }, 120.0));
    REQUIRE (setCueProperty (v, { "rotation" }, 370.0));
    REQUIRE (setCueProperty (v, { "opacity" }, 2.0));
    REQUIRE (setCueProperty (v, { "scaleX" }, 0.5));
    CHECK (v.video.geometry.translateX == 120.0);
    CHECK (v.video.geometry.rotateZ == doctest::Approx (10.0));
    CHECK (v.video.opacity == 1.0);
    CHECK (v.video.geometry.scaleY == 0.5); // Seitenverhältnis gesperrt
    v.video.geometry.lockAspect = false;
    REQUIRE (setCueProperty (v, { "scaleY" }, 2.0));
    CHECK (v.video.geometry.scaleX == 0.5);
    CHECK (*getCueProperty (v, { "scaleY" }) == 2.0);

    Cue t;
    t.type = CueType::Text;
    REQUIRE (setCueProperty (t, { "translationY" }, -40.0));
    CHECK (t.text.geometry.translateY == -40.0);
}

TEST_CASE ("Workspace: sichtbare Spalten werden gespeichert")
{
    auto w = std::make_unique<Workspace>();
    CHECK (w->settings.columns.target);
    CHECK_FALSE (w->settings.columns.notes);
    w->settings.columns.notes = true;
    w->settings.columns.preWait = false;
    auto r = std::make_unique<Workspace> (false);
    std::string err;
    REQUIRE (r->fromJson (w->toJson (false), err));
    CHECK (r->settings.columns.notes);
    CHECK_FALSE (r->settings.columns.preWait);
    CHECK (r->settings.columns.postWait);
}

TEST_CASE ("Workspace: NDI- und Spout-Ausgang der Stage werden gespeichert")
{
    auto w = std::make_unique<Workspace>();
    REQUIRE_FALSE (w->settings.stages.empty());
    w->settings.stages[0].ndiName = "Bühne NDI";
    w->settings.stages[0].spoutName = "Bühne Spout";
    auto r = std::make_unique<Workspace> (false);
    std::string err;
    REQUIRE (r->fromJson (w->toJson (false), err));
    CHECK (r->settings.stages[0].ndiName == "Bühne NDI");
    CHECK (r->settings.stages[0].spoutName == "Bühne Spout");
}

TEST_CASE ("Cue bearbeiten über JSON (Fernbedienung): Felder, Prüfung, alles oder nichts")
{
    auto w = std::make_unique<Workspace> (false);
    auto& list = *w->lists.emplace_back (std::make_unique<Cue>());
    list.type = CueType::CueList;
    auto& a = *list.children.emplace_back (std::make_unique<Cue>());
    a.type = CueType::Audio; a.number = "1"; a.name = "Vorspiel"; a.audio.timing.fileDuration = 10.0;
    auto& b = *list.children.emplace_back (std::make_unique<Cue>());
    b.type = CueType::Video; b.number = "2";
    auto& g = *list.children.emplace_back (std::make_unique<Cue>());
    g.type = CueType::Group; g.number = "3";

    auto f = editableCueFields (a);
    CHECK (f["name"] == "Vorspiel");
    CHECK (f["level"] == 0.0);
    CHECK_FALSE (f.contains ("opacity"));
    CHECK (editableCueFields (b).contains ("opacity"));

    std::string err;
    REQUIRE (applyCueEdit (*w, a, { { "name", "Ouvertüre" }, { "preWait", "1,5" }, { "continue", "autoFollow" },
                                    { "color", "#ff8000" }, { "level", -6 }, { "flagged", true } }, err));
    CHECK (a.name == "Ouvertüre");
    CHECK (a.preWait == 1.5);
    CHECK (a.continueMode == ContinueMode::AutoFollow);
    CHECK (a.color.r == 255);
    CHECK (a.audio.mainDb == -6.0);
    CHECK (a.flagged);

    // Fehler: nichts wird geändert
    CHECK_FALSE (applyCueEdit (*w, a, { { "name", "Neu" }, { "number", "2" } }, err));
    CHECK (err.find ("schon vergeben") != std::string::npos);
    CHECK (a.name == "Ouvertüre");
    CHECK_FALSE (applyCueEdit (*w, a, { { "opacity", 0.5 } }, err));
    CHECK_FALSE (applyCueEdit (*w, a, { { "preWait", -1 } }, err));
    CHECK_FALSE (applyCueEdit (*w, a, { { "unsinn", 1 } }, err));

    // Gruppe (nicht kopierbar) lässt sich trotzdem bearbeiten
    REQUIRE (applyCueEdit (*w, g, { { "name", "Szene" }, { "level", nullptr } }, err) == false); // Gruppe hat keinen Pegel
    REQUIRE (applyCueEdit (*w, g, { { "name", "Szene" } }, err));
    CHECK (g.name == "Szene");
    REQUIRE (applyCueEdit (*w, a, { { "level", nullptr } }, err));
    CHECK (std::isinf (a.audio.mainDb));
    CHECK (editableCueFields (a)["level"].is_null());
}

TEST_CASE ("Cue-Liste als CSV und PDF (Umlaute, Gruppen, Seitenumbruch)")
{
    auto w = std::make_unique<Workspace> (false);
    auto& list = *w->lists.emplace_back (std::make_unique<Cue>());
    list.type = CueType::CueList;
    list.name = "Hauptliste";
    for (int i = 1; i <= 60; ++i)
    {
        auto& c = *list.children.emplace_back (std::make_unique<Cue>());
        c.type = i % 3 == 0 ? CueType::Fade : CueType::Audio;
        c.number = std::to_string (i);
        c.name = i == 1 ? "Ouvertüre – „Größe“; Teil 1" : "Cue " + std::to_string (i);
        c.audio.file = "C:\\Show\\Medien\\Einspieler " + std::to_string (i) + ".wav";
        c.audio.timing.fileDuration = 65.5;
        c.preWait = i == 2 ? 1.25 : 0.0;
        c.notes = i == 1 ? "Auf Zeichen der Inspizienz; Saallicht muss aus sein, bevor die Musik beginnt – bitte mit Ton absprechen" : "";
    }
    auto& g = *list.children.emplace_back (std::make_unique<Cue>());
    g.type = CueType::Group; g.number = "61"; g.name = "Szene";
    auto& child = *g.children.emplace_back (std::make_unique<Cue>());
    child.type = CueType::Memo; child.number = "61.1"; child.name = "Kind";

    const auto rows = cueSheetRows (*w);
    REQUIRE (rows.size() == 1 + 61 + 1);
    CHECK (rows[0].listHeader);
    CHECK (rows[1].cells[3] == "Einspieler 1.wav");
    CHECK (rows[2].cells[4] == "0:01,25");
    CHECK (rows[1].cells[5] == "1:05,50");
    CHECK (rows.back().depth == 1);

    const auto csv = cueSheetCsv (*w);
    CHECK (csv.rfind ("\xef\xbb\xbf" "Liste;Nr.;Name", 0) == 0);
    CHECK (csv.find ("\"Ouvertüre – „Größe“; Teil 1\"") != std::string::npos); // Semikolon im Namen → Anführungszeichen

    const auto pdf = cueSheetPdf (*w, "Testshow", "Stand 06.12.2026");
    CHECK (pdf.rfind ("%PDF-1.4", 0) == 0);
    CHECK (pdf.find ("/Count 3") != std::string::npos); // 63 Zeilen + Kopf → mehrere Seiten
    CHECK (pdf.find ("{{SEITEN}}") == std::string::npos);  // Seitenzahl eingesetzt
    CHECK (pdf.find ("Seite 1 von 3") != std::string::npos);
    CHECK (pdf.find ("Ouvert\\374re") != std::string::npos); // ü als WinAnsi
    const auto path = std::filesystem::temp_directory_path() / "avc-cueliste-test.pdf";
    std::ofstream (path, std::ios::binary) << pdf;

    CHECK (SimplePdf::textWidth ("Hallo", 10) == doctest::Approx ((722 + 556 + 222 + 222 + 556) * 10 / 1000.0));
    CHECK (SimplePdf::fit ("Ein sehr langer Name", 40, 10).find ("\xe2\x80\xa6") != std::string::npos);
}

TEST_CASE ("Workspace: Probennotizen werden gespeichert")
{
    auto w = std::make_unique<Workspace>();
    RehearsalNote n;
    n.cue = "abc"; n.cueLabel = "5  Gewitter"; n.time = "06.12.2026 19:42"; n.text = "2 s früher, „leiser“"; n.done = true;
    w->rehearsalNotes.push_back (n);
    auto r = std::make_unique<Workspace> (false);
    std::string err;
    REQUIRE (r->fromJson (w->toJson (false), err));
    REQUIRE (r->rehearsalNotes.size() == 1);
    CHECK (r->rehearsalNotes[0].text == n.text);
    CHECK (r->rehearsalNotes[0].done);
    CHECK (r->rehearsalNotes[0].id == n.id);
    auto empty = std::make_unique<Workspace>();
    CHECK (empty->toJson (false).find ("rehearsalNotes") == std::string::npos); // alte Dateien bleiben gleich
}

TEST_CASE ("Lautheit nach BS.1770: EBU-Referenz (Stereo-Sinus 1 kHz, −23 dBFS → −23 LUFS)")
{
    for (double rate : { 44100.0, 48000.0, 96000.0 })
    {
        const int n = (int) (rate * 20);
        const float a = (float) std::pow (10.0, -23.0 / 20.0);
        std::vector<float> l ((size_t) n), r ((size_t) n);
        for (int i = 0; i < n; ++i) l[(size_t) i] = r[(size_t) i] = a * (float) std::sin (2.0 * 3.14159265358979 * 1000.0 * i / rate);
        const double lufs = integratedLoudness ({ l.data(), r.data() }, n, rate);
        INFO ("Rate " << rate << ": " << lufs);
        CHECK (lufs == doctest::Approx (-23.0).epsilon (0.004)); // ±0,1 LU
        // EBU 3341 Fall 2: −33 dBFS → −33 LUFS
        for (auto& x : l) x *= (float) std::pow (10.0, -10.0 / 20.0);
        for (auto& x : r) x *= (float) std::pow (10.0, -10.0 / 20.0);
        CHECK (integratedLoudness ({ l.data(), r.data() }, n, rate) == doctest::Approx (-33.0).epsilon (0.004));
    }
    // Stille und Gate: lange Stille ändert die integrierte Lautheit nicht
    const double rate = 48000.0;
    const int n = (int) rate * 10;
    std::vector<float> tone ((size_t) n * 2, 0.0f);
    for (int i = 0; i < n; ++i) tone[(size_t) i] = 0.1f * (float) std::sin (2.0 * 3.14159265358979 * 1000.0 * i / rate);
    const double withSilence = integratedLoudness ({ tone.data() }, n * 2, rate);
    const double without = integratedLoudness ({ tone.data() }, n, rate);
    CHECK (withSilence == doctest::Approx (without).epsilon (0.01));
    std::vector<float> silence ((size_t) n, 0.0f);
    CHECK (std::isinf (integratedLoudness ({ silence.data() }, n, rate)));
    // Trim: Ziel −23, gemessen −30 → +7 dB, aber Spitze −3 dBFS erlaubt nur +2 dB bis −1 dBFS
    CHECK (loudnessTrim (-30.0, -23.0, -12.0) == doctest::Approx (7.0));
    CHECK (loudnessTrim (-30.0, -23.0, -3.0) == doctest::Approx (2.0));
    CHECK (samplePeakDb ({ tone.data() }, n) == doctest::Approx (-20.0).epsilon (0.001));

    // fortlaufend in ungleichen Blöcken = auf einmal
    LoudnessMeter m (1, rate);
    for (int done = 0; done < n * 2;)
    {
        const int len = std::min (n * 2 - done, 997 + (done % 3) * 4000);
        const float* p = tone.data() + done;
        m.process (&p, len);
        done += len;
    }
    CHECK (m.integrated() == doctest::Approx (withSilence).epsilon (1e-9));
    CHECK (m.peakDb() == doctest::Approx (-20.0).epsilon (0.001));
}

TEST_CASE ("Proben ab hier: Licht trackt, Loops laufen, gestoppte nicht, Fades sofort am Ziel")
{
    auto r = std::make_unique<Rig>();
    auto& L = r->list;
    auto* l1 = add (L, CueType::Light, "1"); l1->light.fadeTime = 3.0;
    auto* loopA = addAudio (L, "2", 10.0); loopA->audio.timing.playCount = -1;
    auto* fadeA = add (L, CueType::Fade, "3"); fadeA->target = loopA->id; fadeA->fade.duration = 5.0;
    fadeA->fade.targets.push_back ({ ParamId { ParamId::Kind::MainLevel }, -10.0 });
    addAudio (L, "4", 8.0);                                   // endlich: ist vorbei
    auto* loopB = addAudio (L, "5", 10.0); loopB->audio.timing.playCount = -1;
    auto* stopB = add (L, CueType::Stop, "6"); stopB->target = loopB->id;
    auto* fadeB = add (L, CueType::Fade, "6.5"); fadeB->target = loopB->id; fadeB->fade.duration = 2.0; // Ziel schon gestoppt
    fadeB->fade.targets.push_back ({ ParamId { ParamId::Kind::MainLevel }, -20.0 });
    auto* l2 = add (L, CueType::Light, "7"); l2->light.fadeTime = 2.0;
    auto* from = add (L, CueType::Memo, "8");
    add (L, CueType::Light, "9");                             // nach der Stelle: nicht dabei

    const auto plan = rehearsalPlan (r->ws, from->id);
    std::vector<std::string> numbers;
    for (auto& s : plan) numbers.push_back (r->ws.find (s.cue)->number);
    CHECK (numbers == std::vector<std::string> { "1", "2", "3", "7" });
    CHECK (plan[0].loadAt >= 3.0);
    CHECK (plan[1].loadAt < 0.0);

    // ausführen wie die App: laden, starten – Fade ist sofort am Ziel
    loopA->continueMode = ContinueMode::AutoContinue; // darf Cue 3 nicht ein zweites Mal starten
    loopA->postWait = 1.0;
    r->now = 100.0;
    for (auto& s : plan)
    {
        if (s.loadAt >= 0.0) r->e().loadCue (s.cue, s.loadAt);
        r->e().startCueWithoutContinue (s.cue, r->now);
    }
    r->e().tick (105.0);
    const auto* a = r->host.first ("2");
    REQUIRE (a != nullptr);
    CHECK (a->offset == 0.0);
    REQUIRE (a->ramps.size() == 1);
    CHECK (a->ramps[0].to == -10.0);
    CHECK (a->ramps[0].startTime + a->ramps[0].duration <= r->now + 1e-9); // Rampe schon vorbei
    CHECK (r->host.first ("5") == nullptr);
    CHECK (r->host.first ("4") == nullptr);
    const auto* light = r->host.first ("7");
    REQUIRE (light != nullptr);
    CHECK (light->offset >= 2.0); // Licht startet hinter seiner Fadezeit
    CHECK (r->host.started ("2").size() == 1);
    CHECK (r->host.first ("2")->ramps.size() == 1); // Fade 3 wurde nicht durch Auto-Continue wiederholt

    // Stelle am Anfang: nichts zu tun
    CHECK (rehearsalPlan (r->ws, l1->id).empty());
}

TEST_CASE ("Workspace: Talkback-Ansage und -Patch werden gespeichert")
{
    auto w = std::make_unique<Workspace>();
    w->settings.talkbackPatch = w->settings.patches.front().id;
    auto& c = *w->lists.front()->addChild (makeCue (CueType::Audio));
    c.announce = "Achtung, Gewitter";
    auto r = std::make_unique<Workspace> (false);
    std::string err;
    REQUIRE (r->fromJson (w->toJson (false), err));
    CHECK (r->settings.talkbackPatch == w->settings.patches.front().id);
    CHECK (r->find (c.id)->announce == "Achtung, Gewitter");
}

TEST_CASE ("Spielplan: Kalender, Tage, Wochen, ganzjährig, Mitternacht")
{
    CHECK (weekdayOf (20261212) == 5);   // Samstag
    CHECK (weekdayOf (20240101) == 0);   // Montag
    CHECK (addDays (20261231, 1) == 20270101);
    CHECK (addDays (20240228, 1) == 20240229); // Schaltjahr
    CHECK (addDays (20230228, 1) == 20230301);
    CHECK (addDays (20260301, -1) == 20260228);
    CHECK (isoWeek (20261212) == 50);
    CHECK (isoWeek (20210101) == 53);    // gehört zur letzten Woche 2020
    CHECK (isoWeek (20261231) == 53);
    CHECK (mondayOf (20261212) == 20261207);
    CHECK (daysInMonth (2026, 2) == 28);
    CHECK_FALSE (isValidDay (20260230));
    CHECK (parseDay ("24.12.2026") == 20261224);
    CHECK (parseDay ("1.2.27") == 20270201);
    CHECK (parseDay ("31.02.2026") == 0);
    CHECK (formatDay (20260105) == "05.01.2026");

    ScheduleEntry d;
    d.time = 19 * 3600.0 + 30 * 60.0;
    d.dates = { 20261212, 20261219 };
    CHECK (d.activeOn (20261212));
    CHECK_FALSE (d.activeOn (20261213));
    CHECK (d.due (20261212, 70199.0, 70200.0));
    CHECK_FALSE (d.due (20261212, 70200.0, 70201.0)); // nur einmal
    CHECK_FALSE (d.due (20261213, 70199.0, 70200.0));
    CHECK (d.nextDay (20261212, 60000.0) == 20261212);
    CHECK (d.nextDay (20261212, 71000.0) == 20261219); // heute schon vorbei
    CHECK_FALSE (d.nextDay (20261220, 0.0).has_value());
    CHECK (d.summary() == "2 Tage, 12.12.2026 – 19.12.2026");
    d.enabled = false;
    CHECK_FALSE (d.due (20261212, 70199.0, 70200.0));

    ScheduleEntry w;
    w.rule = ScheduleEntry::Rule::Weekly;
    w.time = 20 * 3600.0;
    w.weekdays = 0x1f; // Mo–Fr
    CHECK (w.summary() == "Mo–Fr, ganzjährig");
    CHECK (w.activeOn (20261211));       // Freitag
    CHECK_FALSE (w.activeOn (20261212)); // Samstag
    CHECK (w.nextDay (20261212, 0.0) == 20261214); // nächster Montag
    w.exceptions = { 20261214 };
    CHECK (w.nextDay (20261212, 0.0) == 20261215);
    w.from = 20270101;
    w.to = 20271231;
    CHECK_FALSE (w.activeOn (20261215));
    CHECK (w.nextDay (20261215, 0.0) == 20270101); // Freitag, 1. Januar 2027
    CHECK_FALSE (w.nextDay (20280101, 0.0).has_value());

    // Mitternacht: Start um 0:00 am Samstag, Prüfung von Fr 23:59:59 bis Sa 0:00:01
    ScheduleEntry m;
    m.time = 0.0;
    m.dates = { 20261212 };
    CHECK (m.due (20261212, 86399.5, 0.5));
    CHECK_FALSE (m.due (20261213, 86399.5, 0.5));
    // Start um 23:59:59,8 am Freitag, bemerkt erst nach Mitternacht
    ScheduleEntry late;
    late.time = 86399.8;
    late.dates = { 20261211 };
    CHECK (late.due (20261212, 86399.5, 0.5));
}

TEST_CASE ("Macros: Cues pro Tag spielen oder auslassen, ohne Anhäufen")
{
    Rig r;
    Cue* a = add (r.list, CueType::Memo, "1");
    Cue* b = add (r.list, CueType::Memo, "2");
    Cue* c = add (r.list, CueType::Memo, "3");
    Cue* d = add (r.list, CueType::Memo, "4");
    d->armed = false; // vom Designer deaktiviert, kommt in keinem Macro vor

    Macro kurz { "m1", "Kurzfassung", { { b->id, false }, { c->id, false } } };
    Macro gast { "m2", "Gastspiel", { { c->id, false } } };
    Macro normal { "m3", "Normal", {} };
    r.ws.settings.macros = { kurz, gast, normal };

    CHECK (applyMacro (r.ws, kurz) == 2);
    CHECK (a->armed);
    CHECK_FALSE (b->armed);
    CHECK_FALSE (c->armed);
    // nächster Tag: Gastspiel – 2 kommt zurück, 3 bleibt aus
    CHECK (applyMacro (r.ws, gast) == 1);
    CHECK (b->armed);
    CHECK_FALSE (c->armed);
    // Normal: alle Macro-Cues wieder an, der Designer-Cue 4 bleibt unberührt
    CHECK (applyMacro (r.ws, normal) == 1);
    CHECK (c->armed);
    CHECK_FALSE (d->armed);
    CHECK (findMacro (r.ws, "m2")->name == "Gastspiel");
    CHECK (findMacro (r.ws, "x") == nullptr);
    // gelöschter Cue im Macro stört nicht
    Macro alt { "m4", "Alt", { { "gibt-es-nicht", false } } };
    CHECK (applyMacro (r.ws, alt) == 0);

    // Playhead überspringt ausgelassene Cues nach GO
    applyMacro (r.ws, kurz);
    r.e().setPlayhead (r.list.id, a->id);
    r.go();
    CHECK (r.playheadNumber().empty()); // 2, 3 ausgelassen, 4 vom Designer deaktiviert → Ende der Liste
    applyMacro (r.ws, gast);
    r.e().setPlayhead (r.list.id, a->id);
    r.run (1.0);
    r.go();
    CHECK (r.playheadNumber() == "2");
    // Playhead steht auf einem ausgelassenen Cue (z. B. nach dem Anwenden eines Macros) → rückt vor
    applyMacro (r.ws, kurz);
    d->armed = true;
    r.e().setPlayhead (r.list.id, b->id);
    r.e().skipDisarmedPlayhead (r.list.id);
    CHECK (r.playheadNumber() == "4");

    // Spielplan: Macro je Tag
    ScheduleEntry e;
    e.macro = "m3";
    e.dayMacros = { { 20261224, "m1" }, { 20261231, "" } };
    CHECK (e.macroFor (20261223) == "m3");
    CHECK (e.macroFor (20261224) == "m1");
    CHECK (e.macroFor (20261231).empty());

    // Speichern und Laden
    r.ws.settings.schedule = { e };
    const auto json = r.ws.toJson();
    Workspace w2;
    std::string err;
    REQUIRE (w2.fromJson (json, err));
    REQUIRE (w2.settings.macros.size() == 3);
    CHECK (w2.settings.macros[0].name == "Kurzfassung");
    REQUIRE (w2.settings.macros[0].steps.size() == 2);
    CHECK (w2.settings.macros[0].steps[0].cue == b->id);
    CHECK_FALSE (w2.settings.macros[0].steps[0].play);
    CHECK (w2.settings.schedule[0].macro == "m3");
    CHECK (w2.settings.schedule[0].dayMacros.at (20261224) == "m1");
    CHECK (w2.settings.schedule[0].dayMacros.at (20261231).empty());
    CHECK (w2.toJson() == json);
}

TEST_CASE ("Spielplan: Vorwarnung und Starttag nach Mitternacht")
{
    ScheduleEntry e;
    e.id = "s1";
    e.rule = ScheduleEntry::Rule::Weekly;
    e.weekdays = 0x7f;
    e.time = 19.5 * 3600.0;
    const DayKey today = makeDay (2026, 12, 12);

    DayKey start = 0;
    // 10 Minuten vorher, Vorwarnzeit 5 Minuten: noch keine Warnung
    CHECK_FALSE (e.secondsUntil (today, 19.5 * 3600.0 - 600.0, 300.0, &start).has_value());
    // 4 Minuten vorher: Warnung mit 240 s
    auto left = e.secondsUntil (today, 19.5 * 3600.0 - 240.0, 300.0, &start);
    REQUIRE (left.has_value());
    CHECK (*left == doctest::Approx (240.0));
    CHECK (start == today);
    // genau zur Startzeit und danach: nicht mehr „bevorstehend“
    CHECK_FALSE (e.secondsUntil (today, 19.5 * 3600.0, 300.0).has_value());
    CHECK_FALSE (e.secondsUntil (today, 19.6 * 3600.0, 300.0).has_value());
    // deaktivierter Eintrag und ausgenommener Tag warnen nicht
    e.enabled = false;
    CHECK_FALSE (e.secondsUntil (today, 19.5 * 3600.0 - 60.0, 300.0).has_value());
    e.enabled = true;
    e.exceptions.insert (today);
    CHECK_FALSE (e.secondsUntil (today, 19.5 * 3600.0 - 60.0, 300.0).has_value());
    e.exceptions.clear();

    // Start kurz nach Mitternacht: Warnung am Vorabend gehört zum nächsten Tag
    e.time = 120.0;
    auto night = e.secondsUntil (today, 86400.0 - 60.0, 300.0, &start);
    REQUIRE (night.has_value());
    CHECK (*night == doctest::Approx (180.0));
    CHECK (start == addDays (today, 1));

    // dueDay: Start um 23:59 wird nach Mitternacht bemerkt, gehört aber zum Vortag
    e.time = 86400.0 - 30.0;
    auto d = e.dueDay (addDays (today, 1), 86400.0 - 40.0, 5.0);
    REQUIRE (d.has_value());
    CHECK (*d == today);
    // normaler Fall
    e.time = 19.5 * 3600.0;
    d = e.dueDay (today, 19.5 * 3600.0 - 1.0, 19.5 * 3600.0 + 1.0);
    REQUIRE (d.has_value());
    CHECK (*d == today);
    CHECK_FALSE (e.dueDay (today, 10.0, 11.0).has_value());
}

TEST_CASE ("Sitzungszustand: Rundlauf und Fehlerfälle")
{
    SessionState s;
    s.workspace = "C:/Shows/Märchen.avcs";
    s.workspaceName = "Märchen";
    s.savedAt = 1797000000;
    s.playheads["liste1"] = "cue7";
    s.playheads["liste2"] = "cue9";
    s.running = { "12 Musik", "13 Licht „Blau“" };
    s.skippedStarts = { { "s1", 20261212 }, { "s2", 20261213 } };

    SessionState back;
    REQUIRE (SessionState::fromJson (s.toJson(), back));
    CHECK (back == s);
    CHECK (back.savedAt == 1797000000);
    CHECK (back.playheads.at ("liste2") == "cue9");
    CHECK (back.skippedStarts.size() == 2);
    CHECK (back.running[1] == "13 Licht „Blau“");

    // savedAt gehört nicht zum Vergleich
    SessionState later = s;
    later.savedAt += 100;
    CHECK (later == s);
    later.playheads["liste1"] = "cue8";
    CHECK_FALSE (later == s);

    // kaputte oder fremde Dateien führen nicht zum Absturz
    SessionState untouched = s;
    CHECK_FALSE (SessionState::fromJson ("", untouched));
    CHECK_FALSE (SessionState::fromJson ("{kaputt", untouched));
    CHECK_FALSE (SessionState::fromJson ("[1,2]", untouched));
    CHECK (untouched == s);
    SessionState odd;
    REQUIRE (SessionState::fromJson (R"({"playheads":{"a":5,"b":"x"},"skipped":[["s",1],[1,2],"x"],"running":[1,"ok"]})", odd));
    CHECK (odd.playheads.size() == 1);
    CHECK (odd.skippedStarts.size() == 1);
    CHECK (odd.running.size() == 1);
}

TEST_CASE ("Workspace: Vorwarnzeit des Spielplans wird gespeichert")
{
    Workspace w;
    w.settings.scheduleWarnMinutes = 12;
    const auto file = std::filesystem::temp_directory_path() / "avc-warn-test.avcs";
    std::string err;
    REQUIRE (w.save (file.string(), err));
    Workspace back;
    REQUIRE (back.load (file.string(), err));
    CHECK (back.settings.scheduleWarnMinutes == 12);
    w.settings.scheduleWarnMinutes = 5;
    REQUIRE (w.save (file.string(), err));
    Workspace def;
    REQUIRE (def.load (file.string(), err));
    CHECK (def.settings.scheduleWarnMinutes == 5);
    std::filesystem::remove (file);
}

TEST_CASE ("Avantis: Szene als Bankwahl und Programmwechsel")
{
    using Bytes = std::vector<std::uint8_t>;
    CHECK (parseAvantisScene ("/scene 5") == 5);
    CHECK (parseAvantisScene (" Szene 500 ") == 500);
    CHECK (parseAvantisScene ("128") == 128);
    for (auto* bad : { "", "/scene", "/scene 0", "/scene 501", "/scene 5x", "/go", "99999999999" })
        CHECK (parseAvantisScene (bad) == 0);
    CHECK (avantisSceneBytes (1, 12) == Bytes { 0xBB, 0, 0, 0xCB, 0 });
    CHECK (avantisSceneBytes (128, 1) == Bytes { 0xB0, 0, 0, 0xC0, 127 });
    CHECK (avantisSceneBytes (129, 1) == Bytes { 0xB0, 0, 1, 0xC0, 0 });
    CHECK (avantisSceneBytes (500, 1) == Bytes { 0xB0, 0, 3, 0xC0, 115 });
    CHECK (avantisSceneBytes (1, 13).empty());

    auto w = std::make_unique<Workspace>();
    NetworkPatch np;
    np.avantis = true;
    np.midiChannel = 3;
    w->settings.networkPatches.push_back (np);
    auto r = std::make_unique<Workspace> (false);
    std::string err;
    REQUIRE (r->fromJson (w->toJson(), err));
    CHECK (r->settings.networkPatches.back().avantis);
    CHECK (r->settings.networkPatches.back().midiChannel == 3);
    CHECK_FALSE (r->settings.networkPatches.front().avantis);
}

TEST_CASE ("Taktraster")
{
    MediaTiming t;
    t.fileDuration = 60.0;
    CHECK (t.snapToBar (5.3) == doctest::Approx (5.3));
    t.bpm = 120.0; // Takt = 2 s
    t.firstBar = 0.5;
    CHECK (t.snapToBar (5.3) == doctest::Approx (4.5));
    CHECK (t.snapToBar (5.6) == doctest::Approx (6.5));
    CHECK (t.snapToBar (0.0) == doctest::Approx (0.5).epsilon (1.0));
}

TEST_CASE ("Cue-Marker starten ihren Cue beim ersten Durchlauf")
{
    Rig r;
    Cue* audio = add (r.list, CueType::Audio, "1");
    audio->audio.timing.fileDuration = 10.0;
    Cue* wait = add (r.list, CueType::Wait, "2");
    audio->markers.push_back ({ 3.0, wait->id });
    audio->markers.push_back ({ 1.0, audio->id }); // auf sich selbst: wird ignoriert
    r.go ();
    r.run (2.5);
    CHECK_FALSE (r.e().isActive (*wait));
    r.run (3.5);
    CHECK (r.e().isActive (*wait));

    auto w = std::make_unique<Workspace>();
    auto c = makeCue (CueType::Audio);
    c->markers = { { 3.5, "abc" } };
    c->audio.timing.bpm = 90.0;
    c->audio.timing.beatsPerBar = 3;
    w->lists.front()->addChild (std::move (c));
    auto copy = std::make_unique<Workspace> (false);
    std::string err;
    REQUIRE (copy->fromJson (w->toJson(), err));
    const Cue& back = *copy->lists.front()->children.back();
    CHECK (back.markers == std::vector<CueMarker> { { 3.5, "abc" } });
    CHECK (back.audio.timing.bpm == doctest::Approx (90.0));
    CHECK (back.audio.timing.beatsPerBar == 3);
    CHECK (back.clone (true)->markers == back.markers);
}

TEST_CASE ("Pegel mehrerer Cues ändern")
{
    auto group = makeCue (CueType::Group);
    Cue* a = group->addChild (makeCue (CueType::Audio));
    Cue* v = group->addChild (makeCue (CueType::Video));
    group->addChild (makeCue (CueType::Memo));
    a->audio.mainDb = -6.0;
    v->video.mainDb = kSilentDb;
    CHECK (adjustLevels ({ group.get(), a }, 3.0, true) == 1); // stumm bleibt stumm, a nur einmal
    CHECK (a->audio.mainDb == doctest::Approx (-3.0));
    CHECK (adjustLevels ({ group.get() }, 40.0, false) == 2);
    CHECK (a->audio.mainDb == doctest::Approx (12.0));
    CHECK (v->video.mainDb == doctest::Approx (12.0));
}

TEST_CASE ("Licht: ArtDmx aufnehmen und Farbfilter anwenden")
{
    std::vector<std::uint8_t> p (18 + 4, 0);
    std::memcpy (p.data(), "Art-Net", 8);
    p[9] = 0x50; p[14] = 1; p[17] = 4;
    p[18] = 255; p[19] = 128; p[20] = 0; p[21] = 51;
    CapturedUniverses u;
    CHECK (readArtDmx (p.data(), p.size(), u));
    CHECK_FALSE (readArtDmx (p.data(), 10, u));
    p[9] = 0x20;
    CHECK_FALSE (readArtDmx (p.data(), p.size(), u));

    Fixture rgb;
    rgb.name = "1"; rgb.universe = 1; rgb.address = 1;
    rgb.channels = { "red", "green", "blue", "white" };
    Fixture other;
    other.universe = 2;
    const auto levels = levelsFromUniverses ({ rgb, other }, u);
    REQUIRE (levels.size() == 4);
    CHECK (levels[0].value == doctest::Approx (100.0));
    CHECK (levels[1].value == doctest::Approx (50.2));
    CHECK (levels[3].value == doctest::Approx (20.0));

    std::vector<LightLevel> l;
    CHECK (applyGel (l, { rgb, other }, kGels[3]) == 1);
    REQUIRE (l.size() == 4);
    CHECK (l[0].value == doctest::Approx (89.0));
    CHECK (l[3].value == doctest::Approx (0.0));
    CHECK (applyGel (l, { rgb, other }, kGels[0]) == 1);
    CHECK (l.size() == 4);
    CHECK (l[3].value == doctest::Approx (100.0));
}

TEST_CASE ("Cue-Marker folgen Schleifen, Überblendung und Devamp")
{
    Rig r;
    Cue* audio = add (r.list, CueType::Audio, "1");
    audio->audio.timing.fileDuration = 10.0;
    audio->audio.timing.sliceMarkers = { 2.0 };
    audio->audio.timing.sliceCounts = { -1, 1 };   // Endlosschleife über die ersten 2 s
    Cue* wait = add (r.list, CueType::Wait, "2");
    wait->control.waitDuration = 30.0;
    audio->markers.push_back ({ 3.0, wait->id });
    r.go ();
    r.run (7.0);
    CHECK_FALSE (r.e().isActive (*wait));
    r.e().devampCue (audio->id, DevampMode::NextSlice, r.now);
    r.run (8.5); // laufender Durchgang endet bei 8 s, Marker bei 9 s
    CHECK_FALSE (r.e().isActive (*wait));
    r.run (9.5);
    CHECK (r.e().isActive (*wait));

    Rig x;
    Cue* loop = add (x.list, CueType::Audio, "1");
    loop->audio.timing.fileDuration = 10.0;
    loop->audio.timing.sliceMarkers = { 4.0 };
    loop->audio.timing.sliceCounts = { 3, 1 };
    loop->audio.timing.loopCrossfade = 1.0;        // 3 Durchgänge dauern 4 + 3 + 3 = 10 s
    Cue* w2 = add (x.list, CueType::Wait, "2");
    loop->markers.push_back ({ 5.0, w2->id });
    x.go ();
    x.run (10.5);
    CHECK_FALSE (x.e().isActive (*w2));
    x.run (11.5);
    CHECK (x.e().isActive (*w2));
}

TEST_CASE ("Ungültiges UTF-8 wird erkannt und bricht das Speichern nicht ab")
{
    CHECK (isValidUtf8 ("/cue/1/name Vorhang \xc3\xa4 \xe2\x82\xac \xf0\x9f\x8e\xad"));
    CHECK_FALSE (isValidUtf8 ("/ab\xff"));
    CHECK_FALSE (isValidUtf8 ("abgeschnitten \xc3"));
    CHECK_FALSE (isValidUtf8 ("\xc0\xaf"));       // zu lang kodiert
    CHECK_FALSE (isValidUtf8 ("\xed\xa0\x80"));   // Ersatzzeichen-Hälfte

    Workspace w;
    w.lists.front()->name = "kaputt \xff";
    CHECK_NOTHROW (w.toJson());
}

TEST_CASE ("Audio-Wache: Ausfall melden, nicht still wechseln, zurückkehren")
{
    using A = DeviceWatch::Action;
    DeviceWatch d;
    CHECK (d.update (true, true, "ASIO", "Avantis") == A::None);
    CHECK (d.name() == "Avantis");
    CHECK (d.update (true, true, "ASIO", "Karte 2") == A::None);   // bewusst umgestellt
    CHECK (d.name() == "Karte 2");
    d.want ("ASIO", "Avantis");
    CHECK (d.update (false, true, "Windows Audio", "Lautsprecher") == A::Lost); // Windows hat ausgewichen
    CHECK (d.lost());
    CHECK (d.name() == "Avantis");
    CHECK (d.update (false, false, "ASIO", "") == A::None);
    CHECK (d.update (true, false, "ASIO", "") == A::Reopen);
    CHECK (d.update (true, true, "ASIO", "Avantis") == A::Restored);
    CHECK_FALSE (d.lost());
    for (int i = 0; i < 7; ++i) CHECK (d.update (true, false, "ASIO", "") == A::None);
    CHECK (d.update (true, false, "ASIO", "") == A::Lost);        // steht in der Liste, läuft aber nicht
}

TEST_CASE ("Verspäteter Start: Cue endet erst mit der Wiedergabe")
{
    Rig r;
    Cue* audio = add (r.list, CueType::Audio, "1");
    audio->audio.timing.fileDuration = 2.0;
    r.host.deferred = true;
    r.go ();
    r.run (3.0);
    CHECK (r.e().isActive (*audio));   // wartet noch, obwohl die Dauer schon vorbei wäre
    r.host.deferred = false;
    r.run (4.0);
    CHECK (r.e().isActive (*audio));
}

TEST_CASE ("Aufräumen: zwei beendete Cues vor und hinter einem laufenden stürzen nicht ab")
{
    Rig r;
    Cue* a = add (r.list, CueType::Audio, "1");
    Cue* b = add (r.list, CueType::Audio, "2");
    Cue* c = add (r.list, CueType::Audio, "3");
    a->audio.timing.fileDuration = c->audio.timing.fileDuration = 1.0;
    b->audio.timing.fileDuration = 60.0;
    r.go (); r.go (); r.go ();
    r.run (3.0); // 1 und 3 enden im selben Takt
    CHECK (r.e().isActive (*b));
    CHECK_FALSE (r.e().isActive (*a));
    CHECK_FALSE (r.e().isActive (*c));
}

TEST_CASE ("Audio-Wache: während der Geräteauswahl gilt die Wahl des Nutzers")
{
    using A = DeviceWatch::Action;
    DeviceWatch d;
    d.want ("ASIO", "Avantis");
    for (int i = 0; i < 20; ++i) CHECK (d.update (true, false, "ASIO", "", true) == A::None); // „kein Gerät“
    CHECK_FALSE (d.lost());
    d.want ("ASIO", "Avantis");
    CHECK (d.update (false, false, "ASIO", "", true) == A::Lost);                             // abgezogen
    CHECK (d.update (true, false, "ASIO", "", true) == A::None);
    CHECK (d.update (false, true, "ASIO", "Karte 2", true) == A::Restored);
}

TEST_CASE ("Panik beendet einen noch ladenden Cue sofort")
{
    Rig r;
    Cue* audio = add (r.list, CueType::Audio, "1");
    audio->audio.timing.fileDuration = 30.0;
    r.host.deferred = true;
    r.go ();
    r.run (0.5);
    r.e().panic (0.5);
    CHECK_FALSE (r.e().isActive (*audio));
}

TEST_CASE ("Beschädigte Eingaben lösen keine Ausnahme aus")
{
    // Workspace: Feld mit falschem Typ (Fund aus dem Zufallstest) – false mit Fehlertext, Arbeitsstand bleibt unverändert
    Workspace w;
    w.addList();
    const std::string before = w.toJson();
    std::string err;
    CHECK_FALSE (w.fromJson (R"({"format":"avc-studio","version":1,"settings":{"fixtures":5,"patches":[{"id":7}],"light":{"fixtures":[{"channels":3}]}}})", err));
    CHECK_FALSE (w.fromJson (R"({"format":-1})", err));
    CHECK_FALSE (w.fromJson (R"({"format":"avc-studio","version":"x"})", err));
    CHECK (w.toJson() == before);
    // Einfügen aus der Zwischenablage: Müll darf keine Ausnahme auslösen
    CHECK_NOTHROW ((void) w.cuesFromJson (R"({"format":"avc-studio-cues","cues":[{"id":5,"children":"x"},[],7]})", true));
    CHECK_NOTHROW ((void) w.cuesFromJson (R"({"format":"avc-studio-cues","cues":"x"})", true));

    // Lichtbefehl: Zahlen, die in kein long passen
    std::vector<Fixture> fixtures;
    for (int n = 1; n <= 4; ++n)
    {
        Fixture f;
        f.name = std::to_string (n);
        f.address = n;
        fixtures.push_back (f);
    }
    (void) parseLightCommand ("1-999999999999999999999 @ 50", fixtures);
    (void) parseLightCommand ("99999999999999999999 @ 50\n1 @ 1e999", fixtures);
    (void) parseLightCommand ("1-2000000000 @ 10", fixtures);
}

TEST_CASE ("Avantis: Kanal stumm und frei (Mute)")
{
    using Bytes = std::vector<std::uint8_t>;
    // Basiskanal 12 → MIDI-Kanal 12 = 0x0B; Eingang 5 = Note 04
    CHECK (avantisBytes ("/mute Eingang 5 an", 12) == Bytes { 0x9B, 0x04, 0x7F, 0x9B, 0x04, 0x00 });
    CHECK (avantisBytes ("/mute eingang 5 aus", 12) == Bytes { 0x9B, 0x04, 0x3F, 0x9B, 0x04, 0x00 });
    CHECK (avantisBytes ("/mute 96 an", 12) == Bytes { 0x9B, 0x5F, 0x7F, 0x9B, 0x5F, 0x00 });
    // Kanalart bestimmt MIDI-Kanal (N+x) und Notenbereich
    CHECK (avantisBytes ("/mute aux 3 an", 1) == Bytes { 0x92, 0x02, 0x7F, 0x92, 0x02, 0x00 });
    CHECK (avantisBytes ("/mute staux 1 aus", 1) == Bytes { 0x92, 0x40, 0x3F, 0x92, 0x40, 0x00 });
    CHECK (avantisBytes ("/mute dca 1 an", 1) == Bytes { 0x94, 0x36, 0x7F, 0x94, 0x36, 0x00 });
    CHECK (avantisBytes ("/mute mutegruppe 8 an", 1) == Bytes { 0x94, 0x4D, 0x7F, 0x94, 0x4D, 0x00 });
    CHECK (avantisBytes ("/mute fxreturn 12 an", 1) == Bytes { 0x94, 0x2B, 0x7F, 0x94, 0x2B, 0x00 });
    // Szenen funktionieren weiter
    CHECK (avantisBytes ("/scene 1", 12) == avantisSceneBytes (1, 12));
    // Ungültiges
    for (auto* bad : { "/mute", "/mute 5", "/mute Eingang 0 an", "/mute Eingang 97 an", "/mute dca 17 an", "/mute main 4 an",
                       "/mute Eingang 5 vielleicht", "/mute foo 5 an", "/mute 5 an extra", "/mute 99999999999 an" })
    {
        CHECK_FALSE (parseAvantisMute (bad).has_value());
        CHECK (avantisBytes (bad, 12).empty());
        CHECK_FALSE (avantisMessageError (bad).empty());
    }
    CHECK (avantisMessageError ("/mute Eingang 5 an").empty());
    CHECK (avantisMessageError ("/scene 7").empty());
    // Rundlauf Text → Struktur → Text
    const auto m = parseAvantisMute ("/mute Stereo-Gruppe 2 an");
    CHECK_FALSE (m.has_value()); // Beschriftung ist kein Schlüsselwort; Schlüssel: stgruppe
    const auto m2 = parseAvantisMute ("/mute stgruppe 2 an");
    REQUIRE (m2.has_value());
    CHECK (avantisMuteText (*m2) == "/mute stgruppe 2 an");
    CHECK (avantisBytes ("/mute Eingang 5 an", 13).empty());
}

TEST_CASE ("Avantis: Pegel per NRPN")
{
    using Bytes = std::vector<std::uint8_t>;
    // 0 dB = 0x6B, −10 dB = 0x57, +10 dB = 0x7F, −∞ = 0 (Beispielwerte aus dem A&H-Protokoll)
    CHECK (avantisBytes ("/fader eingang 5 0", 12) == Bytes { 0xBB, 0x63, 0x04, 0xBB, 0x62, 0x17, 0xBB, 0x06, 0x6B });
    CHECK (avantisBytes ("/fader dca 2 -10", 1) == Bytes { 0xB4, 0x63, 0x37, 0xB4, 0x62, 0x17, 0xB4, 0x06, 0x57 });
    CHECK (avantisBytes ("/fader 1 10", 12).back() == 0x7F);
    CHECK (avantisBytes ("/fader 1 -inf", 12).back() == 0x00);
    CHECK (avantisBytes ("/fader aux 3 -5,5 dB", 1).empty()); // „dB“ als eigenes Wort ist ungültig
    CHECK (avantisBytes ("/fader aux 3 -5,5db", 1).back() == (std::uint8_t) std::lround ((-5.5 + 54.0) / 64.0 * 127.0));
    CHECK (avantisBytes ("/fader 2 -54", 12).back() == 0x00);
    for (auto* bad : { "/fader", "/fader 1", "/fader 1 11", "/fader 1 -55", "/fader 97 0", "/fader dca 17 0", "/fader 1 abc", "/fader 1 nan", "/fader 1 1e999" })
    {
        CHECK_FALSE (parseAvantisFader (bad).has_value());
        CHECK_FALSE (avantisMessageError (bad).empty());
    }
    const auto f = parseAvantisFader ("/fader stgruppe 2 -7.5");
    REQUIRE (f.has_value());
    CHECK (avantisFaderText (*f) == "/fader stgruppe 2 -7.5");
    CHECK (avantisMessageError (withFadeValue ("/fader dca 2", -3.0)).empty()); // Fade hängt den Wert an
    CHECK (avantisMessageError (withFadeValue ("/fader dca 2 #v", -3.0)).empty());
}

TEST_CASE ("Pulte: dLive (S3000/S7000) und SQ")
{
    using Bytes = std::vector<std::uint8_t>;
    const auto dl = AvantisConsole::DLive, sq = AvantisConsole::SQ;
    // dLive: größere Kanalzahlen, gleiche Nachrichtenform (Werte aus dem dLive-MIDI-Protokoll V1.9)
    CHECK (avantisBytes ("/mute eingang 128 an", 1, dl) == Bytes { 0x90, 0x7F, 0x7F, 0x90, 0x7F, 0x00 });
    CHECK (avantisBytes ("/mute eingang 97 an", 1, AvantisConsole::Avantis).empty());
    CHECK (avantisBytes ("/mute main 6 an", 1, dl) == Bytes { 0x94, 0x35, 0x7F, 0x94, 0x35, 0x00 });
    CHECK (avantisBytes ("/mute dca 24 aus", 1, dl) == Bytes { 0x94, 0x4D, 0x3F, 0x94, 0x4D, 0x00 });
    CHECK (avantisBytes ("/mute mutegruppe 8 an", 1, dl) == Bytes { 0x94, 0x55, 0x7F, 0x94, 0x55, 0x00 });
    CHECK (avantisBytes ("/mute stgruppe 31 an", 1, dl) == Bytes { 0x91, 0x5E, 0x7F, 0x91, 0x5E, 0x00 });
    CHECK (avantisBytes ("/mute stfxsend 16 an", 1, dl) == Bytes { 0x94, 0x1F, 0x7F, 0x94, 0x1F, 0x00 });
    CHECK (avantisBytes ("/mute fxreturn 16 an", 1, dl) == Bytes { 0x94, 0x2F, 0x7F, 0x94, 0x2F, 0x00 });
    CHECK (avantisBytes ("/fader eingang 1 0", 1, dl) == Bytes { 0xB0, 0x63, 0x00, 0xB0, 0x62, 0x17, 0xB0, 0x06, 0x6B });
    CHECK (avantisBytes ("/scene 500", 1, dl) == Bytes { 0xB0, 0, 3, 0xC0, 115 });

    // SQ: Mute und Pegel über NRPN-Parameter (Beispiele aus dem SQ-MIDI-Protokoll)
    CHECK (avantisBytes ("/mute eingang 1 an", 1, sq) == Bytes { 0xB0, 0x63, 0x00, 0xB0, 0x62, 0x00, 0xB0, 0x06, 0x00, 0xB0, 0x26, 0x01 });
    CHECK (avantisBytes ("/mute eingang 1 aus", 1, sq) == Bytes { 0xB0, 0x63, 0x00, 0xB0, 0x62, 0x00, 0xB0, 0x06, 0x00, 0xB0, 0x26, 0x00 });
    CHECK (avantisBytes ("/mute mutegruppe 4 an", 7, sq) == Bytes { 0xB6, 0x63, 0x04, 0xB6, 0x62, 0x03, 0xB6, 0x06, 0x00, 0xB6, 0x26, 0x01 });
    CHECK (avantisBytes ("/mute dca 8 an", 1, sq) == Bytes { 0xB0, 0x63, 0x02, 0xB0, 0x62, 0x07, 0xB0, 0x06, 0x00, 0xB0, 0x26, 0x01 });
    CHECK (avantisBytes ("/mute main 1 an", 1, sq) == Bytes { 0xB0, 0x63, 0x00, 0xB0, 0x62, 0x44, 0xB0, 0x06, 0x00, 0xB0, 0x26, 0x01 });
    CHECK (avantisBytes ("/mute eingang 49 an", 1, sq).empty());
    CHECK (avantisBytes ("/mute stgruppe 1 an", 1, sq).empty()); // gibt es an der SQ nicht
    CHECK (avantisBytes ("/mute eingang 1 an", 16, sq).size() == 12);
    CHECK (avantisBytes ("/mute eingang 1 an", 13, AvantisConsole::Avantis).empty());
    // Pegel (Linear Taper): 0 dB = 76 5C, +10 dB = 7F 7F, −inf = 00 00 (Tabelle des SQ-Protokolls)
    CHECK (avantisBytes ("/fader eingang 1 0", 1, sq) == Bytes { 0xB0, 0x63, 0x40, 0xB0, 0x62, 0x00, 0xB0, 0x06, 0x76, 0xB0, 0x26, 0x5C });
    CHECK (avantisBytes ("/fader eingang 1 10", 1, sq) == Bytes { 0xB0, 0x63, 0x40, 0xB0, 0x62, 0x00, 0xB0, 0x06, 0x7F, 0xB0, 0x26, 0x7F });
    CHECK (avantisBytes ("/fader eingang 1 -inf", 1, sq) == Bytes { 0xB0, 0x63, 0x40, 0xB0, 0x62, 0x00, 0xB0, 0x06, 0x00, 0xB0, 0x26, 0x00 });
    CHECK (avantisBytes ("/fader eingang 1 -10", 1, sq)[8] == 0x6D);
    CHECK (avantisBytes ("/fader eingang 1 -10", 1, sq)[11] == 0x39);
    CHECK (avantisBytes ("/fader eingang 1 -30", 1, sq)[8] == 0x5A);
    CHECK (avantisBytes ("/fader eingang 1 -30", 1, sq)[11] == 0x72);
    CHECK (avantisBytes ("/fader eingang 1 5", 1, sq)[8] == 0x7B);
    CHECK (std::abs ((int) avantisBytes ("/fader eingang 1 5", 1, sq)[11] - 0x2E) <= 1); // Tabelle: 7B 2E (Formel weicht um höchstens einen Schritt ab)
    CHECK (avantisBytes ("/fader dca 1 0", 1, sq)[2] == 0x4F);
    CHECK (avantisBytes ("/fader dca 1 0", 1, sq)[5] == 0x20);
    CHECK (avantisBytes ("/fader main 1 0", 1, sq)[5] == 0x00);
    CHECK (avantisBytes ("/fader eingang 1 -61", 1, sq).empty()); // unterhalb der Tabelle
    CHECK (avantisBytes ("/fader mutegruppe 1 0", 1, sq).empty());
    // Szenen: SQ bis 300
    CHECK (avantisBytes ("/scene 7", 1, sq) == Bytes { 0xB0, 0x00, 0x00, 0xC0, 0x06 });
    CHECK (avantisBytes ("/scene 156", 1, sq) == Bytes { 0xB0, 0x00, 0x01, 0xC0, 0x1B });
    CHECK (avantisBytes ("/scene 300", 1, sq) == Bytes { 0xB0, 0x00, 0x02, 0xC0, 0x2B });
    CHECK (avantisBytes ("/scene 301", 1, sq).empty());
    CHECK (avantisMessageError ("/mute eingang 48 an", sq).empty());
    CHECK_FALSE (avantisMessageError ("/mute eingang 49 an", sq).empty());
    CHECK (avantisBytes ("/fader eingang 1 -40", 1, sq)[8] == 0x51);
    CHECK (avantisBytes ("/fader eingang 1 -40", 1, sq)[11] == 0x4F);
    // Rundreise des Textes
    const auto f = parseAvantisFader ("/fader aux 3 -12,5", sq);
    REQUIRE (f);
    CHECK (avantisFaderText (*f, sq) == "/fader aux 3 -12.5");
}

TEST_CASE ("Pulte: Sends, Panorama und Softkeys")
{
    using Bytes = std::vector<std::uint8_t>;
    const auto av = AvantisConsole::Avantis, dl = AvantisConsole::DLive, sq = AvantisConsole::SQ;

    // SQ: Beispiele aus dem SQ-MIDI-Protokoll
    CHECK (avantisBytes ("/send eingang 40 aux 5 -20", 1, sq).size() == 12);
    {
        const auto b = avantisBytes ("/send eingang 40 aux 5 -20", 1, sq); // Ip40 → Aux5: MB 44, LB 1C
        CHECK (b[2] == 0x44);
        CHECK (b[5] == 0x1C);
    }
    {
        const auto b = avantisBytes ("/send eingang 36 fxsend 3 -12", 14, sq); // Ip36 → FX3 auf Kanal 14: BD 63 4D BD 62 22
        CHECK (Bytes (b.begin(), b.begin() + 6) == Bytes { 0xBD, 0x63, 0x4D, 0xBD, 0x62, 0x22 });
    }
    {
        const auto b = avantisBytes ("/send eingang 1 fxsend 1 0", 1, sq); // Ip1 → FX1: 4C 14
        CHECK (b[2] == 0x4C);
        CHECK (b[5] == 0x14);
    }
    CHECK (avantisBytes ("/pan eingang 1 mitte", 1, sq) == Bytes { 0xB0, 0x63, 0x50, 0xB0, 0x62, 0x00, 0xB0, 0x06, 0x3F, 0xB0, 0x26, 0x7F });
    CHECK (avantisBytes ("/pan eingang 1 -100", 1, sq) == Bytes { 0xB0, 0x63, 0x50, 0xB0, 0x62, 0x00, 0xB0, 0x06, 0x00, 0xB0, 0x26, 0x00 });
    CHECK (avantisBytes ("/pan eingang 1 100", 1, sq)[8] == 0x7F);
    CHECK (avantisBytes ("/pan gruppe 1 0", 1, sq)[5] == 0x30);   // Grp1 → LR: 50 30
    CHECK (avantisBytes ("/pan fxreturn 1 0", 1, sq)[5] == 0x3C); // FX1Rtn → LR: 50 3C
    CHECK (avantisBytes ("/softkey 1", 1, sq) == Bytes { 0x90, 0x30, 0x7F, 0x80, 0x30, 0x00 });
    CHECK (avantisBytes ("/softkey 7", 5, sq) == Bytes { 0x94, 0x36, 0x7F, 0x84, 0x36, 0x00 }); // Softkey 7 auf Kanal 5
    CHECK (avantisBytes ("/softkey 16", 1, sq)[1] == 0x3F);

    // Avantis/dLive: Send per SysEx (Eingang 5 an Aux 2 mit 0 dB)
    for (auto c : { av, dl })
    {
        const auto b = avantisBytes ("/send eingang 5 aux 2 0", 12, c);
        REQUIRE (b.size() == 15);
        CHECK (Bytes (b.begin(), b.begin() + 8) == Bytes { 0xF0, 0x00, 0x00, 0x1A, 0x50, 0x10, 0x01, 0x00 });
        CHECK (b[8] == 11);          // Quellkanal N
        CHECK (b[9] == 0x0D);
        CHECK (b[10] == 4);          // Eingang 5
        CHECK (b[11] == 11 + 2);     // Ziel: Aux liegt auf N+2
        CHECK (b[12] == 1);          // Aux 2
        CHECK (b[13] == 0x6B);       // 0 dB: (0+54)/64*127 = 107,2 → 107
        CHECK (b[14] == 0xF7);
    }
    CHECK (avantisBytes ("/send eingang 5 aux 2 -inf", 12, av)[13] == 0);
    CHECK (avantisBytes ("/send eingang 128 stfxsend 16 10", 1, dl).size() == 15);
    CHECK (avantisBytes ("/send eingang 128 aux 1 0", 1, av).empty());   // Avantis hat nur 96 Eingänge

    // Gültigkeit je Pult
    CHECK (avantisMessageError ("/send eingang 5 aux 2 -10", av).empty());
    CHECK (avantisMessageError ("/send 5 fxsend 1 -10", dl).empty());
    CHECK_FALSE (avantisMessageError ("/send eingang 5 matrix 1 -10", dl).empty()); // Matrix-Sends sind nicht freigegeben
    CHECK_FALSE (avantisMessageError ("/send dca 1 aux 1 -10", av).empty());        // Quelle nur Eingang
    CHECK_FALSE (avantisMessageError ("/send eingang 5 aux 13 -10", sq).empty());   // SQ hat 12 Aux
    CHECK_FALSE (avantisMessageError ("/send eingang 5 staux 1 -10", sq).empty());  // SQ hat keine Stereo-Aux
    CHECK_FALSE (avantisMessageError ("/send eingang 5 matrix 1 -10", sq).empty());
    CHECK (avantisMessageError ("/pan eingang 5 -30", sq).empty());
    CHECK_FALSE (avantisMessageError ("/pan eingang 5 -30", av).empty());           // Panorama nur SQ (nicht dokumentiert für Avantis/dLive)
    CHECK_FALSE (avantisMessageError ("/pan eingang 5 101", sq).empty());
    CHECK_FALSE (avantisMessageError ("/pan aux 1 0", sq).empty());
    CHECK_FALSE (avantisMessageError ("/softkey 1", dl).empty());                   // Softkeys nur SQ
    CHECK_FALSE (avantisMessageError ("/softkey 17", sq).empty());
    CHECK_FALSE (avantisMessageError ("/softkey 0", sq).empty());

    // Text-Rundreise
    const auto s = parseAvantisSend ("/send eingang 5 aux 2 -12,5", av);
    REQUIRE (s);
    CHECK (avantisSendText (*s, av) == "/send eingang 5 aux 2 -12.5");
    const auto pn = parseAvantisPan ("/pan eingang 3 +25%", sq);
    REQUIRE (pn);
    CHECK (pn->percent == 25);
    CHECK (avantisPanText (*pn, sq) == "/pan eingang 3 25");
}

TEST_CASE ("Pulte: Midas M32 und Yamaha CL, TF, DM7")
{
    using namespace avc;
    auto str = [] (const std::vector<std::uint8_t>& b) { return std::string (b.begin(), b.end()); };
    auto has = [] (const std::vector<std::uint8_t>& b, const std::string& s) { return std::string (b.begin(), b.end()).find (s) != std::string::npos; };

    // Bezeichner, Ports, Übertragungsart
    AvantisConsole c {};
    CHECK (avantisConsoleFromKey ("dm7", c));
    CHECK (c == AvantisConsole::DM7);
    CHECK (avantisConsoleFromKey ("midas", c));
    CHECK (c == AvantisConsole::M32);
    CHECK (! avantisConsoleFromKey ("unbekannt", c));
    CHECK (avantisDefaultPort (AvantisConsole::M32) == 10023);
    CHECK (avantisDefaultPort (AvantisConsole::DM7) == 49900);
    CHECK (avantisDefaultPort (AvantisConsole::YamahaCL) == 49280);
    CHECK (avantisIsUdp (AvantisConsole::M32));
    CHECK (! avantisIsUdp (AvantisConsole::YamahaTF));

    // Yamaha CL/TF: Textbefehle, Zähler ab 0
    auto m = avantisBytes ("/mute eingang 1 an", 1, AvantisConsole::YamahaCL);
    CHECK (str (m) == "set MIXER:Current/InCh/Fader/On 0 0 0\n");
    auto f = avantisBytes ("/fader eingang 5 -10", 1, AvantisConsole::YamahaTF);
    CHECK (str (f) == "set MIXER:Current/InCh/Fader/Level 4 0 -1000\n");
    auto fi = avantisBytes ("/fader eingang 5 -inf", 1, AvantisConsole::YamahaCL);
    CHECK (str (fi) == "set MIXER:Current/InCh/Fader/Level 4 0 -32768\n");
    CHECK (str (avantisBytes ("/scene 7", 1, AvantisConsole::YamahaCL)) == "ssrecall_ex MIXER:Lib/Scene 7\n");
    CHECK (str (avantisBytes ("/scene 7", 1, AvantisConsole::YamahaTF)) == "ssrecall_ex scene_a 7\n");
    CHECK (avantisBytes ("/scene 100", 1, AvantisConsole::YamahaTF).empty());
    CHECK (avantisBytes ("/mute eingang 65", 1, AvantisConsole::YamahaCL).empty());
    CHECK (avantisBytes ("/mute dca 1 an", 1, AvantisConsole::YamahaCL).empty());

    // Yamaha DM7: OSC über UDP, Zähler ab 1 im Pfad
    auto d1 = avantisBytes ("/fader eingang 61 -20", 1, AvantisConsole::DM7);
    CHECK (has (d1, "/yosc:req/set/MIXER:Current/InCh/Fader/Level/61"));
    OscMessage om;
    auto dec = [&om] (const std::vector<std::uint8_t>& b) { std::vector<OscMessage> v; bool ok = decodeOsc (b.data(), b.size(), v) && v.size() == 1; if (ok) om = v[0]; return ok; };
    CHECK (dec (d1));
    CHECK (om.args.size() == 1);
    CHECK (om.args[0].i == -2000);
    auto d2 = avantisBytes ("/mute mix 3 an", 1, AvantisConsole::DM7);
    CHECK (has (d2, "/yosc:req/set/MIXER:Current/Mix/Fader/On/3"));
    auto d3 = avantisBytes ("/mute mutegruppe 2 an", 1, AvantisConsole::DM7);
    CHECK (has (d3, "MuteGrpCtrl/On/2"));
    auto d4 = avantisBytes ("/scene 12", 1, AvantisConsole::DM7);
    CHECK (has (d4, "/yosc:req/ssrecallt_ex"));
    CHECK (has (d4, "scene_a"));
    CHECK (has (d4, "12.00"));
    auto d5 = avantisBytes ("/send eingang 4 mix 2 -6", 1, AvantisConsole::DM7);
    CHECK (has (d5, "/yosc:req/set/MIXER:Current/InCh/ToMix/Level/4/2"));
    auto d6 = avantisBytes ("/pan eingang 3 100", 1, AvantisConsole::DM7);
    CHECK (has (d6, "InCh/ToSt/Pan/3"));

    // Midas M32: OSC über UDP, Zähler mit zwei Stellen, Mute „on“ = 0
    auto x1 = avantisBytes ("/mute eingang 5 an", 1, AvantisConsole::M32);
    CHECK (has (x1, "/ch/05/mix/on"));
    CHECK (dec (x1));
    CHECK (om.args[0].i == 0);
    auto x2 = avantisBytes ("/fader eingang 1 0", 1, AvantisConsole::M32);
    CHECK (dec (x2));
    CHECK (om.args[0].f == doctest::Approx (0.75f));   // 0 dB = 0,75
    auto x3 = avantisBytes ("/fader eingang 1 -10", 1, AvantisConsole::M32);
    CHECK (dec (x3));
    CHECK (om.args[0].f == doctest::Approx (0.5f));
    auto x4 = avantisBytes ("/fader bus 3 -inf", 1, AvantisConsole::M32);
    CHECK (has (x4, "/bus/03/mix/fader"));
    CHECK (dec (x4));
    CHECK (om.args[0].f == 0.0f);
    auto x5 = avantisBytes ("/send eingang 2 bus 7 -10", 1, AvantisConsole::M32);
    CHECK (has (x5, "/ch/02/mix/07/level"));
    auto x6 = avantisBytes ("/pan eingang 2 mitte", 1, AvantisConsole::M32);
    CHECK (has (x6, "/ch/02/mix/pan"));
    CHECK (dec (x6));
    CHECK (om.args[0].f == doctest::Approx (0.5f));
    CHECK (has (avantisBytes ("/mute dca 3 an", 1, AvantisConsole::M32), "/dca/3/on"));
    CHECK (avantisBytes ("/scene 3", 1, AvantisConsole::M32).empty());
    CHECK (avantisBytes ("/mute eingang 33 an", 1, AvantisConsole::M32).empty());
}

TEST_CASE ("OSC-Auslöser je Cue wird gespeichert")
{
    using namespace avc;
    auto ws = std::make_unique<Workspace>();
    auto c = std::make_unique<Cue>();
    c->type = CueType::Memo;
    c->oscTrigger = "/licht/an";
    ws->lists.front()->addChild (std::move (c));
    auto ws2 = std::make_unique<Workspace>();
    std::string err;
    REQUIRE (ws2->fromJson (ws->toJson (false), err));
    CHECK (ws2->lists.front()->children.front()->oscTrigger == "/licht/an");
}

TEST_CASE ("Timecode-Nachlauf: Fenster")
{
    using namespace avc;
    CHECK (timecodeChaseDue (10.0, 10.0));
    CHECK (timecodeChaseDue (10.0, 40.0));
    CHECK_FALSE (timecodeChaseDue (10.0, 9.9));
    CHECK_FALSE (timecodeChaseDue (-1.0, 50.0));
    CHECK_FALSE (timecodeChaseDue (10.0, 700.0));
    CHECK (timecodeChaseDue (10.0, 700.0, 1000.0));
}

TEST_CASE ("Zugangscodes und Rollen")
{
    using namespace avc;
    std::string err;
    auto codes = parseAccessCodes ("1111=ansehen, 2222=steuern; 3333 = bearbeiten", &err);
    REQUIRE (err.empty());
    REQUIRE (codes.size() == 3);
    CHECK (accessRoleFor ("", "", {}) == AccessRole::Edit);                 // ohne Schutz offen
    CHECK (accessRoleFor ("x", "geheim", codes) == AccessRole::None);
    CHECK (accessRoleFor ("geheim", "geheim", codes) == AccessRole::Edit);  // Hauptkennwort darf alles
    CHECK (accessRoleFor ("1111", "", codes) == AccessRole::View);
    CHECK (accessRoleFor ("2222", "geheim", codes) == AccessRole::Control);
    CHECK (accessRoleFor ("", "", codes) == AccessRole::None);              // nur weitere Codes: Eingabe nötig
    CHECK (accessRoleAllows (AccessRole::Control, AccessRole::View));
    CHECK_FALSE (accessRoleAllows (AccessRole::View, AccessRole::Control));
    CHECK_FALSE (accessRoleAllows (AccessRole::Control, AccessRole::Edit));
    CHECK (parseAccessCodes ("1=blabla", &err).empty());
    CHECK_FALSE (err.empty());
    CHECK (accessCodesText (codes) == "1111=ansehen, 2222=steuern, 3333=bearbeiten");
}

TEST_CASE ("Video-Effekte: mehrere Effekte und neue Blend-Modi werden gespeichert")
{
    using namespace avc;
    auto ws = std::make_unique<Workspace>();
    auto c = std::make_unique<Cue>();
    c->type = CueType::Video;
    c->video.blend = BlendMode::SoftLight;
    c->video.effects.blur = 0.25;
    c->video.effects.mosaic = 0.5;
    c->video.effects.vignette = 0.4;
    c->video.effects.chromaKey = true;
    c->video.effects.keyColor = Color { 0, 0, 255, 255 };
    c->video.effects.keyTolerance = 0.45;
    c->video.effects.keySoftness = 0.2;
    CHECK_FALSE (c->video.effects.isNeutral());
    ws->lists.front()->addChild (std::move (c));
    auto ws2 = std::make_unique<Workspace>();
    std::string err;
    REQUIRE (ws2->fromJson (ws->toJson (false), err));
    const auto& v = ws2->lists.front()->children.front()->video;
    CHECK (v.blend == BlendMode::SoftLight);
    CHECK (v.effects.blur == doctest::Approx (0.25));
    CHECK (v.effects.mosaic == doctest::Approx (0.5));
    CHECK (v.effects.vignette == doctest::Approx (0.4));
    CHECK (v.effects.chromaKey);
    CHECK (v.effects.keyColor == Color { 0, 0, 255, 255 });
    CHECK (v.effects.keyTolerance == doctest::Approx (0.45));
    CHECK (v.effects.keySoftness == doctest::Approx (0.2));
    CHECK (VideoEffects {}.isNeutral());
}
