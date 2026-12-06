// AVC Studio – Zahlen-Eigenschaften eines Cues nach QLab-Namen (für OSC und Stream-Deck-Drehregler)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Cue.h"

#include <optional>
#include <string>
#include <vector>

namespace avc
{
// Eigenschaft als Pfadteile nach /cue/<n>/, z. B. { "sliderLevel", "0" } (0 = Hauptpegel, n = Ausgang n),
// { "level", "0", "2" }, { "translationX" }, { "scaleY" }, { "rotation" }, { "opacity" }.
// Pegel in dB (−∞ … +12), Deckkraft 0 … 1, Skalierung ≥ 0,01, Drehung in Grad.
std::optional<double> getCueProperty (const Cue& c, const std::vector<std::string>& path);
// Setzt den Wert (begrenzt); false, wenn der Cue die Eigenschaft nicht hat
bool setCueProperty (Cue& c, const std::vector<std::string>& path, double value);
} // namespace avc
