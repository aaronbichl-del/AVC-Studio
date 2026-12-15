// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ShowControl.h"

#include "ShowController.h"
#include "OscServer.h"
#include "RemoteServer.h"
#include "NetworkSender.h"

#include <avc/Avantis.h>
#include <avc/CueTools.h>
#include <set>
#include <avc/MidiFilePlayback.h>
#include <avc/Osc.h>

#include <juce_javascript/juce_javascript.h>

namespace avc::app
{
namespace
{
    juce::String u8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
    juce::String T (const char* s) { return juce::String::fromUTF8 (s); }
}

// ===================================================================== Timecode

double Timecode::fps (TimecodeFormat f) { return timecodeFps (f); }

Timecode Timecode::fromSeconds (double s, TimecodeFormat f)
{
    const auto l = timecodeFromSeconds (s, f);
    return { l.hours, l.minutes, l.seconds, l.frames };
}

double Timecode::toSeconds (TimecodeFormat f) const
{
    return timecodeToSeconds ({ hours, minutes, seconds, frames }, f);
}

juce::String Timecode::toString () const
{
    return juce::String::formatted ("%02d:%02d:%02d:%02d", hours, minutes, seconds, frames);
}

// ===================================================================== Bausteine

namespace showcontrol
{
std::vector<juce::MidiMessage> buildMidi (const MidiParams& p, juce::String& error)
{
    const int ch = juce::jlimit (1, 16, p.channel);
    const int d1 = juce::jlimit (0, 127, p.data1), d2 = juce::jlimit (0, 127, p.data2);
    switch (p.kind)
    {
        case MidiKind::NoteOn: return { juce::MidiMessage::noteOn (ch, d1, (juce::uint8) d2) };
        case MidiKind::NoteOff: return { juce::MidiMessage::noteOff (ch, d1, (juce::uint8) d2) };
        case MidiKind::ControlChange: return { juce::MidiMessage::controllerEvent (ch, d1, d2) };
        case MidiKind::ProgramChange: return { juce::MidiMessage::programChange (ch, d1) };
        case MidiKind::PitchBend: return { juce::MidiMessage::pitchWheel (ch, juce::jlimit (0, 16383, p.data1)) };
        case MidiKind::Msc:
        {
            std::vector<juce::uint8> b { 0xF0, 0x7F, (juce::uint8) juce::jlimit (0, 127, p.mscDevice), 0x02,
                                         (juce::uint8) juce::jlimit (0, 127, p.mscCommandFormat), (juce::uint8) juce::jlimit (0, 127, p.mscCommand) };
            for (char c : p.mscCue) if (std::isdigit ((unsigned char) c) || c == '.') b.push_back ((juce::uint8) c);
            if (! p.mscList.empty())
            {
                b.push_back (0x00);
                for (char c : p.mscList) if (std::isdigit ((unsigned char) c) || c == '.') b.push_back ((juce::uint8) c);
            }
            b.push_back (0xF7);
            return { juce::MidiMessage (b.data(), (int) b.size()) };
        }
        case MidiKind::SysEx:
        {
            juce::MemoryBlock mb;
            juce::String hex = u8 (p.sysex).removeCharacters (" ,");
            if (hex.startsWithIgnoreCase ("F0")) hex = hex.substring (2);
            if (hex.endsWithIgnoreCase ("F7")) hex = hex.dropLastCharacters (2);
            if (! hex.containsOnly ("0123456789abcdefABCDEF") || hex.length() % 2 != 0)
            {
                error = T ("SysEx muss aus Hex-Bytes bestehen (z. B. 7E 7F 09 01).");
                return {};
            }
            mb.loadFromHexString (hex);
            return { juce::MidiMessage::createSysExMessage (mb.getData(), (int) mb.getSize()) };
        }
    }
    return {};
}

bool matchesTrigger (const std::string& trigger, const juce::MidiMessage& m)
{
    juce::StringArray t;
    t.addTokens (u8 (trigger).toLowerCase(), " ", "");
    t.removeEmptyStrings();
    if (t.size() < 3) return false;
    const int ch = t[1].getIntValue();
    if (m.getChannel() != ch) return false;
    if (t[0] == "note") return m.isNoteOn() && m.getNoteNumber() == t[2].getIntValue();
    if (t[0] == "cc") return m.isController() && m.getControllerNumber() == t[2].getIntValue()
                          && (t.size() < 4 || m.getControllerValue() == t[3].getIntValue());
    if (t[0] == "pc") return m.isProgramChange() && m.getProgramChangeNumber() == t[2].getIntValue();
    return false;
}

juce::MidiMessage quarterFrame (int piece, const Timecode& tc, TimecodeFormat f)
{
    int rate = 1;
    switch (f) { case TimecodeFormat::Fps24: rate = 0; break; case TimecodeFormat::Fps25: rate = 1; break;
                 case TimecodeFormat::Fps2997Drop: rate = 2; break; case TimecodeFormat::Fps30: rate = 3; break; }
    int v = 0;
    switch (piece)
    {
        case 0: v = tc.frames & 0x0F; break;
        case 1: v = (tc.frames >> 4) & 0x01; break;
        case 2: v = tc.seconds & 0x0F; break;
        case 3: v = (tc.seconds >> 4) & 0x03; break;
        case 4: v = tc.minutes & 0x0F; break;
        case 5: v = (tc.minutes >> 4) & 0x03; break;
        case 6: v = tc.hours & 0x0F; break;
        default: v = ((tc.hours >> 4) & 0x01) | (rate << 1); break;
    }
    return juce::MidiMessage::quarterFrame (piece, v);
}

bool parseMsc (const juce::MidiMessage& m, Msc& out)
{
    if (! m.isSysEx()) return false;
    const auto* d = m.getSysExData();
    const int n = m.getSysExDataSize();
    if (n < 5 || d[0] != 0x7F || d[2] != 0x02) return false;
    out.device = d[1];
    out.format = d[3];
    out.command = d[4];
    juce::String cue, list;
    int i = 5, field = 0;
    for (; i < n; ++i)
    {
        if (d[i] == 0x00) { if (++field > 1) break; continue; }
        (field == 0 ? cue : list) += (juce::juce_wchar) d[i];
    }
    out.cue = cue;
    out.list = list;
    return true;
}
} // namespace showcontrol

// ===================================================================== MTC-Erzeuger

class ShowControl::TimecodeThread : public juce::Thread
{
public:
    explicit TimecodeThread (ShowControl& o) : juce::Thread ("AVC Timecode"), owner (o) { startThread (juce::Thread::Priority::high); }
    ~TimecodeThread() override { stopThread (1000); }

    struct Gen
    {
        TimecodeFormat format = TimecodeFormat::Fps25;
        double tcStart = 0.0, startAt = 0.0, duration = 0.0;
        std::optional<double> pausedAt;
        double paused = 0.0;
        long long lastPiece = -1;
        std::optional<double> stopAt;
        std::optional<double> finished;
    };

    void run () override
    {
        while (! threadShouldExit())
        {
            wait (1);
            owner.pollLtc();
            const double now = owner.clock.now();
            std::lock_guard<std::mutex> g (lock);
            runFiles (now);
            runValues (now);
            for (auto& [id, gen] : gens)
            {
                if (gen.finished || gen.pausedAt || now < gen.startAt) continue;
                if (gen.stopAt && now >= *gen.stopAt) { gen.finished = *gen.stopAt; continue; }
                const double elapsed = now - gen.startAt - gen.paused;
                if (std::isfinite (gen.duration) && elapsed >= gen.duration) { gen.finished = gen.startAt + gen.paused + gen.duration; continue; }
                const double fps = Timecode::fps (gen.format);
                const long long piece = (long long) std::floor (elapsed * fps * 4.0);
                if (gen.lastPiece < 0 || piece - gen.lastPiece > 8)
                {
                    // Neustart: Vollbild-Nachricht, dann Viertelbilder
                    const auto tc = Timecode::fromSeconds (gen.tcStart + elapsed, gen.format);
                    owner.sendMidi (juce::MidiMessage::fullFrame (tc.hours, tc.minutes, tc.seconds, tc.frames,
                        gen.format == TimecodeFormat::Fps24 ? juce::MidiMessage::fps24 : gen.format == TimecodeFormat::Fps25 ? juce::MidiMessage::fps25
                        : gen.format == TimecodeFormat::Fps2997Drop ? juce::MidiMessage::fps30drop : juce::MidiMessage::fps30));
                    gen.lastPiece = piece - (piece % 8) - 1;
                }
                while (gen.lastPiece < piece)
                {
                    ++gen.lastPiece;
                    const int k = (int) (gen.lastPiece % 8);
                    // Ein Satz aus 8 Viertelbildern beschreibt das Bild zu Beginn des Satzes
                    const double setStart = (double) (gen.lastPiece - k) / (fps * 4.0);
                    owner.sendMidi (showcontrol::quarterFrame (k, Timecode::fromSeconds (gen.tcStart + setStart, gen.format), gen.format));
                }
            }
        }
    }

    // MIDI-Datei-Wiedergabe
    struct FileGen
    {
        std::shared_ptr<const MidiEvents> events;
        std::vector<double> times;
        MidiFilePlayback play;
        std::uint16_t channels = 0; // benutzte Kanäle (für „Alle Noten aus“)
    };

    void notesOff (const FileGen& f)
    {
        for (int ch = 1; ch <= 16; ++ch)
            if ((f.channels >> (ch - 1)) & 1)
            {
                owner.sendMidi (juce::MidiMessage::controllerEvent (ch, 64, 0));
                owner.sendMidi (juce::MidiMessage::allNotesOff (ch));
            }
    }

    void runFiles (double now)
    {
        for (auto& [id, f] : files)
            if (f.play.run (now, [this, &f] (size_t i) { owner.sendMidi ((*f.events)[i].second); }))
                notesOff (f);
    }

    // Netzwerk-/MIDI-Fades: Wert über Zeit mit fester Senderate
    struct ValueGen
    {
        ValueFade fade;
        std::function<void (double)> send;
        double startAt = 0.0, offset = 0.0, paused = 0.0;
        std::optional<double> pausedAt, stopAt, finished;
        double lastSend = -1.0;
    };

    void runValues (double now)
    {
        for (auto& [id, v] : values)
        {
            if (v.finished || v.pausedAt || now < v.startAt) continue;
            if (v.stopAt && now >= *v.stopAt) { v.finished = *v.stopAt; continue; }
            const double t = now - v.startAt - v.paused + v.offset;
            if (t >= v.fade.duration)
            {
                v.send (v.fade.to); // Endwert immer exakt senden
                v.finished = v.startAt + v.paused + std::max (0.0, v.fade.duration - v.offset);
                continue;
            }
            if (v.lastSend < 0.0 || now - v.lastSend >= 1.0 / std::max (1.0, v.fade.rate))
            {
                v.send (v.fade.valueAt (t));
                v.lastSend = now;
            }
        }
    }

    std::mutex lock;
    std::map<InstanceId, Gen> gens;
    std::map<InstanceId, FileGen> files;
    std::map<InstanceId, ValueGen> values;

private:
    ShowControl& owner;
};

// ===================================================================== Steuerung

ShowControl::ShowControl (ShowController& c, const media::EngineClock& clk) : controller (c), clock (clk)
{
    startTimerHz (30);
    oscServer = std::make_unique<OscServer> (controller);
    oscServer->isSuspended = [this] (bool local) { return local ? overrides.networkLocal.load() : overrides.networkExternal.load(); };
    oscServer->onIncoming = [this] (const juce::String& t) { noteIncoming (t); };
    remoteServer = std::make_unique<RemoteServer> (controller);
    remoteServer->isSuspended = [this] { return overrides.networkExternal.load(); };
    net = std::make_unique<NetworkSender>();
    net->log = [this] (const juce::String& t) { juce::MessageManager::callAsync ([this, t] { controller.log (t); }); };
    backupNet = std::make_unique<NetworkSender>();
    backupNet->log = net->log;
    tcThread = std::make_unique<TimecodeThread> (*this);
}

ShowControl::~ShowControl()
{
    stopTimer();
    tcThread.reset();
    net.reset();
    backupNet.reset();
    remoteServer.reset();
    oscServer.reset();
    for (auto& in : midiInputs) in->stop();
}

bool ShowControl::networkSuspended (const juce::String& host) const
{
    const bool local = host == "localhost" || OscServer::isLocalAddress (host);
    return local ? overrides.networkLocal.load() : overrides.networkExternal.load();
}

int ShowControl::oscListeners () const { return oscServer->listenerCount(); }

juce::StringArray ShowControl::remoteAddresses () const { return remoteServer->addresses(); }
juce::String ShowControl::remoteAddress () const { return remoteServer->address(); }

void ShowControl::tick () { oscServer->tick(); }

// ----------------------------------------------------------------- MSC-Broadcast

namespace
{
    juce::MidiMessage mscMessage (int device, int format, int command, const std::string& cue)
    {
        std::vector<juce::uint8> d { 0x7F, (juce::uint8) device, 0x02, (juce::uint8) format, (juce::uint8) command };
        for (char ch : cue) d.push_back ((juce::uint8) ch);
        return juce::MidiMessage::createSysExMessage (d.data(), (int) d.size());
    }
}

void ShowControl::broadcastGo (const std::string& cueNumber)
{
    ControlSettings s;
    { std::lock_guard<std::mutex> g (lock); s = settings; }
    if (s.mscBroadcast) sendMidi (mscMessage (s.mscBroadcastDevice, s.mscBroadcastFormat, 0x01, cueNumber));
}

void ShowControl::broadcastAllOff ()
{
    ControlSettings s;
    { std::lock_guard<std::mutex> g (lock); s = settings; }
    if (s.mscBroadcast) sendMidi (mscMessage (s.mscBroadcastDevice, s.mscBroadcastFormat, 0x08, {}));
}

void ShowControl::broadcastReset ()
{
    ControlSettings s;
    { std::lock_guard<std::mutex> g (lock); s = settings; }
    if (s.mscBroadcast) sendMidi (mscMessage (s.mscBroadcastDevice, s.mscBroadcastFormat, 0x0A, {}));
}

juce::StringArray ShowControl::midiInputNames ()
{
    juce::StringArray a;
    for (auto& d : juce::MidiInput::getAvailableDevices()) a.add (d.name);
    return a;
}

juce::StringArray ShowControl::midiOutputNames ()
{
    juce::StringArray a;
    for (auto& d : juce::MidiOutput::getAvailableDevices()) a.add (d.name);
    return a;
}

void ShowControl::configureNetwork (const WorkspaceSettings& ws)
{
    const auto& s = ws.control;
    // Netzwerk-Ziele
    {
        std::lock_guard<std::mutex> g (lock);
        networkPatches = ws.networkPatches;
        auto patches = networkPatches;
        std::vector<NetworkPatch> backup;
        backupOn = s.backupEnabled && ! s.backupHost.empty();
        if (backupOn)
        {
            NetworkPatch b;
            b.id = kBackupPatch;
            b.name = "Backup";
            b.host = s.backupHost;
            b.port = s.backupPort;
            backup.push_back (b);
        }
        net->configure (patches);
        backupNet->configure (backup);
        settings = s;
    }
}

void ShowControl::configure (const WorkspaceSettings& ws, bool devices)
{
    if (! devices)
    {
        configureNetwork (ws);
        return;
    }
    const auto& s = ws.control;
    // OSC-Empfang (mit Antworten an den Absender)
    const int wantOsc = s.oscEnabled ? s.oscPort : 0;
    if (wantOsc != oscPort)
    {
        if (oscServer->listen (wantOsc)) oscPort = wantOsc;
        else
        {
            oscServer->listen (0);
            oscPort = 0;
            controller.log (T ("OSC-Port ") + juce::String (s.oscPort) + T (" ist belegt – OSC-Empfang aus."));
        }
    }
    // Browser-Fernbedienung
    if (! remoteServer->start (s.remoteEnabled ? s.remotePort : 0, s.remotePin, s.accessCodes))
        controller.log (T ("Fernbedienung: Port ") + juce::String (s.remotePort) + T (" ist belegt."));

    configureNetwork (ws);
    ltcFormat.store ((int) s.ltcFormat);
    ltcChannel.store (s.timecodeEnabled ? s.ltcInput : -1);

    // MIDI-Eingänge (leerer Name = alle)
    for (auto& in : midiInputs) in->stop();
    midiInputs.clear();
    for (auto& d : juce::MidiInput::getAvailableDevices())
        if (s.midiInput.empty() || d.name == u8 (s.midiInput))
            if (auto in = juce::MidiInput::openDevice (d.identifier, this))
            {
                in->start();
                midiInputs.push_back (std::move (in));
            }

    // MIDI-Ausgang
    std::unique_ptr<juce::MidiOutput> out;
    for (auto& d : juce::MidiOutput::getAvailableDevices())
        if (s.midiOutput.empty() ? out == nullptr : d.name == u8 (s.midiOutput))
            out = juce::MidiOutput::openDevice (d.identifier);
    std::lock_guard<std::mutex> g (lock);
    midiOut = std::move (out);
}

std::string ShowControl::brokenReason (const Cue& c) const
{
    std::lock_guard<std::mutex> g (lock);
    switch (c.type)
    {
        case CueType::Network:
        {
            const NetworkPatch* p = nullptr;
            for (auto& n : networkPatches) if (n.id == c.network.patch) p = &n;
            if (p == nullptr) return "Kein Netzwerk-Patch gewählt";
            if (p->avantis)
                return avantisMessageError (c.network.fade.enabled ? withFadeValue (c.network.message, c.network.fade.from) : c.network.message, avantisConsoleFromInt (p->console));
            if (p->osc)
            {
                OscMessage m;
                std::string err;
                const auto text = c.network.fade.enabled ? withFadeValue (c.network.message, c.network.fade.from) : c.network.message;
                if (! parseOscText (text, m, err)) return err;
            }
            return {};
        }
        case CueType::Midi:
        case CueType::Timecode:
        case CueType::MidiFile:
        {
            if (midiOut == nullptr) return "Kein MIDI-Ausgang verfügbar";
            if (c.type == CueType::Midi)
            {
                juce::String err;
                showcontrol::buildMidi (c.midi, err);
                if (err.isNotEmpty()) return err.toStdString();
            }
            return {};
        }
        case CueType::Script:
            return c.script.code.empty() ? "Kein Script" : "";
        default:
            return {};
    }
}

namespace
{
    // Art einer MIDI-Nachricht für die Übersteuerungen
    enum class MidiKindClass { Voice, Msc, SysEx, Timecode };
    MidiKindClass classify (const juce::MidiMessage& m)
    {
        if (m.isQuarterFrame() || m.isFullFrame()) return MidiKindClass::Timecode;
        if (m.isSysEx())
        {
            const auto* d = m.getSysExData();
            return m.getSysExDataSize() >= 3 && d[0] == 0x7F && d[2] == 0x02 ? MidiKindClass::Msc : MidiKindClass::SysEx;
        }
        return MidiKindClass::Voice;
    }
}

bool ShowControl::midiSuspended (const juce::MidiMessage& m) const
{
    switch (classify (m))
    {
        case MidiKindClass::Voice: return overrides.midiVoice.load();
        case MidiKindClass::Msc: return overrides.msc.load();
        case MidiKindClass::SysEx: return overrides.sysex.load();
        case MidiKindClass::Timecode: return overrides.timecode.load();
    }
    return false;
}

void ShowControl::sendMidi (const juce::MidiMessage& m)
{
    if (midiSuspended (m)) return;
    std::lock_guard<std::mutex> g (lock);
    if (midiOut != nullptr)
        midiOut->sendMessageNow (m);
}

void ShowControl::fire (const Cue& c, double)
{
    switch (c.type)
    {
        case CueType::Network:
            sendNetwork (c.network.patch, c.network.message);
            break;
        case CueType::Midi:
        {
            juce::String err;
            for (auto& m : showcontrol::buildMidi (c.midi, err))
                sendMidi (m);
            break;
        }
        case CueType::Script:
        {
            const std::string code = c.script.code, name = c.number.empty() ? c.displayName() : c.number;
            juce::MessageManager::callAsync ([this, code, name] { runScript (code, name); });
            break;
        }
        default:
            break;
    }
}

void ShowControl::mirror (const std::string& oscText)
{
    // ohne networkSuspended: dessen Adapter-Abfrage ist unter Windows zu langsam für den Engine-Takt
    if (! backupOn.load() || overrides.networkExternal.load()) return;
    backupNet->send (kBackupPatch, oscText);
}

void ShowControl::sendNetwork (const std::string& patchId, const std::string& text)
{
    juce::String host;
    {
        std::lock_guard<std::mutex> g (lock);
        for (auto& n : networkPatches) if (n.id == patchId && n.enabled) host = u8 (n.host); // ausgeschaltet: verwerfen
    }
    if (host.isEmpty() || networkSuspended (host)) return;
    net->send (patchId, text);
}

// ----------------------------------------------------------------- Netzwerk-/MIDI-Fade

void ShowControl::startValueFade (InstanceId id, const Cue& c, double atTime, double offset)
{
    TimecodeThread::ValueGen v;
    v.startAt = atTime;
    v.offset = offset;
    if (c.type == CueType::Network)
    {
        v.fade = c.network.fade;
        const std::string patch = c.network.patch, msg = c.network.message;
        v.send = [this, patch, msg] (double x) { sendNetwork (patch, withFadeValue (msg, x)); };
    }
    else
    {
        v.fade = c.midi.fade;
        const MidiParams p = c.midi;
        v.send = [this, p] (double x)
        {
            const int ch = juce::jlimit (1, 16, p.channel);
            if (p.kind == MidiKind::PitchBend)
                sendMidi (juce::MidiMessage::pitchWheel (ch, juce::jlimit (0, 16383, juce::roundToInt (x))));
            else
                sendMidi (juce::MidiMessage::controllerEvent (ch, juce::jlimit (0, 127, p.data1), juce::jlimit (0, 127, juce::roundToInt (x))));
        };
    }
    std::lock_guard<std::mutex> g (tcThread->lock);
    tcThread->values[id] = std::move (v);
}

void ShowControl::stopValueFade (InstanceId id, double atTime)
{
    std::lock_guard<std::mutex> g (tcThread->lock);
    if (auto it = tcThread->values.find (id); it != tcThread->values.end()) it->second.stopAt = atTime;
}

void ShowControl::pauseValueFade (InstanceId id, double atTime)
{
    std::lock_guard<std::mutex> g (tcThread->lock);
    if (auto it = tcThread->values.find (id); it != tcThread->values.end() && ! it->second.pausedAt) it->second.pausedAt = atTime;
}

void ShowControl::resumeValueFade (InstanceId id, double atTime)
{
    std::lock_guard<std::mutex> g (tcThread->lock);
    if (auto it = tcThread->values.find (id); it != tcThread->values.end() && it->second.pausedAt)
    {
        it->second.paused += std::max (0.0, atTime - *it->second.pausedAt);
        it->second.pausedAt.reset();
    }
}

std::optional<double> ShowControl::valueFadeFinishedAt (InstanceId id)
{
    std::lock_guard<std::mutex> g (tcThread->lock);
    auto it = tcThread->values.find (id);
    if (it == tcThread->values.end()) return 0.0;
    const auto fin = it->second.finished;
    if (fin) tcThread->values.erase (it);
    return fin;
}

// ----------------------------------------------------------------- MIDI-Datei-Cue

bool ShowControl::loadMidiFile (const std::string& path, MidiEvents& events, double& duration, std::string& error)
{
    juce::File f (juce::String::fromUTF8 (path.c_str()));
    juce::FileInputStream in (f);
    juce::MidiFile mf;
    if (! in.openedOk() || ! mf.readFrom (in)) { error = "MIDI-Datei kann nicht gelesen werden"; return false; }
    mf.convertTimestampTicksToSeconds();
    events.clear();
    duration = 0.0;
    for (int t = 0; t < mf.getNumTracks(); ++t)
        for (auto* e : *mf.getTrack (t))
        {
            duration = std::max (duration, e->message.getTimeStamp());
            if (e->message.isMetaEvent()) continue;
            events.push_back ({ e->message.getTimeStamp(), e->message });
        }
    std::stable_sort (events.begin(), events.end(), [] (const auto& a, const auto& b) { return a.first < b.first; });
    return true;
}

void ShowControl::startMidiFile (InstanceId id, const Cue& c, double atTime, double offset)
{
    auto ev = std::make_shared<MidiEvents>();
    double dur = 0.0;
    std::string err;
    if (! loadMidiFile (c.midiFile.file, *ev, dur, err))
        controller.log (T ("MIDI-Datei: ") + u8 (err));
    std::lock_guard<std::mutex> g (tcThread->lock);
    auto& f = tcThread->files[id];
    f.events = ev;
    f.times.clear();
    f.channels = 0;
    for (auto& [t, m] : *ev)
    {
        f.times.push_back (t);
        if (m.getChannel() > 0) f.channels |= (std::uint16_t) (1u << (m.getChannel() - 1));
    }
    f.play.start (&f.times, dur, c.midiFile.rate, c.midiFile.playCount, atTime, offset);

}

void ShowControl::stopMidiFile (InstanceId id, double atTime)
{
    std::lock_guard<std::mutex> g (tcThread->lock);
    if (auto it = tcThread->files.find (id); it != tcThread->files.end()) it->second.play.stop (atTime);
}

void ShowControl::pauseMidiFile (InstanceId id, double atTime)
{
    std::lock_guard<std::mutex> g (tcThread->lock);
    if (auto it = tcThread->files.find (id); it != tcThread->files.end() && ! it->second.play.isPaused())
    {
        it->second.play.pause (atTime);
        tcThread->notesOff (it->second);
    }
}

void ShowControl::resumeMidiFile (InstanceId id, double atTime)
{
    std::lock_guard<std::mutex> g (tcThread->lock);
    if (auto it = tcThread->files.find (id); it != tcThread->files.end()) it->second.play.resume (atTime);
}

std::optional<double> ShowControl::midiFileFinishedAt (InstanceId id)
{
    std::lock_guard<std::mutex> g (tcThread->lock);
    auto it = tcThread->files.find (id);
    if (it == tcThread->files.end()) return 0.0;
    const auto fin = it->second.play.finishedAt();
    if (! fin) return std::nullopt;
    const double t = *fin;
    tcThread->files.erase (it);
    return t;
}

// ----------------------------------------------------------------- Timecode-Cue

void ShowControl::startTimecode (InstanceId id, const Cue& c, double atTime, double offset)
{
    std::lock_guard<std::mutex> g (tcThread->lock);
    TimecodeThread::Gen gen;
    gen.format = c.timecode.format;
    gen.tcStart = c.timecode.startTime + offset;
    gen.startAt = atTime;
    gen.duration = std::isfinite (c.timecode.duration) ? std::max (0.0, c.timecode.duration - offset) : kInfinite;
    tcThread->gens[id] = gen;
}

void ShowControl::stopTimecode (InstanceId id, double atTime)
{
    std::lock_guard<std::mutex> g (tcThread->lock);
    if (auto it = tcThread->gens.find (id); it != tcThread->gens.end()) it->second.stopAt = atTime;
}

void ShowControl::pauseTimecode (InstanceId id, double atTime)
{
    std::lock_guard<std::mutex> g (tcThread->lock);
    if (auto it = tcThread->gens.find (id); it != tcThread->gens.end() && ! it->second.pausedAt) it->second.pausedAt = atTime;
}

void ShowControl::resumeTimecode (InstanceId id, double atTime)
{
    std::lock_guard<std::mutex> g (tcThread->lock);
    if (auto it = tcThread->gens.find (id); it != tcThread->gens.end() && it->second.pausedAt)
    {
        it->second.paused += std::max (0.0, atTime - *it->second.pausedAt);
        it->second.pausedAt.reset();
        it->second.lastPiece = -1;
    }
}

std::optional<double> ShowControl::timecodeFinishedAt (InstanceId id)
{
    std::lock_guard<std::mutex> g (tcThread->lock);
    auto it = tcThread->gens.find (id);
    if (it == tcThread->gens.end()) return 0.0;
    if (! it->second.finished) return std::nullopt;
    const double t = *it->second.finished;
    tcThread->gens.erase (it);
    return t;
}

// ----------------------------------------------------------------- Empfang

void ShowControl::noteIncoming (const juce::String& text)
{
    std::lock_guard<std::mutex> g (lock);
    incoming = juce::Time::getCurrentTime().formatted ("%H:%M:%S  ") + text;
}

juce::String ShowControl::lastIncoming () const
{
    std::lock_guard<std::mutex> g (lock);
    return incoming;
}

ShowControl::TimecodeStatus ShowControl::timecodeStatus () const
{
    TimecodeStatus st;
    std::lock_guard<std::mutex> g (lock);
    st.enabled = settings.timecodeEnabled;
    st.source = timecodeSource;
    st.value = lastTimecode < 0.0 ? juce::String ("--:--:--:--") : Timecode::fromSeconds (lastTimecode, mtcFormat).toString();
    st.format = mtcFormat == TimecodeFormat::Fps24 ? "24 fps" : mtcFormat == TimecodeFormat::Fps25 ? "25 fps"
              : mtcFormat == TimecodeFormat::Fps2997Drop ? T ("29,97 Drop-Frame") : "30 fps";
    if (lastTimecodeMs != 0) st.secondsSinceLast = (juce::Time::getMillisecondCounter() - lastTimecodeMs) / 1000.0;
    return st;
}

juce::String ShowControl::receivedTimecode () const
{
    std::lock_guard<std::mutex> g (lock);
    return lastTimecode < 0.0 ? juce::String ("--:--:--:--") : Timecode::fromSeconds (lastTimecode, mtcFormat).toString();
}

void ShowControl::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
{
    // MIDI-Takt (24-mal je Viertelnote) und Active Sensing tragen keine Bedeutung für Cues und würden nur die Warteschlange füllen
    if (m.isMidiClock() || m.isActiveSense()) return;
    if (midiSuspended (m)) return;
    // Viertelbilder direkt hier auswerten (häufig), alles andere im Nachrichten-Thread
    if (m.isQuarterFrame())
    {
        const int piece = m.getQuarterFrameSequenceNumber(), value = m.getQuarterFrameValue();
        double seconds = -1.0;
        {
            std::lock_guard<std::mutex> g (lock);
            mtcPieces[piece] = value;
            mtcMask |= 1 << piece;
            if (piece == 7 && mtcMask == 0xFF)
            {
                Timecode tc;
                tc.frames = mtcPieces[0] | ((mtcPieces[1] & 1) << 4);
                tc.seconds = mtcPieces[2] | ((mtcPieces[3] & 3) << 4);
                tc.minutes = mtcPieces[4] | ((mtcPieces[5] & 3) << 4);
                tc.hours = mtcPieces[6] | ((mtcPieces[7] & 1) << 4);
                const int rate = (mtcPieces[7] >> 1) & 3;
                timecodeSource = "MTC";
                mtcFormat = rate == 0 ? TimecodeFormat::Fps24 : rate == 1 ? TimecodeFormat::Fps25 : rate == 2 ? TimecodeFormat::Fps2997Drop : TimecodeFormat::Fps30;
                // Ein vollständiger Satz dauert 2 Bilder
                seconds = tc.toSeconds (mtcFormat) + 2.0 / Timecode::fps (mtcFormat);
                mtcMask = 0;
            }
        }
        if (seconds >= 0.0)
            juce::MessageManager::callAsync ([this, seconds] { handleTimecode (seconds); });
        return;
    }
    juce::MessageManager::callAsync ([this, m] { handleMidiOnMessageThread (m); });
}

void ShowControl::handleMidiOnMessageThread (const juce::MidiMessage& m)
{
    ShowController::SourceScope src ("MIDI");
    noteIncoming ("MIDI " + m.getDescription());
    if (midiLearn && (m.isNoteOn() || m.isController() || m.isProgramChange()))
    {
        auto learn = midiLearn; // darf sich beim Aufruf selbst entfernen
        learn (m);
        return;
    }
    int hours, minutes, seconds, frames;
    juce::MidiMessage::SmpteTimecodeType type;
    if (m.isFullFrame())
    {
        m.getFullFrameParameters (hours, minutes, seconds, frames, type);
        const auto f = type == juce::MidiMessage::fps24 ? TimecodeFormat::Fps24 : type == juce::MidiMessage::fps25 ? TimecodeFormat::Fps25
                     : type == juce::MidiMessage::fps30drop ? TimecodeFormat::Fps2997Drop : TimecodeFormat::Fps30;
        { std::lock_guard<std::mutex> g (lock); mtcFormat = f; lastTimecode = -1.0; timecodeSource = "MTC"; } // Sprung: keine Auslöser dazwischen
        handleTimecode (Timecode { hours, minutes, seconds, frames }.toSeconds (f));
        return;
    }
    showcontrol::Msc msc;
    if (showcontrol::parseMsc (m, msc))
    {
        ControlSettings s;
        { std::lock_guard<std::mutex> g (lock); s = settings; }
        if (! s.mscReceive || (msc.device != 0x7F && msc.device != s.mscDeviceId)) return;
        CueId id;
        if (msc.cue.isNotEmpty())
        {
            ShowController::Guard g (controller.modelLock());
            if (const Cue* c = controller.workspace().findByNumber (msc.cue.toStdString())) id = c->id;
        }
        switch (msc.command)
        {
            case 0x01: if (id.empty()) controller.go (controller.mainListId()); else controller.startCue (id); break; // GO
            case 0x02: if (id.empty()) controller.pauseAll(); else controller.pauseOrResumeCue (id); break;          // STOP
            case 0x03: if (id.empty()) controller.resumeAll(); else controller.pauseOrResumeCue (id); break;         // RESUME
            case 0x0A: controller.stopAll(); break;                                                                     // RESET
            case 0x08: controller.stopAll(); break;                                                                     // ALL_OFF
            default: break;
        }
        return;
    }
    // MIDI-Auslöser der Cues
    std::vector<CueId> hits;
    {
        ShowController::Guard g (controller.modelLock());
        controller.workspace().forEach ([&] (Cue& c)
        {
            if (! c.midiTrigger.empty() && showcontrol::matchesTrigger (c.midiTrigger, m)) hits.push_back (c.id);
        });
    }
    for (auto& id : hits) controller.startCue (id);
}

void ShowControl::processAudioInput (const float* const* inputs, int numInputs, int numSamples, double sampleRate)
{
    const int ch = ltcChannel.load (std::memory_order_relaxed);
    if (ch < 0 || ch >= numInputs || inputs[ch] == nullptr)
        return;
    if (sampleRate != ltcRate)
    {
        ltcDecoder.reset (sampleRate);
        ltcRate = sampleRate;
    }
    const auto f = (TimecodeFormat) ltcFormat.load (std::memory_order_relaxed);
    const float* x = inputs[ch];
    for (int i = 0; i < numSamples; ++i)
    {
        TimecodeLabel l;
        bool drop = false;
        if (ltcDecoder.push (x[i], l, drop))
        {
            // Erkannt am Ende des Rahmens: Zeit des nächsten Bildes; Rest des Puffers dazurechnen
            ltcSeconds.store (timecodeToSeconds (l, f) + 1.0 / timecodeFps (f) + (numSamples - 1 - i) / sampleRate, std::memory_order_relaxed);
            ltcCount.fetch_add (1, std::memory_order_release);
        }
    }
}

void ShowControl::pollLtc ()
{
    const auto n = ltcCount.load (std::memory_order_acquire);
    if (n == ltcHandled) return;
    ltcHandled = n;
    const double seconds = ltcSeconds.load (std::memory_order_relaxed);
    { std::lock_guard<std::mutex> g (lock); mtcFormat = (TimecodeFormat) ltcFormat.load(); timecodeSource = "LTC"; }
    juce::MessageManager::callAsync ([this, seconds] { handleTimecode (seconds); });
}

void ShowControl::handleTimecode (double seconds)
{
    ShowController::SourceScope src ("Timecode");
    if (overrides.timecode.load()) return;
    double prev;
    bool chase;
    {
        std::lock_guard<std::mutex> g (lock);
        lastTimecodeMs = juce::Time::getMillisecondCounter();
        freewheeling = false; // der Eingang ist wieder da
        if (! settings.timecodeEnabled) { lastTimecode = seconds; return; }
        chase = settings.timecodeChase;
        prev = lastTimecode;
        lastTimecode = seconds;
    }
    if (prev < 0.0 || seconds < prev || seconds - prev > 2.0)
    {
        // Sprung oder Start: ohne Nachlauf nur die Zeit merken, mit Nachlauf die passenden Cues mitlaufen lassen
        if (chase) chaseTimecode (seconds, prev >= 0.0);
        return;
    }
    fireTimecodeRange (prev, seconds);
}

void ShowControl::fireTimecodeRange (double prev, double now)
{
    std::vector<CueId> hits;
    {
        ShowController::Guard g (controller.modelLock());
        controller.workspace().forEach ([&] (Cue& c)
        {
            if (c.timecodeTrigger >= 0.0 && c.timecodeTrigger > prev && c.timecodeTrigger <= now) hits.push_back (c.id);
        });
    }
    for (auto& id : hits) controller.startCue (id);
}

// Nachlauf: Audio und Video mit Timecode-Auslöser laufen an der Stelle mit, die zur Timecode-Zeit gehört;
// nach einem Rücksprung werden Cues gestoppt, deren Auslöser noch nicht erreicht ist
void ShowControl::chaseTimecode (double now, bool stopRunning)
{
    struct Item { CueId id; double offset; };
    std::vector<Item> start;
    std::vector<CueId> stop;
    {
        ShowController::Guard g (controller.modelLock());
        std::set<CueId> running;
        for (auto& ri : controller.engine().running (controller.now())) running.insert (ri.cue);
        controller.workspace().forEach ([&] (Cue& c)
        {
            if (c.timecodeTrigger < 0.0 || (c.type != CueType::Audio && c.type != CueType::Video)) return;
            const bool due = timecodeChaseDue (c.timecodeTrigger, now);
            if (due && running.count (c.id) == 0 && c.armed) start.push_back ({ c.id, now - c.timecodeTrigger });
            else if (! due && stopRunning && running.count (c.id) != 0) stop.push_back (c.id);
        });
    }
    for (auto& id : stop) controller.stopCue (id);
    for (auto& it : start)
    {
        controller.loadCue (it.id, it.offset);
        controller.startCue (it.id);
    }
}

// Freewheel: bleibt der Timecode aus, läuft die Zeit mit der Uhr weiter
void ShowControl::timerCallback()
{
    if (overrides.timecode.load()) return;
    double prev, t;
    {
        std::lock_guard<std::mutex> g (lock);
        if (! settings.timecodeEnabled || ! settings.timecodeFreewheel || lastTimecode < 0.0 || lastTimecodeMs == 0) { freewheeling = false; return; }
        const auto nowMs = juce::Time::getMillisecondCounter();
        if (! freewheeling)
        {
            if (nowMs - lastTimecodeMs < 250) return; // Eingang läuft noch
            freewheeling = true;
            freewheelBase = lastTimecode;
            freewheelStartMs = lastTimecodeMs;
        }
        t = freewheelBase + (nowMs - freewheelStartMs) / 1000.0;
        prev = lastTimecode;
        lastTimecode = t;
    }
    ShowController::SourceScope src ("Timecode (Freewheel)");
    fireTimecodeRange (prev, t);
}

// ----------------------------------------------------------------- Script

void ShowControl::runScript (const std::string& code, const std::string& cueName)
{
    ShowController::SourceScope src ("Script");
    juce::JavascriptEngine js;
    js.maximumExecutionTime = juce::RelativeTime::seconds (2.0);
    auto* api = new juce::DynamicObject();
    auto cueId = [this] (const juce::var& n)
    {
        ShowController::Guard g (controller.modelLock());
        const Cue* c = controller.workspace().findByNumber (n.toString().toStdString());
        return c != nullptr ? c->id : CueId {};
    };
    api->setMethod ("go", [this] (const juce::var::NativeFunctionArgs&) { controller.go (controller.mainListId()); return juce::var(); });
    api->setMethod ("panic", [this] (const juce::var::NativeFunctionArgs&) { controller.panic(); return juce::var(); });
    api->setMethod ("stopAll", [this] (const juce::var::NativeFunctionArgs&) { controller.stopAll(); return juce::var(); });
    api->setMethod ("start", [this, cueId] (const juce::var::NativeFunctionArgs& a) { if (a.numArguments > 0) controller.startCue (cueId (a.arguments[0])); return juce::var(); });
    api->setMethod ("stop", [this, cueId] (const juce::var::NativeFunctionArgs& a) { if (a.numArguments > 0) controller.stopCue (cueId (a.arguments[0])); return juce::var(); });
    api->setMethod ("pause", [this, cueId] (const juce::var::NativeFunctionArgs& a) { if (a.numArguments > 0) controller.pauseOrResumeCue (cueId (a.arguments[0])); return juce::var(); });
    api->setMethod ("log", [this, cueName] (const juce::var::NativeFunctionArgs& a)
    {
        juce::String t;
        for (int i = 0; i < a.numArguments; ++i) t << a.arguments[i].toString() << " ";
        controller.log (T ("Script ") + u8 (cueName) + ": " + t.trim());
        return juce::var();
    });
    api->setMethod ("isRunning", [this, cueId] (const juce::var::NativeFunctionArgs& a)
    {
        if (a.numArguments == 0) return juce::var (false);
        ShowController::Guard g (controller.modelLock());
        const Cue* c = controller.workspace().find (cueId (a.arguments[0]));
        return juce::var (c != nullptr && controller.engine().isActive (*c));
    });
    api->setMethod ("osc", [this] (const juce::var::NativeFunctionArgs& a)
    {
        // avc.osc("Patchname", "/adresse 1 2")
        if (a.numArguments < 2) return juce::var();
        std::string id;
        {
            std::lock_guard<std::mutex> g (lock);
            for (auto& n : networkPatches)
                if (u8 (n.name) == a.arguments[0].toString()) id = n.id;
        }
        if (! id.empty()) sendNetwork (id, a.arguments[1].toString().toStdString());
        return juce::var();
    });
    api->setMethod ("setNetworkPatch", [this] (const juce::var::NativeFunctionArgs& a)
    {
        // avc.setNetworkPatch("Lichtpult", false) – Netzwerk-Ziel aus- oder einschalten
        if (a.numArguments < 2) return juce::var();
        const auto name = a.arguments[0].toString().toStdString();
        const bool on = (bool) a.arguments[1];
        juce::MessageManager::callAsync ([this, name, on] { controller.setNetworkPatchEnabled (name, on); });
        return juce::var();
    });
    js.registerNativeObject ("avc", api);
    const auto r = js.execute (u8 (code));
    if (r.failed())
        controller.log (T ("Script ") + u8 (cueName) + T (" fehlgeschlagen: ") + r.getErrorMessage());
}
} // namespace avc::app
