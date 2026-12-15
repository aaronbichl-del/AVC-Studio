// SPDX-License-Identifier: AGPL-3.0-or-later
#include "Types.h"

#include <cmath>
#include <cstdio>
#include <random>
#include <utility>

namespace avc
{
namespace
{
    template <typename E, size_t N>
    const char* lookup (const std::pair<E, const char*> (&table)[N], E v)
    {
        for (auto& p : table)
            if (p.first == v) return p.second;
        return table[0].second;
    }

    template <typename E, size_t N>
    bool reverse (const std::pair<E, const char*> (&table)[N], const std::string& s, E& out)
    {
        for (auto& p : table)
            if (s == p.second) { out = p.first; return true; }
        return false;
    }

    const std::pair<CueType, const char*> cueTypes[] = {
        { CueType::Audio, "audio" }, { CueType::Video, "video" }, { CueType::Text, "text" }, { CueType::Fade, "fade" },
        { CueType::Group, "group" }, { CueType::CueList, "cueList" }, { CueType::CueCart, "cueCart" },
        { CueType::Start, "start" }, { CueType::Stop, "stop" }, { CueType::Pause, "pause" }, { CueType::Load, "load" },
        { CueType::Reset, "reset" }, { CueType::GoTo, "goto" }, { CueType::Target, "target" }, { CueType::Arm, "arm" },
        { CueType::Disarm, "disarm" }, { CueType::Devamp, "devamp" }, { CueType::Wait, "wait" }, { CueType::Memo, "memo" },
        { CueType::Mic, "mic" }, { CueType::Light, "light" }, { CueType::Network, "network" }, { CueType::Midi, "midi" },
        { CueType::Timecode, "timecode" }, { CueType::Script, "script" }, { CueType::Camera, "camera" }, { CueType::MidiFile, "midiFile" }
    };
    const std::pair<MidiKind, const char*> midiKinds[] = {
        { MidiKind::NoteOn, "noteOn" }, { MidiKind::NoteOff, "noteOff" }, { MidiKind::ControlChange, "cc" },
        { MidiKind::ProgramChange, "programChange" }, { MidiKind::PitchBend, "pitchBend" }, { MidiKind::Msc, "msc" }, { MidiKind::SysEx, "sysex" }
    };
    const std::pair<TimecodeFormat, const char*> tcFormats[] = {
        { TimecodeFormat::Fps25, "25" }, { TimecodeFormat::Fps24, "24" }, { TimecodeFormat::Fps2997Drop, "29.97df" }, { TimecodeFormat::Fps30, "30" }
    };
    const std::pair<TimecodeOutput, const char*> tcOutputs[] = { { TimecodeOutput::Mtc, "mtc" }, { TimecodeOutput::Ltc, "ltc" } };
    const std::pair<ContinueMode, const char*> continueModes[] = {
        { ContinueMode::None, "none" }, { ContinueMode::AutoContinue, "autoContinue" }, { ContinueMode::AutoFollow, "autoFollow" }
    };
    const std::pair<GroupMode, const char*> groupModes[] = {
        { GroupMode::StartFirstAndEnter, "startFirstAndEnter" }, { GroupMode::StartFirst, "startFirst" },
        { GroupMode::StartRandom, "startRandom" }, { GroupMode::Playlist, "playlist" }, { GroupMode::Timeline, "timeline" }
    };
    const std::pair<SecondTrigger, const char*> secondTriggers[] = {
        { SecondTrigger::DoNothing, "doNothing" }, { SecondTrigger::Stop, "stop" }, { SecondTrigger::HardStop, "hardStop" },
        { SecondTrigger::Panic, "panic" }, { SecondTrigger::HardStopAndRestart, "hardStopAndRestart" }, { SecondTrigger::Parallel, "parallel" }
    };
    const std::pair<FadeCurve, const char*> fadeCurves[] = {
        { FadeCurve::SCurve, "sCurve" }, { FadeCurve::Linear, "linear" }, { FadeCurve::Sharp, "sharp" }, { FadeCurve::Slow, "slow" }, { FadeCurve::Parametric, "parametric" }, { FadeCurve::Custom, "custom" }
    };
    const std::pair<DevampMode, const char*> devampModes[] = {
        { DevampMode::NextSlice, "nextSlice" }, { DevampMode::StopAfterSlice, "stopAfterSlice" }, { DevampMode::EndCueLoop, "endCueLoop" }
    };
    const std::pair<FillMode, const char*> fillModes[] = {
        { FillMode::Fit, "fit" }, { FillMode::Fill, "fill" }, { FillMode::Stretch, "stretch" }, { FillMode::Custom, "custom" }
    };
    const std::pair<BlendMode, const char*> blendModes[] = {
        { BlendMode::Normal, "normal" }, { BlendMode::Add, "add" }, { BlendMode::Multiply, "multiply" }, { BlendMode::Screen, "screen" },
        { BlendMode::Overlay, "overlay" }, { BlendMode::Darken, "darken" }, { BlendMode::Lighten, "lighten" }, { BlendMode::Difference, "difference" },
        { BlendMode::ColorDodge, "colorDodge" }, { BlendMode::ColorBurn, "colorBurn" }, { BlendMode::SoftLight, "softLight" },
        { BlendMode::HardLight, "hardLight" }, { BlendMode::Exclusion, "exclusion" }
    };
    const std::pair<TextAlign, const char*> textAligns[] = {
        { TextAlign::Center, "center" }, { TextAlign::Left, "left" }, { TextAlign::Right, "right" }
    };
} // namespace

const char* enumName (CueType v) { return lookup (cueTypes, v); }
bool parseEnum (const std::string& s, CueType& v) { return reverse (cueTypes, s, v); }
const char* enumName (ContinueMode v) { return lookup (continueModes, v); }
bool parseEnum (const std::string& s, ContinueMode& v) { return reverse (continueModes, s, v); }
const char* enumName (GroupMode v) { return lookup (groupModes, v); }
bool parseEnum (const std::string& s, GroupMode& v) { return reverse (groupModes, s, v); }
const char* enumName (SecondTrigger v) { return lookup (secondTriggers, v); }
bool parseEnum (const std::string& s, SecondTrigger& v) { return reverse (secondTriggers, s, v); }
const char* enumName (FadeCurve v) { return lookup (fadeCurves, v); }
bool parseEnum (const std::string& s, FadeCurve& v) { return reverse (fadeCurves, s, v); }
const char* enumName (DevampMode v) { return lookup (devampModes, v); }
bool parseEnum (const std::string& s, DevampMode& v) { return reverse (devampModes, s, v); }
const char* enumName (FillMode v) { return lookup (fillModes, v); }
bool parseEnum (const std::string& s, FillMode& v) { return reverse (fillModes, s, v); }
const char* enumName (BlendMode v) { return lookup (blendModes, v); }
bool parseEnum (const std::string& s, BlendMode& v) { return reverse (blendModes, s, v); }
const char* enumName (TextAlign v) { return lookup (textAligns, v); }
bool parseEnum (const std::string& s, TextAlign& v) { return reverse (textAligns, s, v); }

const char* enumName (MidiKind v) { return lookup (midiKinds, v); }
bool parseEnum (const std::string& s, MidiKind& v) { return reverse (midiKinds, s, v); }
const char* enumName (TimecodeFormat v) { return lookup (tcFormats, v); }
bool parseEnum (const std::string& s, TimecodeFormat& v) { return reverse (tcFormats, s, v); }
const char* enumName (TimecodeOutput v) { return lookup (tcOutputs, v); }
bool parseEnum (const std::string& s, TimecodeOutput& v) { return reverse (tcOutputs, s, v); }

const char* displayName (CueType t)
{
    switch (t)
    {
        case CueType::Audio:   return "Audio";
        case CueType::Video:   return "Video";
        case CueType::Text:    return "Text";
        case CueType::Fade:    return "Fade";
        case CueType::Group:   return "Gruppe";
        case CueType::CueList: return "Cue-Liste";
        case CueType::CueCart: return "Cue-Cart";
        case CueType::Start:   return "Start";
        case CueType::Stop:    return "Stop";
        case CueType::Pause:   return "Pause";
        case CueType::Load:    return "Load";
        case CueType::Reset:   return "Reset";
        case CueType::GoTo:    return "GoTo";
        case CueType::Target:  return "Target";
        case CueType::Arm:     return "Arm";
        case CueType::Disarm:  return "Disarm";
        case CueType::Devamp:  return "Devamp";
        case CueType::Wait:    return "Wait";
        case CueType::Memo:    return "Memo";
        case CueType::Mic:     return "Mic";
        case CueType::Light:   return "Licht";
        case CueType::Network: return "Netzwerk";
        case CueType::Midi:    return "MIDI";
        case CueType::Timecode: return "Timecode";
        case CueType::Script:  return "Script";
        case CueType::Camera:  return "Kamera";
        case CueType::MidiFile: return "MIDI-Datei";
    }
    return "?";
}

bool midiFadeable (MidiKind k) { return k == MidiKind::ControlChange || k == MidiKind::PitchBend; }

bool isMediaCue (CueType t)
{
    return t == CueType::Audio || t == CueType::Video || t == CueType::Text || t == CueType::Mic || t == CueType::Light || t == CueType::Timecode || t == CueType::Camera || t == CueType::MidiFile;
}
bool isInstantHostCue (CueType t) { return t == CueType::Network || t == CueType::Midi || t == CueType::Script; }

bool needsCueTarget (CueType t)
{
    switch (t)
    {
        case CueType::Fade: case CueType::Start: case CueType::Stop: case CueType::Pause: case CueType::Load:
        case CueType::Reset: case CueType::GoTo: case CueType::Target: case CueType::Arm: case CueType::Disarm:
        case CueType::Devamp:
            return true;
        default:
            return false;
    }
}

bool isContainer (CueType t) { return t == CueType::Group || t == CueType::CueList || t == CueType::CueCart; }
bool hasDuration (CueType t) { return t == CueType::Fade || t == CueType::Wait || t == CueType::Text || t == CueType::Light; }

double dbToGain (double db) { return db <= -150.0 ? 0.0 : std::pow (10.0, db / 20.0); }
double gainToDb (double g) { return g <= 1e-8 ? kSilentDb : 20.0 * std::log10 (g); }

CueId makeId ()
{
    static thread_local std::mt19937_64 rng { std::random_device {}() ^ (std::uint64_t) (uintptr_t) &rng };
    const std::uint64_t a = rng(), b = rng();
    char buf[40];
    std::snprintf (buf, sizeof buf, "%016llx%016llx", (unsigned long long) a, (unsigned long long) b);
    return buf;
}
} // namespace avc
