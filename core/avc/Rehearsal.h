// AVC Studio – Proben „ab hier“: Zustand herstellen, als wären alle Cues bis zur gewählten Stelle gelaufen
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "Workspace.h"

#include <vector>

namespace avc
{
struct RehearsalStep
{
    CueId cue;
    double loadAt = -1.0; // ≥ 0: vorher auf diese Zeit laden (Fade/Licht sofort am Ziel); < 0: normal starten
};

// Schritte bis vor Cue „from“ in seiner Liste (in Listenreihenfolge, Gruppen aufgeklappt):
// – Licht-Cues: alle, sofort am Ziel (Tracking wie am Lichtpult)
// – Endlos-Cues (Loops, Halten, Kamera, Mikrofon, endloser Text), die bis dahin nicht gestoppt wurden: starten
// – Fades auf diese Cues: sofort am Ziel (mit „Ziel stoppen“ entfällt der Cue ganz)
// Netzwerk-, MIDI-, Script- und sonstige Cues mit Außenwirkung werden nicht wiederholt.
std::vector<RehearsalStep> rehearsalPlan (const Workspace& w, const CueId& from);
} // namespace avc
