// AVC Studio – NDI senden und empfangen. Die NDI-Laufzeit (kostenlos von ndi.video) wird zur Laufzeit
// geladen; ohne sie bleibt NDI einfach aus. „NDI“ ist eine Marke von Vizrt NDI AB.
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace avc::media
{
namespace ndi
{
    // true, wenn die NDI-Laufzeit gefunden und gestartet ist (lädt beim ersten Aufruf)
    bool available ();
    // Warum NDI nicht verfügbar ist (für Anzeige/Protokoll)
    std::string unavailableReason ();
    // Sichtbare NDI-Quellen im Netz (wartet höchstens timeoutMs auf neue)
    std::vector<std::string> findSources (int timeoutMs);
    // Zuletzt gefundene Quellen sofort (ein Hintergrund-Thread sucht laufend, gestartet beim ersten Aufruf)
    std::vector<std::string> knownSources ();

    // Bild als NDI-Quelle senden (RGBA, Zeilen von oben nach unten)
    class Sender
    {
    public:
        explicit Sender (const std::string& name);
        ~Sender();
        bool ok () const { return handle != nullptr; }
        // frameRate: Bilder je Sekunde (für Empfänger); data muss bis zum nächsten Aufruf gültig bleiben
        void sendRgba (const std::uint8_t* data, int width, int height, int frameRateN, int frameRateD);

    private:
        void* handle = nullptr;
    };

    // NDI-Quelle empfangen (blockierend im Aufrufer-Thread)
    class Receiver
    {
    public:
        explicit Receiver (const std::string& sourceName);
        ~Receiver();
        bool ok () const { return handle != nullptr; }
        // wartet bis timeoutMs auf ein Bild; true und RGBA-Pixel bei Erfolg
        bool capture (std::vector<std::uint8_t>& rgba, int& width, int& height, int timeoutMs);

    private:
        void* handle = nullptr;
    };
} // namespace ndi
} // namespace avc::media
