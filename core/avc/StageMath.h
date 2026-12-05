// AVC Studio – Projektionsmathematik der Video-Ausgänge: Eckpunkt-Entzerrung und weiche Kanten
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <array>

namespace avc
{
// Gewichte q je Ecke für eine projektiv richtige Viereck-Abbildung auf der GPU:
// Texturkoordinate (u·q, v·q, q) bzw. Eckpunkt mit w = 1/q → GL interpoliert perspektivisch korrekt.
// corners: x0,y0 … x3,y3 (Reihenfolge oben links, oben rechts, unten rechts, unten links). Bei
// entarteten Vierecken (Diagonalen schneiden sich nicht) überall 1.
std::array<double, 4> quadProjectiveWeights (const std::array<double, 8>& corners);

// Abfall einer weichen Kante: t = 0 am äußeren Rand, 1 am Ende der Überblendzone.
// Kurve nach Bourke (Exponent 2) und Gamma der Projektoren; zwei überlappende Kanten addieren sich im Licht zu 1.
double edgeBlend (double t, double gamma);
} // namespace avc
