// SPDX-License-Identifier: AGPL-3.0-or-later
#include "RemoteApi.h"

#include "ShowController.h"

#include <avc/CueEdit.h>

#include <future>

#include <cmath>

namespace avc::app::remote
{
using nlohmann::json;

namespace
{
    double finite (double v) { return std::isfinite (v) ? v : -1.0; }

    std::string colorName (const Color& c)
    {
        if (! c.isSet()) return "none";
        char buf[8];
        std::snprintf (buf, sizeof buf, "#%02x%02x%02x", c.r, c.g, c.b);
        return buf;
    }

    const char* statusName (CueStatus s)
    {
        switch (s)
        {
            case CueStatus::Idle: return "idle";
            case CueStatus::Loaded: return "loaded";
            case CueStatus::PreWait: return "preWait";
            case CueStatus::Running: return "running";
            case CueStatus::Paused: return "paused";
            case CueStatus::Broken: return "broken";
        }
        return "idle";
    }

    json cueToJson (ShowController& c, const Cue& cue, bool children, double now)
    {
        auto& eng = c.engine();
        const auto st = eng.status (cue, now);
        json j = {
            { "uniqueID", cue.id },
            { "number", cue.number },
            { "name", cue.displayName() },
            { "listName", cue.name },
            { "type", enumName (cue.type) },
            { "notes", cue.notes },
            { "colorName", colorName (cue.color) },
            { "continueMode", cue.continueMode == ContinueMode::None ? 0 : cue.continueMode == ContinueMode::AutoContinue ? 1 : 2 },
            { "flagged", cue.flagged },
            { "armed", cue.armed },
            { "status", statusName (st) },
            { "isRunning", st == CueStatus::Running || st == CueStatus::PreWait },
            { "isPaused", st == CueStatus::Paused },
            { "isBroken", st == CueStatus::Broken },
            { "preWait", cue.preWait },
            { "postWait", cue.postWait },
            { "duration", finite (cue.actionDuration()) },
        };
        if (children && ! cue.children.empty())
        {
            json arr = json::array();
            for (auto& ch : cue.children) arr.push_back (cueToJson (c, *ch, true, now));
            j["cues"] = arr;
        }
        return j;
    }
}

std::string workspaceId (ShowController& c)
{
    // stabil (ohne Änderungsmarkierung): Dateiname des Workspace
    const auto f = c.currentFile();
    return (f == juce::File() ? juce::String ("Unbenannt") : f.getFileNameWithoutExtension()).toStdString();
}

CueId findCue (ShowController& c, const std::string& d)
{
    ShowController::Guard g (c.modelLock());
    auto& w = c.workspace();
    if (d == "playhead") return c.engine().playhead (c.mainListId());
    if (d == "selected") return w.find (c.selectedCueId) != nullptr ? c.selectedCueId : CueId {};
    if (d == "active")
    {
        const auto run = c.engine().running (c.now());
        return run.empty() ? CueId {} : CueId (run.front().cue); // der am längsten laufende Cue
    }
    if (const Cue* x = w.find (d)) return x->id;
    if (const Cue* x = w.findByNumber (d)) return x->id;
    return {};
}

json cueJson (ShowController& c, const CueId& id, bool withChildren)
{
    ShowController::Guard g (c.modelLock());
    const Cue* cue = c.workspace().find (id);
    return cue != nullptr ? cueToJson (c, *cue, withChildren, c.now()) : json();
}

json cueListsJson (ShowController& c)
{
    ShowController::Guard g (c.modelLock());
    json arr = json::array();
    for (auto& l : c.workspace().lists) arr.push_back (cueToJson (c, *l, true, c.now()));
    return arr;
}

json runningJson (ShowController& c)
{
    ShowController::Guard g (c.modelLock());
    json arr = json::array();
    auto& w = c.workspace();
    for (auto& ri : c.engine().running (c.now()))
    {
        const Cue* cue = w.find (ri.cue);
        if (cue == nullptr || cue->type == CueType::Memo) continue;
        const double remaining = std::isfinite (ri.actionDuration) ? std::max (0.0, ri.actionDuration - ri.actionElapsed) : -1.0;
        arr.push_back ({ { "uniqueID", cue->id }, { "number", cue->number }, { "name", cue->displayName() }, { "type", enumName (cue->type) },
                         { "phase", ri.phase == RunPhase::PreWait ? "preWait" : ri.phase == RunPhase::Paused ? "paused" : ri.phase == RunPhase::PostWait ? "postWait" : "action" },
                         { "elapsed", ri.actionElapsed }, { "duration", finite (ri.actionDuration) }, { "remaining", remaining },
                         { "preWaitRemaining", ri.preWaitRemaining } });
    }
    return arr;
}

json stateJson (ShowController& c)
{
    json j;
    {
        ShowController::Guard g (c.modelLock());
        auto& w = c.workspace();
        const CueId listId = c.mainListId();
        const CueId ph = c.engine().playhead (listId);
        j["workspace"] = workspaceId (c);
        j["showMode"] = c.showMode;
        if (const Cue* s = w.find (ph))
            j["standby"] = { { "uniqueID", s->id }, { "number", s->number }, { "name", s->displayName() }, { "notes", s->notes } };
        else
            j["standby"] = nullptr;
        json cues = json::array();
        if (const Cue* l = w.find (listId))
        {
            j["list"] = l->name;
            const double now = c.now();
            std::function<void (const Cue&, int)> walk = [&] (const Cue& x, int depth)
            {
                const auto st = c.engine().status (x, now);
                cues.push_back ({ { "uniqueID", x.id }, { "number", x.number }, { "name", x.displayName() }, { "type", enumName (x.type) },
                                  { "depth", depth }, { "standby", x.id == ph }, { "status", statusName (st) },
                                  { "color", colorName (x.color) } });
                for (auto& ch : x.children) walk (*ch, depth + 1);
            };
            for (auto& ch : l->children) walk (*ch, 0);
        }
        j["cues"] = cues;
    }
    j["running"] = runningJson (c);
    return j;
}

bool command (ShowController& c, const std::string& cmd, const std::string& cue)
{
    // Ausführung im Nachrichtenthread (wie Tastendruck in der Oberfläche)
    const CueId id = cue.empty() ? CueId {} : findCue (c, cue);
    static const std::set<std::string> global { "go", "panic", "stop", "pause", "resume", "next", "previous" };
    if (global.count (cmd) == 0 && id.empty()) return false;
    if (global.count (cmd) == 0 && cmd != "start" && cmd != "stopCue" && cmd != "standby" && cmd != "pauseCue") return false;
    juce::MessageManager::callAsync ([&c, cmd, id]
    {
        ShowController::SourceScope src ("Fernbedienung");
        if (cmd == "go") c.go (c.mainListId());
        else if (cmd == "panic") c.panic();
        else if (cmd == "stop") c.stopAll();
        else if (cmd == "pause") c.pauseAll();
        else if (cmd == "resume") c.resumeAll();
        else if (cmd == "next" || cmd == "previous")
        {
            ShowController::Guard g (c.modelLock());
            if (cmd == "next") c.engine().playheadNext (c.mainListId());
            else c.engine().playheadPrevious (c.mainListId());
        }
        else if (cmd == "start") c.startCue (id);
        else if (cmd == "stopCue") c.stopCue (id);
        else if (cmd == "pauseCue") c.pauseOrResumeCue (id);
        else if (cmd == "standby")
        {
            ShowController::Guard g (c.modelLock());
            if (const Cue* x = c.workspace().find (id))
                if (const Cue* l = c.workspace().listOf (x)) c.engine().setPlayhead (l->id, id);
        }
        c.sendChangeMessage();
    });
    return true;
}
json cueFields (ShowController& c, const std::string& cue)
{
    const CueId id = findCue (c, cue);
    ShowController::Guard g (c.modelLock());
    const Cue* x = id.empty() ? nullptr : c.workspace().find (id);
    return x != nullptr ? editableCueFields (*x) : json();
}

std::string editCue (ShowController& c, const std::string& cue, const json& fields, bool& denied)
{
    denied = false;
    const CueId id = findCue (c, cue);
    if (id.empty()) return "Cue nicht gefunden";
    if (c.showMode) { denied = true; return "Show-Modus: Bearbeiten ist gesperrt"; }
    // im Nachrichtenthread wie jede Bearbeitung (Rückgängig, Live-Übernahme)
    auto result = std::make_shared<std::promise<std::string>>();
    auto future = result->get_future();
    juce::MessageManager::callAsync ([&c, id, fields, result]
    {
        std::string error;
        bool found = false;
        c.edit (juce::String::fromUTF8 ("Fernbedienung: Cue bearbeiten"), [&] (Workspace& w)
        {
            if (Cue* x = w.find (id)) { found = true; applyCueEdit (w, *x, fields, error); }
        });
        c.sendChangeMessage();
        result->set_value (found ? error : std::string ("Cue nicht gefunden"));
    });
    if (future.wait_for (std::chrono::seconds (3)) != std::future_status::ready) return "Keine Antwort vom Programm";
    return future.get();
}
json lightJson (ShowController& c)
{
    std::vector<Fixture> fx;
    {
        ShowController::Guard g (c.modelLock());
        fx = c.workspace().settings.light.fixtures;
    }
    json list = json::array();
    for (auto& f : fx)
    {
        json ch = json::array();
        for (auto& p : f.channels)
            ch.push_back ({ { "param", p }, { "value", std::round (c.dmx().levelOf (f.id, p)) } });
        list.push_back ({ { "id", f.id }, { "name", f.name }, { "channels", ch } });
    }
    return { { "fixtures", list } };
}

bool setLight (ShowController& c, const std::string& fixtureId, const std::string& param, double value)
{
    if (! std::isfinite (value)) return false;
    {
        ShowController::Guard g (c.modelLock());
        const auto& fx = c.workspace().settings.light.fixtures;
        const bool known = std::any_of (fx.begin(), fx.end(), [&] (const Fixture& f)
        {
            return f.id == fixtureId && std::find (f.channels.begin(), f.channels.end(), param) != f.channels.end();
        });
        if (! known) return false;
    }
    c.dmx().setLevel (fixtureId, param, value);
    return true;
}

void lightsOff (ShowController& c)
{
    std::vector<Fixture> fx;
    {
        ShowController::Guard g (c.modelLock());
        fx = c.workspace().settings.light.fixtures;
    }
    for (auto& f : fx)
        for (auto& p : f.channels)
            c.dmx().setLevel (f.id, p, 0.0);
}
} // namespace avc::app::remote
