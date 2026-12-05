// SPDX-License-Identifier: AGPL-3.0-or-later
// AVC Studio – Objekt-Audio: Klangobjekte im Raum auf Lautsprecher verteilen (Distance-Based Amplitude Panning)
#pragma once

#include "Cue.h"
#include "Workspace.h"

namespace avc
{
// Raum: x −1 (links) … 1 (rechts), y −1 (hinten) … 1 (vorn)
constexpr int kMaxAudioObjects = 16;

// Standardaufstellung, wenn der Patch keine Positionen hat: Stereo vorn links/rechts,
// mehr Ausgänge gleichmäßig im Kreis (beginnend vorn links, im Uhrzeigersinn)
SpeakerPos defaultSpeakerPosition (int index, int count);
SpeakerPos speakerPosition (const AudioPatch& patch, int index);

// Pegel (linear) je Lautsprecher für ein Objekt; Summe der Leistungen = 1. Ohne Allokation.
void objectPanGains (double x, double y, double spread, const double* spkX, const double* spkY, int count, float* gains);

// Ein Objekt je Dateikanal, nebeneinander vorn verteilt
std::vector<AudioObject> defaultObjects (int fileChannels);
} // namespace avc
