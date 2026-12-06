// AVC Studio – Spout senden und empfangen (Windows; Bildaustausch zwischen Programmen auf demselben Rechner,
// Gegenstück zu Syphon am Mac). Nutzt das freie Spout-SDK (SpoutDX, BSD-Lizenz, spout.zeal.co).
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace avc::media
{
namespace spout
{
    // true unter Windows (mit Spout gebaut); sonst bleibt Spout aus
    bool available ();
    std::string unavailableReason ();
    // Namen der laufenden Spout-Sender auf diesem Rechner
    std::vector<std::string> senders ();

    // Bild als Spout-Sender anbieten (RGBA, Zeilen von oben nach unten)
    class Sender
    {
    public:
        explicit Sender (const std::string& name);
        ~Sender();
        bool sendRgba (const std::uint8_t* data, int width, int height);

    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
    };

    // Spout-Sender empfangen (im Aufrufer-Thread; eigenes DirectX-Gerät, kein OpenGL nötig)
    class Receiver
    {
    public:
        explicit Receiver (const std::string& senderName);
        ~Receiver();
        // neues Bild als RGBA (Zeilen von oben nach unten); false, wenn es keins gibt
        // connected sagt, ob der Sender überhaupt läuft
        bool capture (std::vector<std::uint8_t>& rgba, int& width, int& height, bool& connected);

    private:
        struct Impl;
        std::unique_ptr<Impl> impl;
    };
} // namespace spout
} // namespace avc::media
