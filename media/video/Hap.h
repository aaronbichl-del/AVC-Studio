// AVC Studio – HAP-Videos (Vidvox) ohne Entpacken auf dem Prozessor: Rahmen lesen, Snappy entpacken,
// DXT-Blöcke unverändert an die Grafikkarte geben (HAP = DXT1, HAP Alpha = DXT5, HAP Q = YCoCg in DXT5)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace avc::media::hap
{
enum class Texture : int { None = 0, Dxt1 = 1, Dxt5 = 2, YCoCgDxt5 = 3 };

// Bytes der Textur für ein Bild (Blöcke zu 4×4 Pixeln)
size_t textureBytes (Texture t, int width, int height);

// Einen HAP-Rahmen (ein Paket) entpacken. false bei unbekanntem Format (z. B. HAP Q Alpha, HAP R) –
// dann übernimmt FFmpeg.
bool decodeFrame (const std::uint8_t* data, size_t size, Texture& texture, std::vector<std::uint8_t>& out, std::string& error);

// Snappy-Entpacken (für Tests offen)
bool snappyDecompress (const std::uint8_t* in, size_t size, std::vector<std::uint8_t>& out);

// DXT-Blöcke auf dem Prozessor in RGBA umwandeln (Ersatz, wenn die Grafikkarte kein S3TC kann; Tests)
void toRgba (Texture t, const std::uint8_t* blocks, int width, int height, std::uint8_t* rgba);
} // namespace avc::media::hap
