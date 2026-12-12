// SPDX-License-Identifier: AGPL-3.0-or-later
#include "DmxEngine.h"

#include "audio/EngineClock.h"

#include <avc/LightCommand.h>

#include <chrono>
#include <cmath>
#include <cstring>

namespace avc::media
{
// ===================================================================== Pakete

std::vector<std::uint8_t> buildArtDmxPacket (int universe, std::uint8_t sequence, const std::uint8_t* data, int length)
{
    length = std::clamp (length, 2, 512);
    if (length % 2 != 0) ++length; // Art-Net verlangt gerade Länge
    std::vector<std::uint8_t> p (18 + (size_t) length, 0);
    std::memcpy (p.data(), "Art-Net\0", 8);
    p[8] = 0x00; p[9] = 0x50;                  // OpCode 0x5000 (ArtDmx), Low-Byte zuerst
    p[10] = 0; p[11] = 14;                     // Protokollversion 14
    p[12] = sequence;
    p[13] = 0;                                 // Physical
    p[14] = (std::uint8_t) (universe & 0xff);  // SubUni
    p[15] = (std::uint8_t) ((universe >> 8) & 0x7f); // Net
    p[16] = (std::uint8_t) (length >> 8);      // Länge, High-Byte zuerst
    p[17] = (std::uint8_t) (length & 0xff);
    std::memcpy (p.data() + 18, data, (size_t) std::min (length, 512));
    return p;
}

std::vector<std::uint8_t> buildSacnPacket (int universe, std::uint8_t sequence, const std::array<std::uint8_t, 16>& cid,
                                           const std::string& sourceName, const std::uint8_t* data, std::uint8_t priority)
{
    std::vector<std::uint8_t> p (638, 0);
    auto put16 = [&] (size_t at, int v) { p[at] = (std::uint8_t) ((v >> 8) & 0xff); p[at + 1] = (std::uint8_t) (v & 0xff); };
    auto put32 = [&] (size_t at, std::uint32_t v) { for (int i = 0; i < 4; ++i) p[at + (size_t) i] = (std::uint8_t) (v >> (24 - 8 * i)); };
    // Root Layer
    put16 (0, 0x0010);
    put16 (2, 0x0000);
    std::memcpy (p.data() + 4, "ASC-E1.17\0\0\0", 12);
    put16 (16, 0x7000 | (638 - 16));
    put32 (18, 0x00000004);
    std::memcpy (p.data() + 22, cid.data(), 16);
    // Framing Layer
    put16 (38, 0x7000 | (638 - 38));
    put32 (40, 0x00000002);
    std::memcpy (p.data() + 44, sourceName.data(), std::min<size_t> (63, sourceName.size()));
    p[108] = priority;
    put16 (109, 0);       // Sync-Adresse
    p[111] = sequence;
    p[112] = 0;           // Optionen
    put16 (113, universe);
    // DMP Layer
    put16 (115, 0x7000 | (638 - 115));
    p[117] = 0x02;
    p[118] = 0xa1;
    put16 (119, 0x0000);
    put16 (121, 0x0001);
    put16 (123, 513);
    p[125] = 0;           // Startcode
    std::memcpy (p.data() + 126, data, 512);
    return p;
}

juce::String sacnMulticastAddress (int universe)
{
    return "239.255." + juce::String ((universe >> 8) & 0xff) + "." + juce::String (universe & 0xff);
}

// ===================================================================== Sende-Thread

class DmxSenderThread : public juce::Thread
{
public:
    explicit DmxSenderThread (DmxEngine& e) : juce::Thread ("AVC DMX-Ausgabe"), engine (e) {}
    void run () override
    {
        while (! threadShouldExit())
        {
            wait (23); // ~44 Hz
            engine.sendLoop();
        }
    }

private:
    DmxEngine& engine;
};

// ===================================================================== Engine

DmxEngine::DmxEngine (const EngineClock* c, bool startSender) : clock (c)
{
    juce::Random rng;
    rng.setSeedRandomly();
    for (auto& b : cid) b = (std::uint8_t) rng.nextInt (256);
    cid[6] = (std::uint8_t) ((cid[6] & 0x0f) | 0x40); // UUID Version 4
    cid[8] = (std::uint8_t) ((cid[8] & 0x3f) | 0x80);
    if (startSender)
    {
        socket = std::make_unique<juce::DatagramSocket> (true);
        socket->bindToPort (0);
        sender = std::make_unique<DmxSenderThread> (*this);
        sender->startThread (juce::Thread::Priority::high);
    }
}

DmxEngine::~DmxEngine()
{
    if (sender != nullptr)
        sender->stopThread (1000);
}

double DmxEngine::now () const
{
    if (clock != nullptr)
        return clock->now();
    return std::chrono::duration<double> (std::chrono::steady_clock::now().time_since_epoch()).count();
}

void DmxEngine::configure (const LightSettings& s)
{
    std::lock_guard<std::mutex> g (lock);
    settings = s;
}

std::string DmxEngine::brokenReason (const Cue& cue) const
{
    std::lock_guard<std::mutex> g (lock);
    std::vector<LightLevel> levels = cue.light.levels;
    if (levels.empty() && ! cue.light.command.empty())
    {
        auto r = parseLightCommand (cue.light.command, settings.fixtures);
        if (! r.ok()) return r.error;
        levels = r.levels;
    }
    if (levels.empty())
        return "Keine Lichtwerte";
    for (auto& l : levels)
    {
        const Fixture* f = nullptr;
        for (auto& fx : settings.fixtures)
            if (fx.id == l.fixture || fx.name == l.fixture) f = &fx;
        if (f == nullptr)
            return "Unbekannter Scheinwerfer „" + l.fixture + "“";
        if (std::find (f->channels.begin(), f->channels.end(), l.param) == f->channels.end())
            return "Scheinwerfer „" + f->name + "“ hat keinen Parameter „" + l.param + "“";
    }
    return {};
}

void DmxEngine::start (InstanceId id, const Cue& cue, double atTime, double offset)
{
    std::lock_guard<std::mutex> g (lock);
    atTime -= std::max (0.0, offset); // Fade begann entsprechend früher
    Instance in;
    in.levels = cue.light.levels;
    if (in.levels.empty() && ! cue.light.command.empty())
        in.levels = parseLightCommand (cue.light.command, settings.fixtures).levels;
    in.curve = cue.light.curve;
    in.start = atTime;
    in.end = atTime + std::max (0.0, cue.light.fadeTime);
    for (auto& l : in.levels)
    {
        std::string fid = l.fixture;
        for (auto& fx : settings.fixtures)
            if (fx.name == l.fixture && fx.id != l.fixture) fid = fx.id;
        l.fixture = fid;
        auto& ch = channels[{ fid, l.param }];
        ParamRamp r;
        r.param = { ParamId::Kind::Opacity }; // linear zwischen Start- und Zielwert
        r.to = std::clamp (l.value, 0.0, 100.0);
        r.startTime = atTime;
        r.duration = std::max (0.0, cue.light.fadeTime);
        r.curve = cue.light.curve;
        ch.value.applyRamp (r);
        ch.owner = id; // LTP: der jüngste Cue übernimmt den Parameter
    }
    finished.erase (id);
    instances[id] = std::move (in);
}

void DmxEngine::freeze (const Key&, Channel& ch, double at)
{
    ParamRamp r;
    r.param = { ParamId::Kind::Opacity };
    r.relative = true;
    r.to = 0.0;
    r.startTime = at;
    r.duration = 0.0;
    ch.value.applyRamp (r);
}

void DmxEngine::stop (InstanceId id, double at)
{
    std::lock_guard<std::mutex> g (lock);
    for (auto& [k, ch] : channels)
        if (ch.owner == id)
        {
            freeze (k, ch, at);
            ch.owner = 0;
        }
    if (instances.erase (id) > 0)
        finished[id] = at;
}

void DmxEngine::pause (InstanceId id, double at)
{
    std::lock_guard<std::mutex> g (lock);
    auto it = instances.find (id);
    if (it == instances.end() || it->second.paused) return;
    it->second.paused = true;
    it->second.pausedAt = at;
    for (auto& [k, ch] : channels)
        if (ch.owner == id) freeze (k, ch, at);
}

void DmxEngine::resume (InstanceId id, double at)
{
    std::lock_guard<std::mutex> g (lock);
    auto it = instances.find (id);
    if (it == instances.end() || ! it->second.paused) return;
    auto& in = it->second;
    const double remaining = std::max (0.0, in.end - in.pausedAt);
    in.paused = false;
    in.end = at + remaining;
    for (auto& l : in.levels)
    {
        auto c = channels.find ({ l.fixture, l.param });
        if (c == channels.end() || c->second.owner != id) continue;
        ParamRamp r;
        r.param = { ParamId::Kind::Opacity };
        r.to = std::clamp (l.value, 0.0, 100.0);
        r.startTime = at;
        r.duration = remaining;
        r.curve = in.curve;
        c->second.value.applyRamp (r);
    }
}

std::optional<double> DmxEngine::finishedAt (InstanceId id)
{
    std::lock_guard<std::mutex> g (lock);
    if (auto f = finished.find (id); f != finished.end())
        return f->second;
    auto it = instances.find (id);
    if (it == instances.end() || it->second.paused)
        return std::nullopt;
    if (now() >= it->second.end)
    {
        const double end = it->second.end;
        instances.erase (it);
        finished[id] = end;
        if (finished.size() > 2000) finished.erase (finished.begin());
        return end;
    }
    return std::nullopt;
}

void DmxEngine::blackout (double at, double fadeTime)
{
    std::lock_guard<std::mutex> g (lock);
    for (auto& [k, ch] : channels)
    {
        ParamRamp r;
        r.param = { ParamId::Kind::Opacity };
        r.to = 0.0;
        r.startTime = at;
        r.duration = std::max (0.0, fadeTime);
        ch.value.applyRamp (r);
        ch.owner = 0;
    }
    for (auto& [id, in] : instances)
        finished[id] = at;
    instances.clear();
}

int DmxEngine::activeCount () const
{
    std::lock_guard<std::mutex> g (lock);
    return (int) instances.size();
}

void DmxEngine::setLevel (const std::string& fixtureId, const std::string& param, double value)
{
    std::lock_guard<std::mutex> g (lock);
    auto& ch = channels[{ fixtureId, param }];
    ch.value.setImmediate (std::clamp (value, 0.0, 100.0));
    ch.owner = 0;
}

double DmxEngine::levelAt (const std::string& fixtureId, const std::string& param, double time) const
{
    std::lock_guard<std::mutex> g (lock);
    auto it = channels.find ({ fixtureId, param });
    return it == channels.end() ? 0.0 : std::clamp (it->second.value.valueAt (time), 0.0, 100.0);
}

double DmxEngine::levelOf (const std::string& fixtureId, const std::string& param) const
{
    return levelAt (fixtureId, param, now());
}

DmxUniverse DmxEngine::universeAt (int universe, double time) const
{
    DmxUniverse out {};
    std::lock_guard<std::mutex> g (lock);
    for (auto& f : settings.fixtures)
    {
        if (f.universe != universe) continue;
        for (size_t i = 0; i < f.channels.size(); ++i)
        {
            const int addr = f.address - 1 + (int) i;
            if (addr < 0 || addr >= 512) continue;
            auto it = channels.find ({ f.id, f.channels[i] });
            const double v = it == channels.end() ? 0.0 : std::clamp (it->second.value.valueAt (time), 0.0, 100.0);
            out[(size_t) addr] = (std::uint8_t) std::lround (v * 255.0 / 100.0);
        }
    }
    return out;
}

DmxUniverse DmxEngine::universeSnapshot (int universe) const
{
    return universeAt (universe, now());
}

std::vector<int> DmxEngine::universesInUse () const
{
    std::lock_guard<std::mutex> g (lock);
    std::set<int> u;
    for (auto& f : settings.fixtures) u.insert (f.universe);
    return { u.begin(), u.end() };
}

void DmxEngine::sendLoop ()
{
    bool art, sacn;
    juce::String host;
    {
        std::lock_guard<std::mutex> g (lock);
        art = settings.artnet;
        sacn = settings.sacn;
        host = juce::String::fromUTF8 (settings.artnetHost.c_str());
    }
    if ((! art && ! sacn) || socket == nullptr || outputSuspended.load())
        return;
    const double t = now();
    for (int u : universesInUse())
    {
        const auto data = universeAt (u, t);
        if (art)
        {
            auto pkt = buildArtDmxPacket (u, ++artSeq[u] == 0 ? ++artSeq[u] : artSeq[u], data.data());
            if (socket->write (host.isEmpty() ? juce::String ("255.255.255.255") : host, 6454, pkt.data(), (int) pkt.size()) > 0)
                sent.fetch_add (1);
        }
        if (sacn)
        {
            const int su = u + 1;
            auto pkt = buildSacnPacket (su, ++sacnSeq[u], cid, "AVC Studio", data.data());
            if (socket->write (sacnMulticastAddress (su), 5568, pkt.data(), (int) pkt.size()) > 0)
                sent.fetch_add (1);
        }
    }
}
} // namespace avc::media
