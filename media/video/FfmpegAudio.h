// AVC Studio – Audio mit FFmpeg dekodieren (M4A, AAC, MP4/MOV-Tonspuren …)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include "../audio/AudioData.h"

#include <string>

namespace avc::media
{
// Dekodiert die Tonspur vollständig in den Speicher (Original-Samplerate, float planar).
// audioStreamIndex: −1 = beste Tonspur, sonst n-te Tonspur der Datei (0-basiert).
AudioDataPtr decodeAudioWithFfmpeg (const std::string& path, std::string& error, int audioStreamIndex = -1);
} // namespace avc::media
