// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Engine.h"

#include "CueTools.h"

#include <algorithm>
#include <cmath>

namespace avc
{
namespace
{
    constexpr int kMaxStartsPerTick = 2000; // Schutz gegen Endlosketten (Cue startet sich selbst ohne Wartezeit)
    constexpr double kHostGrace = 1.0;      // so lange über das berechnete Ende hinaus auf die Medienwiedergabe warten

    bool isSfae (const Cue* c) { return c != nullptr && c->type == CueType::Group && c->group.mode == GroupMode::StartFirstAndEnter; }

    void flattenForPlayhead (Cue& c, std::vector<Cue*>& out)
    {
        for (auto& ch : c.children)
        {
            out.push_back (ch.get());
            if (isSfae (ch.get()))
                flattenForPlayhead (*ch, out);
        }
    }
} // namespace

Engine::Engine (Workspace& w, MediaHost& h) : ws (w), host (h)
{
    for (auto& l : ws.lists)
        if (! l->children.empty())
            playheads[l->id] = l->children.front()->id;
}

void Engine::setRandomSeed (unsigned seed) { rngState = seed == 0 ? 1u : seed; }

// ------------------------------------------------------------------ Playhead

void Engine::setPlayhead (const CueId& listId, const CueId& cueId) { playheads[listId] = cueId; }

CueId Engine::playhead (const CueId& listId) const
{
    auto it = playheads.find (listId);
    return it == playheads.end() ? CueId {} : it->second;
}

void Engine::playheadNext (const CueId& listId)
{
    Cue* list = resolve (listId);
    if (list == nullptr) return;
    std::vector<Cue*> flat;
    flattenForPlayhead (*list, flat);
    if (flat.empty()) return;
    const CueId cur = playhead (listId);
    auto it = std::find_if (flat.begin(), flat.end(), [&] (Cue* c) { return c->id == cur; });
    if (it == flat.end()) { playheads[listId] = flat.front()->id; return; }
    if (it + 1 != flat.end()) playheads[listId] = (*(it + 1))->id;
}

void Engine::playheadPrevious (const CueId& listId)
{
    Cue* list = resolve (listId);
    if (list == nullptr) return;
    std::vector<Cue*> flat;
    flattenForPlayhead (*list, flat);
    if (flat.empty()) return;
    const CueId cur = playhead (listId);
    auto it = std::find_if (flat.begin(), flat.end(), [&] (Cue* c) { return c->id == cur; });
    if (it == flat.end()) { playheads[listId] = flat.back()->id; return; }
    if (it != flat.begin()) playheads[listId] = (*(it - 1))->id;
}

void Engine::advancePlayhead (Cue& fired)
{
    Cue* list = ws.listOf (&fired);
    if (list == nullptr) return;

    // Playlist-Gruppe mit „Playhead halten“: Playhead verlässt die Gruppe nicht
    auto keeps = [] (const Cue* g) { return g != nullptr && g->type == CueType::Group && g->group.mode == GroupMode::Playlist && g->group.keepPlayhead; };
    if (keeps (&fired) && ! fired.children.empty())
    {
        playheads[list->id] = fired.id; // GO auf die Gruppe: Playhead bleibt auf ihr
        return;
    }
    if (keeps (fired.parent))
    {
        Cue* n = fired.nextSibling();
        playheads[list->id] = (n != nullptr ? n : fired.parent->children.front().get())->id; // am Ende wieder das erste Kind
        return;
    }

    Cue* q = &fired;
    while (isSfae (q) && ! q->children.empty())
        q = q->children.front().get();
    // Cues, die per Auto-Continue/Auto-Follow mitlaufen, überspringt der Playhead
    while (q->continueMode != ContinueMode::None && q->nextSibling() != nullptr)
        q = q->nextSibling();

    Cue* next = nullptr;
    for (Cue* p = q; p != nullptr && p != list; p = p->parent)
    {
        if (Cue* n = p->nextSibling())
        {
            next = n;
            break;
        }
        if (! isSfae (p->parent))
            break;
    }
    playheads[list->id] = next != nullptr ? next->id : CueId {};
    skipDisarmedPlayhead (list->id);
}

// Ausgelassene (deaktivierte) Cues hält der Playhead nicht an – z. B. Szenen, die ein Macro an diesem Tag streicht.
// Auch Cues in einer deaktivierten Gruppe gelten als ausgelassen.
void Engine::skipDisarmedPlayhead (const CueId& listId)
{
    Cue* list = resolve (listId);
    if (list == nullptr) return;
    auto skipped = [list] (const Cue* c)
    {
        for (const Cue* p = c; p != nullptr && p != list; p = p->parent)
            if (! p->armed) return true;
        return false;
    };
    Cue* cur = resolve (playhead (listId));
    if (cur == nullptr || ! skipped (cur)) return;
    std::vector<Cue*> flat;
    flattenForPlayhead (*list, flat);
    auto it = std::find (flat.begin(), flat.end(), cur);
    if (it == flat.end()) return;
    for (++it; it != flat.end(); ++it)
        if (! skipped (*it)) { playheads[listId] = (*it)->id; return; }
    playheads[listId] = CueId {}; // nur noch ausgelassene Cues: Ende der Liste
}

// ------------------------------------------------------------------ Bedienung

void Engine::go (const CueId& listId, double now)
{
    if (now - lastGo < ws.settings.minimumGoInterval)
        return;
    Cue* list = resolve (listId);
    if (list == nullptr) return;
    lastGo = now;
    startsThisTick = 0;
    goList (*list, now);
    tick (now);
}

void Engine::goList (Cue& list, double at)
{
    if (list.type == CueType::CueCart)
        return;
    Cue* c = resolve (playhead (list.id));
    if (c == nullptr)
        return;
    InstanceId parent = 0;
    if (c->parent != nullptr && c->parent->type == CueType::Group)
        for (auto& in : instances)
            if (in->cue == c->parent && ! in->actionDone)
                parent = in->id;
    startInstance (*c, at, parent);
    advancePlayhead (*c);
}

void Engine::startCue (const CueId& id, double now)
{
    Cue* c = resolve (id);
    if (c == nullptr) return;
    startsThisTick = 0;
    if (c->type == CueType::CueList)
        goList (*c, now);
    else
        startInstance (*c, now, 0);
    tick (now);
}

void Engine::startCueWithoutContinue (const CueId& id, double now)
{
    Cue* c = resolve (id);
    if (c == nullptr || c->type == CueType::CueList) return;
    startsThisTick = 0;
    if (Instance* in = startInstance (*c, now, 0)) in->continueDone = true;
    tick (now);
}

void Engine::stopCue (const CueId& id, double now)
{
    if (Cue* c = resolve (id))
        stopTree (*c, now);
    cleanup();
}

void Engine::pauseCue (const CueId& id, double now)
{
    Cue* c = resolve (id);
    if (c == nullptr) return;
    std::vector<Instance*> v;
    collectUnder (*c, v);
    for (auto* in : v) pauseInstance (*in, now);
}

void Engine::resumeCue (const CueId& id, double now)
{
    Cue* c = resolve (id);
    if (c == nullptr) return;
    std::vector<Instance*> v;
    collectUnder (*c, v);
    for (auto* in : v) resumeInstance (*in, now);
    tick (now);
}

void Engine::loadCue (const CueId& id, double offset)
{
    Cue* c = resolve (id);
    if (c == nullptr) return;
    offset = std::max (0.0, offset);
    loaded[id] = offset;
    if (c->playsInHost())
        host.prepare (*c, std::max (0.0, offset - c->preWait));
}

void Engine::resetCue (const CueId& id, double now)
{
    Cue* c = resolve (id);
    if (c == nullptr) return;
    stopTree (*c, now);
    std::vector<CueId> ids;
    ids.push_back (c->id);
    std::function<void (Cue&)> walk = [&] (Cue& x) { for (auto& ch : x.children) { ids.push_back (ch->id); walk (*ch); } };
    walk (*c);
    for (auto& i : ids)
    {
        loaded.erase (i);
        targetOverrides.erase (i);
        randomPlayed.erase (i);
    }
    cleanup();
}

void Engine::devampCue (const CueId& id, DevampMode mode, double now)
{
    Cue* c = resolve (id);
    if (c == nullptr) return;
    std::vector<Instance*> v;
    collectUnder (*c, v);
    for (auto* in : v)
        if (in->media && in->didAction && ! in->actionDone)
        {
            if (in->markerProgram != nullptr) in->markerProgram->devamp (mode);
            host.devamp (in->id, mode, now);
            in->endFromHost = true;
            in->actionEnd = kInfinite;
        }
}

void Engine::jumpToSlice (const CueId& id, int slice, bool relative, double now)
{
    Cue* c = resolve (id);
    if (c == nullptr) return;
    std::vector<Instance*> v;
    collectUnder (*c, v);
    for (auto* in : v)
        if (in->media && in->didAction && ! in->actionDone
            && (in->cue->type == CueType::Audio || in->cue->type == CueType::Video))
        {
            if (in->markerProgram != nullptr) in->markerProgram->jumpToSegment (slice, relative);
            host.jumpToSlice (in->id, slice, relative, now);
            in->endFromHost = true; // Dauer ändert sich: das Ende meldet die Wiedergabe
            in->actionEnd = kInfinite;
        }
}

void Engine::playlistStep (const CueId& groupId, int direction, double now)
{
    for (auto& g : instances)
    {
        if (g->cueId != groupId || g->cue == nullptr || g->cue->group.mode != GroupMode::Playlist || g->actionDone)
            continue;
        const int next = g->playlistIndex + (direction >= 0 ? 1 : -1);
        if (Instance* cur = findInstance (g->playlistCurrent))
        {
            if (g->cue->group.crossfade > 0.0 && direction >= 0)
                panicInstance (*cur, now, g->cue->group.crossfade);
            else
                stopInstance (*cur, now);
        }
        g->playlistAdvanced = true;
        if (next >= 0)
            playlistStart (*g, next, now, g->cue->group.crossfade > 0.0 && direction >= 0);
    }
    tick (now);
}

void Engine::stopAll (double now)
{
    for (size_t i = 0; i < instances.size(); ++i)
        stopInstance (*instances[i], now);
    cleanup();
}

void Engine::pauseAll (double now)
{
    for (auto& in : instances) pauseInstance (*in, now);
}

void Engine::resumeAll (double now)
{
    for (auto& in : instances) resumeInstance (*in, now);
    tick (now);
}

void Engine::panic (double now)
{
    const double d = ws.settings.panicDuration;
    bool anyPanicking = false;
    for (auto& in : instances) anyPanicking |= in->panicking;
    if (d <= 0.0 || (anyPanicking && now - lastPanic < d))
    {
        stopAll (now);
        lastPanic = -1e9;
        return;
    }
    lastPanic = now;
    for (size_t i = 0; i < instances.size(); ++i)
        panicInstance (*instances[i], now, d);
    cleanup();
}

void Engine::panicCue (const CueId& id, double now)
{
    Cue* c = resolve (id);
    if (c == nullptr) return;
    std::vector<Instance*> v;
    collectUnder (*c, v);
    for (auto* in : v) panicInstance (*in, now, ws.settings.panicDuration);
    cleanup();
}

void Engine::resetAll (double now)
{
    for (auto& in : instances)
        stopInstance (*in, now);
    instances.clear();
    loaded.clear();
    targetOverrides.clear();
    randomPlayed.clear();
    playheads.clear();
    for (auto& l : ws.lists)
        if (! l->children.empty())
            playheads[l->id] = l->children.front()->id;
}

// ------------------------------------------------------------------ Instanzen

Engine::Instance* Engine::findInstance (InstanceId id)
{
    if (id == 0) return nullptr;
    for (auto& in : instances)
        if (in->id == id) return in.get();
    return nullptr;
}

const Engine::Instance* Engine::findInstance (InstanceId id) const
{
    if (id == 0) return nullptr;
    for (auto& in : instances)
        if (in->id == id) return in.get();
    return nullptr;
}

bool Engine::hasLiveChildren (InstanceId id) const
{
    for (auto& in : instances)
        if (in->parent == id && ! (in->actionDone && in->continueDone))
            return true;
    for (auto& in : instances)
        if (in->parent == id && hasLiveChildren (in->id))
            return true;
    return false;
}

void Engine::collectUnder (const Cue& cue, std::vector<Instance*>& out)
{
    for (auto& in : instances)
        if (in->cue != nullptr && (in->cue == &cue || cue.isAncestorOf (in->cue)))
            out.push_back (in.get());
}

Engine::Instance* Engine::startInstance (Cue& cue, double at, InstanceId parent, bool force)
{
    if (++startsThisTick > kMaxStartsPerTick)
    {
        if (startsThisTick == kMaxStartsPerTick + 1)
            log ("Endlosschleife erkannt: Cues starten sich ohne Wartezeit gegenseitig. Kette abgebrochen.");
        return nullptr;
    }
    if (cue.type == CueType::CueList || cue.type == CueType::CueCart)
        return nullptr;

    if (! force)
    {
        std::vector<Instance*> existing;
        for (auto& in : instances)
            if (in->cue == &cue && ! (in->actionDone && in->continueDone) && ! in->panicking)
                existing.push_back (in.get());
        if (! existing.empty())
        {
            bool anyPaused = false;
            for (auto* in : existing)
                if (in->pausedAt) { resumeInstance (*in, at); anyPaused = true; }
            if (anyPaused)
                return nullptr;
            switch (cue.secondTrigger)
            {
                case SecondTrigger::DoNothing: return nullptr;
                case SecondTrigger::Stop:
                case SecondTrigger::HardStop: stopTree (cue, at); return nullptr;
                case SecondTrigger::Panic:
                    for (auto* in : existing) panicInstance (*in, at, ws.settings.panicDuration);
                    return nullptr;
                case SecondTrigger::HardStopAndRestart: stopTree (cue, at); break;
                case SecondTrigger::Parallel: break;
            }
        }
    }

    auto inst = std::make_unique<Instance>();
    inst->id = nextId++;
    inst->cueId = cue.id;
    inst->cue = &cue;
    inst->parent = parent;
    inst->media = cue.playsInHost();
    if (auto it = loaded.find (cue.id); it != loaded.end())
    {
        inst->offset = it->second;
        loaded.erase (it);
    }
    inst->origin = at - inst->offset;
    if (inst->offset > 0.0 && cue.continueMode == ContinueMode::AutoContinue && cue.preWait + cue.postWait < inst->offset)
        inst->continueDone = true; // Fortsetzung liegt vor der geladenen Position
    instances.push_back (std::move (inst));
    return instances.back().get();
}

void Engine::beginAction (Instance& in, double at)
{
    in.actionStarted = true;
    Cue& c = *in.cue;
    in.actionEnd = std::max (c.preWait, in.offset);

    if (! c.armed)
        return; // deaktiviert: Wartezeiten laufen, Aktion entfällt

    if (c.playsInHost())
    {
        const std::string why = host.brokenReason (c);
        if (! why.empty())
        {
            log ("Cue " + (c.number.empty() ? c.displayName() : c.number) + " wird übersprungen: " + why);
            return;
        }
        const double mediaOffset = std::max (0.0, in.offset - c.preWait);
        host.start (in.id, c, at, mediaOffset);
        in.didAction = true;
        const double d = c.actionDuration();
        in.deferred = host.startDeferred (in.id);
        in.endFromHost = in.deferred || ! std::isfinite (d); // verspäteter Start: die Wiedergabe meldet das Ende
        in.actionEnd = c.preWait + d;
        return;
    }

    if (isInstantHostCue (c.type))
    {
        const std::string why = host.brokenReason (c);
        if (! why.empty())
        {
            log ("Cue " + (c.number.empty() ? c.displayName() : c.number) + " wird übersprungen: " + why);
            return;
        }
        host.fire (c, at);
        in.didAction = true;
        return;
    }

    Cue* target = needsCueTarget (c.type) ? resolve (effectiveTarget (c)) : nullptr;
    if (needsCueTarget (c.type) && target == nullptr)
    {
        log ("Cue " + (c.number.empty() ? c.displayName() : c.number) + " hat kein gültiges Ziel.");
        return;
    }
    in.didAction = true;

    switch (c.type)
    {
        case CueType::Fade:
            applyFade (in, at);
            in.actionEnd = c.preWait + c.fade.duration;
            break;
        case CueType::Wait:
            in.actionEnd = c.preWait + c.control.waitDuration;
            break;
        case CueType::Start:
            if (target->type == CueType::CueList) goList (*target, at);
            else startInstance (*target, at, 0);
            break;
        case CueType::Stop:
            if (c.control.stopFade > 0.0)
            {
                std::vector<Instance*> v;
                collectUnder (*target, v);
                for (auto* x : v) panicInstance (*x, at, c.control.stopFade);
            }
            else
                stopTree (*target, at);
            break;
        case CueType::Pause:
        {
            std::vector<Instance*> v;
            collectUnder (*target, v);
            for (auto* x : v) pauseInstance (*x, at);
            break;
        }
        case CueType::Load:   loadCue (target->id, c.control.loadTime); break;
        case CueType::Reset:  resetCue (target->id, at); break;
        case CueType::GoTo:
            if (Cue* list = ws.listOf (target)) playheads[list->id] = target->id;
            break;
        case CueType::Target: targetOverrides[target->id] = c.control.newTarget; break;
        case CueType::Arm:    target->armed = true; break;
        case CueType::Disarm: target->armed = false; break;
        case CueType::Devamp: devampCue (target->id, c.control.devamp, at); break;
        case CueType::Group:
        {
            in.actionEnd = kInfinite;
            if (c.children.empty()) { in.actionEnd = c.preWait; break; }
            switch (c.group.mode)
            {
                case GroupMode::StartFirstAndEnter:
                case GroupMode::StartFirst:
                    startInstance (*c.children.front(), at, in.id);
                    break;
                case GroupMode::StartRandom:
                {
                    auto& played = randomPlayed[c.id];
                    std::vector<Cue*> cand;
                    for (auto& ch : c.children)
                        if (ch->armed && ! isActive (*ch) && ! played.count (ch->id)) cand.push_back (ch.get());
                    if (cand.empty())
                    {
                        played.clear();
                        for (auto& ch : c.children)
                            if (ch->armed && ! isActive (*ch)) cand.push_back (ch.get());
                    }
                    if (cand.empty()) { in.actionEnd = c.preWait; break; }
                    rngState = rngState * 1103515245u + 12345u;
                    Cue* pick = cand[(rngState >> 8) % cand.size()];
                    played.insert (pick->id);
                    startInstance (*pick, at, in.id);
                    break;
                }
                case GroupMode::Playlist:
                {
                    in.order.clear();
                    for (auto& ch : c.children)
                        if (ch->armed) in.order.push_back (ch->id);
                    if (c.group.shuffle)
                        for (size_t i = in.order.size(); i > 1; --i)
                        {
                            rngState = rngState * 1103515245u + 12345u;
                            std::swap (in.order[i - 1], in.order[(rngState >> 8) % i]);
                        }
                    if (in.order.empty()) { in.actionEnd = c.preWait; break; }
                    playlistStart (in, 0, at, false);
                    break;
                }
                case GroupMode::Timeline:
                    for (auto& ch : c.children)
                        if (Instance* x = startInstance (*ch, at, in.id))
                            x->continueDone = true; // Continue ist im Timeline-Modus nicht erlaubt
                    break;
            }
            break;
        }
        case CueType::Memo:
        default:
            break;
    }
}

void Engine::playlistStart (Instance& g, int index, double at, bool crossfadeIn)
{
    Cue& gc = *g.cue;
    if (index >= (int) g.order.size())
    {
        if (! gc.group.loop || g.order.empty())
        {
            g.playlistIndex = (int) g.order.size();
            g.playlistCurrent = 0;
            return;
        }
        index = 0;
    }
    Cue* child = resolve (g.order[(size_t) index]);
    g.playlistIndex = index;
    g.playlistAdvanced = false;
    g.playlistCurrent = 0;
    if (child == nullptr)
        return;
    Instance* ci = startInstance (*child, at, g.id, true);
    if (ci == nullptr)
        return;
    ci->continueDone = true;
    g.playlistCurrent = ci->id;
    ci->fadeIn = crossfadeIn && gc.group.crossfade > 0.0; // Einblend-Rampe folgt beim Aktionsstart (siehe tick)
}

void Engine::applyFade (Instance& in, double at)
{
    Cue& c = *in.cue;
    Cue* target = resolve (effectiveTarget (c));
    if (target == nullptr) return;
    // „Laden auf Zeit“: der Fade ist schon so weit fortgeschritten (Rampe begann in der Vergangenheit)
    const double rampStart = at - std::max (0.0, in.offset - c.preWait);
    std::vector<Instance*> v;
    collectUnder (*target, v);
    for (auto* x : v)
    {
        if (! x->media || ! x->didAction || x->actionDone || x->panicking)
            continue;
        const bool path = c.fade.usePath && c.fade.path.size() >= 2;
        for (auto& t : c.fade.targets)
        {
            if (path && (t.param == c.fade.pathX || t.param == c.fade.pathY)) continue; // folgt dem Pfad
            ParamRamp r;
            r.param = t.param;
            r.to = t.value;
            r.relative = c.fade.relative;
            r.startTime = rampStart;
            r.duration = c.fade.duration;
            c.fade.applyCurve (r);
            host.automate (x->id, r);
            in.fadeApplied.push_back ({ x->id, t.param });
        }
        if (path)
        {
            ParamRamp rx, ry;
            samplePath (c.fade.path, rx, ry);
            rx.param = c.fade.pathX;
            ry.param = c.fade.pathY;
            for (auto* r : { &rx, &ry })
            {
                r->relative = c.fade.relative;
                r->startTime = rampStart;
                r->duration = c.fade.duration;
                c.fade.applyCurve (*r);
                host.automate (x->id, *r);
                in.fadeApplied.push_back ({ x->id, r->param });
            }
        }
        // Rate- oder Pfad-Fades verschieben das Ende: dann meldet der Host es
        for (auto& t : c.fade.targets)
            if (t.param.kind == ParamId::Kind::Rate) x->endFromHost = true;
        if (c.fade.stopTargetWhenDone)
            in.fadeVictims.push_back (x->id);
    }
}

void Engine::revertFade (const CueId& fadeId, double now, double duration)
{
    const Cue* c = resolve (fadeId);
    if (c == nullptr || c->type != CueType::Fade) return;
    Cue* target = resolve (effectiveTarget (*c));
    if (target == nullptr) return;
    std::vector<Instance*> v;
    collectUnder (*target, v);
    for (auto* x : v)
    {
        if (! x->media || ! x->didAction || x->actionDone || x->panicking || x->cue == nullptr)
            continue;
        for (auto& t : c->fade.targets)
        {
            if (t.param.kind == ParamId::Kind::EffectParam) continue; // Ausgangswert liegt im Plugin-Zustand
            ParamRamp r;
            r.param = t.param;
            r.to = cueParamValue (*x->cue, t.param);
            r.startTime = now;
            r.duration = std::max (0.0, duration);
            r.curve = FadeCurve::Linear;
            host.automate (x->id, r);
        }
    }
}

void Engine::fireContinue (Instance& in, double at)
{
    in.continueDone = true;
    if (in.cue == nullptr) return;
    if (Cue* next = in.cue->nextSibling())
        startInstance (*next, at, in.parent);
}

void Engine::finishAction (Instance& in, double at)
{
    in.actionDone = true;
    if (Instance* p = findInstance (in.parent))
        p->childEnd = std::max (p->childEnd, at);
    for (InstanceId v : in.fadeVictims)
        if (Instance* x = findInstance (v))
            stopInstance (*x, at);
    in.fadeVictims.clear();
}

void Engine::stopInstance (Instance& in, double at)
{
    if (in.actionDone && in.continueDone && ! in.pausedAt)
    {
        for (auto& ch : instances)
            if (ch->parent == in.id && ! (ch->actionDone && ch->continueDone))
                stopInstance (*ch, at);
        return;
    }
    if (in.media && in.didAction && ! in.actionDone)
        host.stop (in.id, at);
    // laufender Fade: Werte am aktuellen Stand einfrieren
    if (in.cue != nullptr && in.cue->type == CueType::Fade && ! in.actionDone)
        for (auto& [id, param] : in.fadeApplied)
        {
            ParamRamp r;
            r.param = param;
            r.relative = true;
            r.to = 0.0;
            r.startTime = at;
            r.duration = 0.0;
            host.automate (id, r);
        }
    in.fadeVictims.clear();
    in.actionStarted = true;
    in.actionDone = true;
    in.continueDone = true;
    in.pausedAt.reset();
    in.panicking = false;
    for (size_t i = 0; i < instances.size(); ++i)
        if (instances[i]->parent == in.id)
            stopInstance (*instances[i], at);
}

void Engine::stopTree (const Cue& cue, double at)
{
    std::vector<Instance*> v;
    collectUnder (cue, v);
    for (auto* in : v)
        stopInstance (*in, at);
}

void Engine::pauseInstance (Instance& in, double at)
{
    if (in.pausedAt || (in.actionDone && in.continueDone) || in.panicking)
        return;
    in.pausedAt = at;
    if (in.media && in.didAction && ! in.actionDone)
        host.pause (in.id, at);
}

void Engine::resumeInstance (Instance& in, double now)
{
    if (! in.pausedAt)
        return;
    const double paused = std::max (0.0, now - *in.pausedAt);
    in.origin += paused;
    in.pausedAt.reset();
    if (in.media && in.didAction && ! in.actionDone)
        host.resume (in.id, now);
}

void Engine::panicInstance (Instance& in, double now, double duration)
{
    if (in.actionDone && in.continueDone)
        return;
    in.continueDone = true; // wartende Folge-Cues fallen weg
    if (in.media && in.didAction && ! in.actionDone && ! in.pausedAt && ! in.deferred && duration > 0.0) // noch ladend: sofort weg
    {
        if (in.panicking)
            return;
        ParamRamp lvl;
        lvl.param = { ParamId::Kind::MainLevel };
        lvl.to = kSilentDb;
        lvl.startTime = now;
        lvl.duration = duration;
        lvl.curve = FadeCurve::Linear;
        host.automate (in.id, lvl);
        ParamRamp op = lvl;
        op.param = { ParamId::Kind::Opacity };
        op.to = 0.0;
        host.automate (in.id, op);
        in.panicking = true;
        in.panicEnd = now + duration;
        return;
    }
    if (in.cue != nullptr && in.cue->type == CueType::Group && ! in.actionDone)
    {
        // Gruppe: keine weiteren Kinder starten, laufende Kinder blenden selbst aus
        in.playlistAdvanced = true;
        in.playlistIndex = (int) in.order.size();
        in.order.clear();
        return;
    }
    stopInstance (in, now);
}

void Engine::cleanup ()
{
    // Erst bestimmen, dann entfernen: während remove_if stehen leere Einträge in der Liste,
    // die hasLiveChildren mitlesen würde (Absturz, wenn zwei Cues zugleich enden)
    std::vector<InstanceId> gone;
    for (auto& in : instances)
        if (in->actionDone && in->continueDone && ! hasLiveChildren (in->id))
            gone.push_back (in->id);
    if (gone.empty()) return;
    std::erase_if (instances, [&gone] (const std::unique_ptr<Instance>& in)
                   { return std::find (gone.begin(), gone.end(), in->id) != gone.end(); });
}

// ------------------------------------------------------------------ Takt

// Cue-Marker: der Instanz folgt ein Wiedergabeprogramm wie in der Ton-Engine; wird die Dateiposition
// eines Markers bis zum Horizont durchlaufen, startet sein Cue (je Start einmal)
void Engine::fireMarkers (size_t index, double horizon)
{
    Instance* in = instances[index].get();
    const Cue& c = *in->cue;
    if (in->deferred || (c.type != CueType::Audio && c.type != CueType::Video)) return;
    const MediaTiming& timing = c.type == CueType::Video ? c.video.timing : c.audio.timing;
    if (timing.rate <= 0.0) return;
    if (in->markerProgram == nullptr)
    {
        in->markerProgram = std::make_unique<PlaybackProgram>();
        in->markerProgram->setup (timing);
        in->markersUpTo = std::max (0.0, in->offset - c.preWait); // „Laden bei Zeit“ überspringt frühere Marker
        in->markerProgram->seek (in->markersUpTo * timing.rate);
    }
    const double upTo = in->local (horizon) - c.preWait;
    if (upTo <= in->markersUpTo) return;

    std::vector<std::pair<double, CueId>> due;
    double elapsed = in->markersUpTo;
    in->markerProgram->advance ((upTo - in->markersUpTo) * timing.rate, [&] (double from, double length)
    {
        for (auto& m : c.markers)
            if (m.target != c.id && m.time >= from - 1e-9 && m.time < from + length - 1e-9
                && std::find (in->firedMarkers.begin(), in->firedMarkers.end(), m) == in->firedMarkers.end())
            {
                in->firedMarkers.push_back (m);
                due.emplace_back (in->global (c.preWait + elapsed + std::max (0.0, m.time - from) / timing.rate), m.target);
            }
        elapsed += length / timing.rate;
    });
    in->markersUpTo = upTo;

    std::sort (due.begin(), due.end());
    for (auto& [at, id] : due)
        if (Cue* target = resolve (id))
        {
            if (target->type == CueType::CueList) goList (*target, at);
            else startInstance (*target, at, 0);
        }
}

void Engine::tick (double now)
{
    const double horizon = now + lookahead;
    if (depthGuard == 0)
        startsThisTick = 0; // Schutzzähler gilt je Takt
    ++depthGuard;

    for (size_t i = 0; i < instances.size(); ++i)
    {
        Instance* in = instances[i].get();
        if (in->pausedAt || in->cue == nullptr)
            continue;
        if (in->actionDone && in->continueDone)
            continue;

        if (in->panicking)
        {
            if (now >= in->panicEnd)
                stopInstance (*in, in->panicEnd);
            continue;
        }

        Cue& c = *in->cue;
        if (! in->actionStarted)
        {
            const double t = in->global (std::max (c.preWait, in->offset));
            if (t > horizon)
                continue;
            beginAction (*in, t);
            in = instances[i].get(); // Vektor kann gewachsen sein
            if (in->fadeIn && in->didAction)
            {
                // Playlist-Crossfade: einblenden
                in->fadeIn = false;
                if (Instance* g = findInstance (in->parent))
                {
                    const double xf = g->cue->group.crossfade;
                    ParamRamp r;
                    r.param = { ParamId::Kind::MainLevel };
                    r.hasFrom = true;
                    r.from = kSilentDb;
                    r.to = c.type == CueType::Video ? c.video.mainDb : c.audio.mainDb;
                    r.startTime = t;
                    r.duration = xf;
                    r.curve = g->cue->group.crossfadeCurve;
                    host.automate (in->id, r);
                    r.param = { ParamId::Kind::Opacity };
                    r.from = 0.0;
                    r.to = c.type == CueType::Text ? c.text.opacity : c.video.opacity;
                    host.automate (in->id, r);
                }
            }
        }

        if (in->actionStarted && in->didAction && ! in->actionDone && ! c.markers.empty())
        {
            fireMarkers (i, horizon);
            in = instances[i].get();
        }

        // Fortsetzung (Auto-Continue / Auto-Follow)
        if (in->actionStarted && ! in->continueDone)
        {
            switch (c.continueMode)
            {
                case ContinueMode::None:
                    in->continueDone = true;
                    break;
                case ContinueMode::AutoContinue:
                {
                    const double t = in->global (c.preWait + c.postWait);
                    if (t <= horizon) fireContinue (*in, t);
                    break;
                }
                case ContinueMode::AutoFollow:
                    if (std::isfinite (in->actionEnd) && (! in->endFromHost || in->actionDone))
                    {
                        const double t = in->global (in->actionEnd);
                        if (t <= horizon) fireContinue (*in, t);
                    }
                    break;
            }
            in = instances[i].get();
        }

        // verspätet gestartet: Zeitrechnung an den wirklichen Beginn schieben
        if (in->deferred && ! in->pausedAt && ! host.startDeferred (in->id))
        {
            in->deferred = false;
            in->endFromHost = ! std::isfinite (in->actionEnd); // ab jetzt wieder planbar (Playlist-Crossfade)
            in->origin = now - std::max (c.preWait, in->offset);
        }

        // Ende der Aktion
        if (in->actionStarted && ! in->actionDone)
        {
            if (c.type == CueType::Group)
            {
                if (c.group.mode == GroupMode::Playlist && ! in->order.empty() && in->playlistIndex < (int) in->order.size())
                {
                    Instance* cur = findInstance (in->playlistCurrent);
                    const double xf = c.group.crossfade;
                    if (! in->playlistAdvanced)
                    {
                        if (cur == nullptr || (cur->actionDone && cur->continueDone))
                        {
                            in->playlistAdvanced = true;
                            const double at = cur != nullptr && std::isfinite (cur->actionEnd) ? std::min (now, cur->global (cur->actionEnd)) : now;
                            playlistStart (*in, in->playlistIndex + 1, at, false);
                        }
                        else if (cur->actionStarted && std::isfinite (cur->actionEnd) && (! cur->endFromHost || cur->actionDone))
                        {
                            const double end = cur->global (cur->actionEnd);
                            const double start = cur->global (cur->cue != nullptr ? cur->cue->preWait : 0.0);
                            const double nextAt = std::max (start, end - xf);
                            if (nextAt <= horizon)
                            {
                                in->playlistAdvanced = true;
                                if (xf > 0.0 && cur->media && cur->didAction)
                                {
                                    ParamRamp r;
                                    r.param = { ParamId::Kind::MainLevel };
                                    r.to = kSilentDb;
                                    r.startTime = nextAt;
                                    r.duration = std::min (xf, end - nextAt);
                                    r.curve = c.group.crossfadeCurve;
                                    host.automate (cur->id, r);
                                    r.param = { ParamId::Kind::Opacity };
                                    r.to = 0.0;
                                    host.automate (cur->id, r);
                                }
                                playlistStart (*in, in->playlistIndex + 1, nextAt, xf > 0.0);
                            }
                        }
                    }
                    in = instances[i].get();
                }
                if (! hasLiveChildren (in->id)
                    && (c.group.mode != GroupMode::Playlist || in->order.empty() || in->playlistIndex >= (int) in->order.size()))
                {
                    const double end = std::clamp (in->childEnd, in->global (c.preWait), now);
                    in->actionEnd = end - in->origin;
                    finishAction (*in, end);
                }
            }
            else if (in->media && in->didAction)
            {
                if (auto f = host.finishedAt (in->id))
                {
                    in->actionEnd = *f - in->origin;
                    finishAction (*in, *f);
                }
                else if (! in->endFromHost && std::isfinite (in->actionEnd) && in->global (in->actionEnd) + kHostGrace <= now)
                {
                    finishAction (*in, now);
                }
            }
            else
            {
                const double t = in->global (in->actionEnd);
                if (t <= now)
                    finishAction (*in, t);
            }
        }
    }

    --depthGuard;
    if (depthGuard == 0)
        cleanup();
}

// ------------------------------------------------------------------ Abfragen

CueId Engine::effectiveTarget (const Cue& c) const
{
    auto it = targetOverrides.find (c.id);
    return it != targetOverrides.end() ? it->second : c.target;
}

std::optional<double> Engine::loadedOffset (const CueId& id) const
{
    auto it = loaded.find (id);
    if (it == loaded.end()) return std::nullopt;
    return it->second;
}

bool Engine::isActive (const Cue& cue) const
{
    for (auto& in : instances)
        if (in->cue != nullptr && (in->cue == &cue || cue.isAncestorOf (in->cue)) && ! (in->actionDone && in->continueDone))
            return true;
    return false;
}

CueStatus Engine::status (const Cue& cue, double now) const
{
    bool any = false, paused = false, action = false;
    for (auto& in : instances)
    {
        if (in->cue == nullptr || (in->actionDone && in->continueDone)) continue;
        if (in->cue != &cue && ! cue.isAncestorOf (in->cue)) continue;
        any = true;
        if (in->pausedAt) paused = true;
        else if (in->actionStarted && in->global (std::max (in->cue->preWait, in->offset)) <= now) action = true;
    }
    if (any)
        return action ? CueStatus::Running : (paused ? CueStatus::Paused : CueStatus::PreWait);
    if (loaded.count (cue.id))
        return CueStatus::Loaded;
    if ((isMediaCue (cue.type) || isInstantHostCue (cue.type)) && ! host.brokenReason (cue).empty())
        return CueStatus::Broken;
    if (needsCueTarget (cue.type) && resolve (effectiveTarget (cue)) == nullptr)
        return CueStatus::Broken;
    return CueStatus::Idle;
}

std::vector<RunInfo> Engine::running (double now) const
{
    std::vector<RunInfo> out;
    for (auto& in : instances)
    {
        if (in->cue == nullptr || (in->actionDone && in->continueDone)) continue;
        const Cue& c = *in->cue;
        RunInfo r;
        r.id = in->id;
        r.parent = in->parent;
        r.cue = in->cueId;
        r.panicking = in->panicking;
        const double t = in->local (now);
        const double actionStart = std::max (c.preWait, in->offset);
        r.preWaitRemaining = std::max (0.0, c.preWait - t);
        r.actionElapsed = std::max (0.0, t - c.preWait);
        r.actionDuration = in->actionEnd == kInfinite ? kInfinite : std::max (0.0, in->actionEnd - c.preWait);
        if (c.type == CueType::Group && ! in->actionDone)
            r.actionDuration = c.actionDuration();
        if (c.continueMode == ContinueMode::AutoContinue && ! in->continueDone)
            r.postWaitRemaining = std::max (0.0, c.preWait + c.postWait - t);
        if (in->pausedAt) r.phase = RunPhase::Paused;
        else if (! in->actionStarted || t < actionStart) r.phase = RunPhase::PreWait;
        else if (in->actionDone) r.phase = RunPhase::PostWait;
        else r.phase = RunPhase::Action;
        out.push_back (r);
    }
    return out;
}

void Engine::rebind (double now)
{
    for (auto& in : instances)
    {
        Cue* c = resolve (in->cueId);
        if (c == nullptr)
        {
            in->cue = nullptr;
            if (in->media && in->didAction && ! in->actionDone)
                host.stop (in->id, now);
            in->actionStarted = in->actionDone = in->continueDone = true;
            in->pausedAt.reset();
            in->panicking = false;
        }
        else
            in->cue = c;
    }
    cleanup();
    for (auto& l : ws.lists)
    {
        auto it = playheads.find (l->id);
        const bool valid = it != playheads.end() && (it->second.empty() || resolve (it->second) != nullptr);
        if (! valid)
            playheads[l->id] = l->children.empty() ? CueId {} : l->children.front()->id;
    }
}

void Engine::cueEdited (const Cue& cue)
{
    for (auto& in : instances)
        if (in->cue == &cue && in->media && in->didAction && ! in->actionDone)
            host.cueEdited (in->id, cue);
}
} // namespace avc
