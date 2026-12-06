// AVC Studio – Sprachausgabe für Talkback-Ansagen (Windows: eingebaute Sprachausgabe SAPI; sonst ein Hinweiston)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "audio/AudioData.h"

#include <juce_core/juce_core.h>

namespace avc::app
{
// Text als Audio (mono); blockiert kurz (Synthese). Ohne Sprachausgabe: zwei kurze Töne als Hinweis.
// usedSpeech sagt, ob tatsächlich gesprochen wird.
media::AudioDataPtr synthesizeAnnouncement (const juce::String& text, bool& usedSpeech, std::string& error);
}
