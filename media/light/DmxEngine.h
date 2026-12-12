// AVC Studio – Licht-Ausgabe: Light-Cues mit Fades (LTP), Art-Net und sACN (E1.31)
// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once

#include <avc/Workspace.h>

#include <juce_core/juce_core.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace avc::media
{
class EngineClock;

using DmxUniverse = std::array<std::uint8_t, 512>;

// ArtDmx-Paket (18 Byte Kopf + Daten); universe = 15-Bit-Port-Adresse
std::vector<std::uint8_t> buildArtDmxPacket (int universe, std::uint8_t sequence, const std::uint8_t* data, int length = 512);
// sACN-/E1.31-Datenpaket (638 Byte); universe 1–63999
std::vector<std::uint8_t> buildSacnPacket (int universe, std::uint8_t sequence, const std::array<std::uint8_t, 16>& cid,
                                           const std::string& sourceName, const std::uint8_t* data, std::uint8_t priority = 100);
// Multicast-Adresse eines sACN-Universums: 239.255.hi.lo
juce::String sacnMulticastAddress (int universe);

class DmxEngine
{
public:
    explicit DmxEngine (const EngineClock* clock = nullptr, bool startSender = true);
    ~DmxEngine();

    // ---- Einrichtung
    void configure (const LightSettings& settings);
    // Übersteuerung: Art-Net/sACN-Ausgabe aussetzen (Werte laufen intern weiter)
    std::atomic<bool> outputSuspended { false };

    // ---- Steuerung (Engine-Thread)
    std::string brokenReason (const Cue& cue) const;
    // offset: so weit ist der Fade schon fortgeschritten („Laden auf Zeit“, Proben ab hier)
    void start (InstanceId id, const Cue& cue, double atTime, double offset = 0.0);
    void stop (InstanceId id, double at);     // friert die aktuellen Werte ein
    void pause (InstanceId id, double at);
    void resume (InstanceId id, double at);
    std::optional<double> finishedAt (InstanceId id);
    void blackout (double at, double fadeTime); // Panik: alles auf 0
    int activeCount () const;

    // ---- Dashboard (Nachrichten-Thread)
    void setLevel (const std::string& fixtureId, const std::string& param, double value); // 0–100, sofort
    double levelOf (const std::string& fixtureId, const std::string& param) const;
    double levelAt (const std::string& fixtureId, const std::string& param, double time) const;

    // ---- Ausgabe
    DmxUniverse universeSnapshot (int universe) const;
    DmxUniverse universeAt (int universe, double time) const;
    std::vector<int> universesInUse () const;
    juce::int64 packetsSent () const { return sent.load(); }
    // Absenderport der eigenen Pakete (damit die Aufnahme sie erkennt); -1 ohne Ausgabe
    int sourcePort () const { return socket != nullptr ? socket->getBoundPort() : -1; }

    double now () const;

private:
    struct Key
    {
        std::string fixture, param;
        bool operator< (const Key& o) const { return fixture < o.fixture || (fixture == o.fixture && param < o.param); }
    };
    struct Channel
    {
        AutomatedValue value;
        InstanceId owner = 0;
    };
    struct Instance
    {
        std::vector<LightLevel> levels;
        double start = 0.0, end = 0.0;
        FadeCurve curve = FadeCurve::Linear;
        bool paused = false;
        double pausedAt = 0.0;
    };

    void freeze (const Key& k, Channel& ch, double at);
    void sendLoop ();

    const EngineClock* clock;
    mutable std::mutex lock;
    LightSettings settings;
    std::map<Key, Channel> channels;
    std::map<InstanceId, Instance> instances;
    std::map<InstanceId, double> finished;

    // Sender
    std::array<std::uint8_t, 16> cid {};
    std::map<int, std::uint8_t> artSeq, sacnSeq;
    std::atomic<juce::int64> sent { 0 };
    std::unique_ptr<juce::DatagramSocket> socket;
    std::unique_ptr<juce::Thread> sender;
    friend class DmxSenderThread;
};
} // namespace avc::media
