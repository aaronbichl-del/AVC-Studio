// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Cue.h"

#include <algorithm>
#include <cmath>
#include <filesystem>

namespace avc
{
namespace
{
    // Dauer einer Kette von Geschwister-Cues, beginnend bei first (Continue-Modi berücksichtigt)
    double chainDuration (const Cue* first)
    {
        double t = 0.0, end = 0.0;
        for (const Cue* c = first; c != nullptr; c = c->nextSibling())
        {
            const double d = c->actionDuration();
            const double actionStart = t + c->preWait;
            const double actionEnd = actionStart + d;
            end = std::max (end, actionEnd);
            if (c->continueMode == ContinueMode::AutoContinue)
                t = actionStart + c->postWait;
            else if (c->continueMode == ContinueMode::AutoFollow)
                t = actionEnd;
            else
                break;
            if (t == kInfinite)
                break;
        }
        return end;
    }

    std::string baseName (const std::string& path)
    {
        const auto p = path.find_last_of ("/\\");
        return p == std::string::npos ? path : path.substr (p + 1);
    }
} // namespace

void FadeParams::applyCurve (ParamRamp& r) const
{
    r.curve = curve;
    r.shape = curveShape;
    if (curve != FadeCurve::Custom) return;
    for (int i = 0; i < kCurveSamples; ++i)
    {
        // gespeicherte Kurve auf kCurveSamples umrechnen (fehlend = linear)
        const double t = (double) i / (kCurveSamples - 1);
        double v = t;
        if (customCurve.size() >= 2)
        {
            const double pos = t * (double) (customCurve.size() - 1);
            const size_t k = std::min ((size_t) pos, customCurve.size() - 2);
            v = customCurve[k] + (customCurve[k + 1] - customCurve[k]) * (pos - (double) k);
        }
        r.curveTable[(size_t) i] = (float) std::clamp (v, 0.0, 1.0);
    }
}

double ValueFade::valueAt (double t) const
{
    if (duration <= 0.0 || t >= duration) return to;
    const double x = std::clamp (t / duration, 0.0, 1.0);
    return from + (to - from) * shapeCurve (curve, x, curveShape);
}

bool Cue::playsInHost () const
{
    if (isMediaCue (type)) return true;
    return (type == CueType::Network || type == CueType::Midi) && actionDuration() > 0.0;
}

double Cue::actionDuration () const
{
    switch (type)
    {
        case CueType::Audio: return audio.timing.actionDuration();
        case CueType::Video:
            if (video.holdAtEnd) return kInfinite;
            if (video.isStill) return video.imageDuration;
            return video.timing.actionDuration();
        case CueType::Text: return text.duration;
        case CueType::Camera: return kInfinite; // läuft bis Stop
        case CueType::MidiFile:
            if (midiFile.playCount < 0) return kInfinite;
            return midiFile.fileDuration / std::max (midiFile.rate, 0.01) * std::max (1, midiFile.playCount);
        case CueType::Fade: return fade.duration;
        case CueType::Mic: return mic.duration;
        case CueType::Light: return light.fadeTime;
        case CueType::Timecode: return timecode.duration;
        case CueType::Network: return network.fade.enabled ? std::max (0.0, network.fade.duration) : 0.0;
        case CueType::Midi: return midi.fade.enabled && midiFadeable (midi.kind) ? std::max (0.0, midi.fade.duration) : 0.0;
        case CueType::Wait: return control.waitDuration;
        case CueType::Group:
        {
            if (children.empty()) return 0.0;
            switch (group.mode)
            {
                case GroupMode::Timeline:
                {
                    double m = 0.0;
                    for (auto& c : children)
                        m = std::max (m, c->preWait + c->actionDuration());
                    return m;
                }
                case GroupMode::Playlist:
                {
                    if (group.loop) return kInfinite;
                    double sum = 0.0;
                    for (auto& c : children)
                        if (c->armed) sum += c->preWait + c->actionDuration();
                    const int n = (int) std::count_if (children.begin(), children.end(), [] (auto& c) { return c->armed; });
                    sum -= std::max (0, n - 1) * group.crossfade;
                    return std::max (0.0, sum);
                }
                case GroupMode::StartRandom:
                {
                    double m = 0.0;
                    for (auto& c : children)
                        m = std::max (m, c->preWait + c->actionDuration());
                    return m;
                }
                case GroupMode::StartFirst:
                case GroupMode::StartFirstAndEnter:
                    return chainDuration (children.front().get());
            }
            return 0.0;
        }
        default:
            return 0.0;
    }
}

std::string Cue::displayName () const
{
    if (! name.empty())
        return name;
    switch (type)
    {
        case CueType::Audio: if (! audio.file.empty()) return baseName (audio.file); break;
        case CueType::Video: if (! video.file.empty()) return baseName (video.file); break;
        case CueType::Text:  return text.text.substr (0, text.text.find ('\n'));
        case CueType::MidiFile: if (! midiFile.file.empty()) return std::filesystem::path (midiFile.file).filename().string(); break;
        case CueType::Camera: if (! camera.device.empty()) return camera.device.rfind ("lavfi:", 0) == 0 ? std::string ("Testbild") : camera.device; break;
        default: break;
    }
    return avc::displayName (type);
}

Cue* Cue::addChild (std::unique_ptr<Cue> c, int index)
{
    c->parent = this;
    Cue* raw = c.get();
    if (index < 0 || index > (int) children.size())
        children.push_back (std::move (c));
    else
        children.insert (children.begin() + index, std::move (c));
    return raw;
}

std::unique_ptr<Cue> Cue::removeChild (Cue* c)
{
    for (auto it = children.begin(); it != children.end(); ++it)
        if (it->get() == c)
        {
            auto owned = std::move (*it);
            children.erase (it);
            owned->parent = nullptr;
            return owned;
        }
    return nullptr;
}

int Cue::indexInParent () const
{
    if (parent == nullptr) return -1;
    for (size_t i = 0; i < parent->children.size(); ++i)
        if (parent->children[i].get() == this) return (int) i;
    return -1;
}

Cue* Cue::nextSibling () const
{
    const int i = indexInParent();
    if (i < 0 || i + 1 >= (int) parent->children.size()) return nullptr;
    return parent->children[(size_t) i + 1].get();
}

Cue* Cue::previousSibling () const
{
    const int i = indexInParent();
    if (i <= 0) return nullptr;
    return parent->children[(size_t) i - 1].get();
}

bool Cue::isAncestorOf (const Cue* other) const
{
    for (const Cue* p = other ? other->parent : nullptr; p != nullptr; p = p->parent)
        if (p == this) return true;
    return false;
}

void samplePath (const std::vector<std::array<double, 2>>& pts, ParamRamp& rx, ParamRamp& ry)
{
    rx.pathLen = ry.pathLen = 0;
    if (pts.size() < 2) return;
    std::vector<double> len (pts.size(), 0.0);
    for (size_t i = 1; i < pts.size(); ++i)
        len[i] = len[i - 1] + std::hypot (pts[i][0] - pts[i - 1][0], pts[i][1] - pts[i - 1][1]);
    const double total = len.back();
    size_t seg = 1;
    for (int k = 0; k < kRampPathSamples; ++k)
    {
        const double d = total * k / (kRampPathSamples - 1);
        while (seg < pts.size() - 1 && len[seg] < d) ++seg;
        const double segLen = len[seg] - len[seg - 1];
        const double u = segLen > 0.0 ? std::clamp ((d - len[seg - 1]) / segLen, 0.0, 1.0) : (total > 0.0 ? 0.0 : (double) k / (kRampPathSamples - 1));
        rx.path[(size_t) k] = (float) (pts[seg - 1][0] + (pts[seg][0] - pts[seg - 1][0]) * u);
        ry.path[(size_t) k] = (float) (pts[seg - 1][1] + (pts[seg][1] - pts[seg - 1][1]) * u);
    }
    rx.pathLen = ry.pathLen = kRampPathSamples;
    rx.to = pts.back()[0];
    ry.to = pts.back()[1];
}

std::unique_ptr<Cue> Cue::clone (bool newIds) const
{
    auto c = std::make_unique<Cue>();
    c->id = newIds ? makeId() : id;
    c->type = type; c->number = number; c->name = name; c->notes = notes; c->memos = memos; c->announce = announce; c->color = color;
    c->flagged = flagged; c->armed = armed; c->preWait = preWait; c->postWait = postWait;
    c->continueMode = continueMode; c->secondTrigger = secondTrigger; c->hotkey = hotkey; c->target = target; c->markers = markers;
    c->cartRow = cartRow; c->cartColumn = cartColumn;
    c->audio = audio; c->video = video; c->text = text; c->fade = fade; c->group = group; c->control = control; c->cart = cart;
    c->mic = mic; c->light = light; c->network = network; c->midi = midi; c->timecode = timecode; c->script = script; c->camera = camera; c->midiFile = midiFile;
    c->oscTrigger = oscTrigger; c->midiTrigger = midiTrigger; c->timecodeTrigger = timecodeTrigger; c->wallClockTrigger = wallClockTrigger; c->wallClockDays = wallClockDays; c->fadeInTime = fadeInTime; c->fadeOutTime = fadeOutTime;
    for (auto& ch : children)
        c->addChild (ch->clone (newIds));
    return c;
}

std::unique_ptr<Cue> makeCue (CueType type)
{
    auto c = std::make_unique<Cue>();
    c->type = type;
    if (type == CueType::Group)
        c->group.mode = GroupMode::StartFirstAndEnter;
    if (type == CueType::CueList)
        c->name = "Hauptliste";
    if (type == CueType::CueCart)
        c->name = "Cart";
    if (type == CueType::Fade)
    {
        // Standard-Fade: Hauptpegel auf −∞ und Deckkraft auf 0 nicht automatisch – leer lassen, der Nutzer wählt
        c->fade.duration = 5.0;
    }
    return c;
}
} // namespace avc
