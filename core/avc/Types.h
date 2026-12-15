// AVC Studio – Grundtypen des Cue-Kerns (ohne JUCE)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <cstdint>
#include <limits>
#include <string>

namespace avc
{
using CueId = std::string;        // dauerhafte, eindeutige Kennung (wird gespeichert)
using InstanceId = std::uint64_t; // Laufzeit-Kennung eines gestarteten Cues (0 = keine)

constexpr double kInfinite = std::numeric_limits<double>::infinity();
constexpr double kSilentDb = -std::numeric_limits<double>::infinity();
constexpr double kMinFadeDb = -90.0; // unterhalb davon gilt ein Pegel beim Überblenden als stumm

enum class CueType
{
    Audio, Video, Text, Fade,
    Group, CueList, CueCart,
    Start, Stop, Pause, Load, Reset, GoTo, Target, Arm, Disarm, Devamp, Wait, Memo,
    Mic, Light, Network, Midi, Timecode, Script, Camera, MidiFile
};

enum class MidiKind { NoteOn, NoteOff, ControlChange, ProgramChange, PitchBend, Msc, SysEx };
enum class TimecodeFormat { Fps24, Fps25, Fps2997Drop, Fps30 };
enum class TimecodeOutput { Mtc, Ltc };

enum class ContinueMode { None, AutoContinue, AutoFollow };

enum class GroupMode { StartFirstAndEnter, StartFirst, StartRandom, Playlist, Timeline };

// Verhalten, wenn ein laufender Cue erneut gestartet wird (QLab: „Second Trigger“)
enum class SecondTrigger { DoNothing, Stop, HardStop, Panic, HardStopAndRestart, Parallel };

enum class FadeCurve { Linear, SCurve, Sharp, Slow, Parametric, Custom };

enum class DevampMode { NextSlice, StopAfterSlice, EndCueLoop };

enum class FillMode { Fit, Fill, Stretch, Custom };

enum class BlendMode { Normal, Add, Multiply, Screen, Overlay, Darken, Lighten, Difference, ColorDodge, ColorBurn, SoftLight, HardLight, Exclusion };

enum class TextAlign { Left, Center, Right };

const char* enumName (CueType);
bool parseEnum (const std::string&, CueType&);
const char* enumName (ContinueMode);
bool parseEnum (const std::string&, ContinueMode&);
const char* enumName (GroupMode);
bool parseEnum (const std::string&, GroupMode&);
const char* enumName (SecondTrigger);
bool parseEnum (const std::string&, SecondTrigger&);
const char* enumName (FadeCurve);
bool parseEnum (const std::string&, FadeCurve&);
const char* enumName (DevampMode);
bool parseEnum (const std::string&, DevampMode&);
const char* enumName (FillMode);
bool parseEnum (const std::string&, FillMode&);
const char* enumName (BlendMode);
bool parseEnum (const std::string&, BlendMode&);
const char* enumName (TextAlign);
bool parseEnum (const std::string&, TextAlign&);
const char* enumName (MidiKind);
bool parseEnum (const std::string&, MidiKind&);
const char* enumName (TimecodeFormat);
bool parseEnum (const std::string&, TimecodeFormat&);
const char* enumName (TimecodeOutput);
bool parseEnum (const std::string&, TimecodeOutput&);

// Deutscher Anzeigename eines Cue-Typs (UTF-8)
const char* displayName (CueType);

bool midiFadeable (MidiKind k); // Controller und Pitch-Bend lassen sich über Zeit faden
bool isMediaCue (CueType);      // Audio, Video, Text, Mic, Light, Timecode, Camera, MIDI-Datei (Host spielt sie ab)
bool isInstantHostCue (CueType); // Network, Midi, Script (Host führt sie sofort aus)
bool needsCueTarget (CueType);  // Fade, Start, Stop, …
bool isContainer (CueType);     // Group, CueList, CueCart
bool hasDuration (CueType);     // Typen, deren Dauer der Nutzer einstellt (Fade, Wait, Text)

// Pegelumrechnung
double dbToGain (double db);
double gainToDb (double gain);

CueId makeId ();
} // namespace avc
