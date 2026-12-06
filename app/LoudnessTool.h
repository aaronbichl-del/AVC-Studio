// AVC Studio – Werkzeug „Lautheit angleichen“: Audio-Cues messen (LUFS) und den Trim auf einen Zielwert setzen
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <avc/Types.h>

#include <vector>

namespace avc::app { class ShowController; }

namespace avc::ui
{
// cues leer = alle Audio-Cues des Workspace
void runLoudnessMatch (app::ShowController& controller, std::vector<CueId> cues);
}
