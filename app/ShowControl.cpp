// SPDX-License-Identifier: AGPL-3.0-or-later
#include "ShowControl.h"

#include "ShowController.h"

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
bool parseOscMessage (const juce::String& text, juce::OSCMessage& out, juce::String& error)
{
    // Wörter trennen, Anführungszeichen zusammenhalten
    juce::StringArray tokens;
    tokens.addTokens (text.trim(), " \t", "\"");
    tokens.removeEmptyStrings();
    if (tokens.isEmpty() || ! tokens[0].startsWithChar ('/'))
    {
        error = T ("Die Nachricht muss mit einer OSC-Adresse beginnen (z. B. /cue/1/start).");
        return false;
    }
    try
    {
        juce::OSCMessage m { juce::OSCAddressPattern (tokens[0]) };
        for (int i = 1; i < tokens.size(); ++i)
        {
            auto t = tokens[i];
            if (t.startsWithChar ('"'))
                m.addString (t.unquoted());
            else if (t.containsOnly ("+-0123456789") && t.containsAnyOf ("0123456789"))
                m.addInt32 (t.getIntValue());
            else if (t.containsOnly ("+-0123456789.eE") && t.containsAnyOf ("0123456789"))
                m.addFloat32 (t.getFloatValue());
            else
                m.addString (t);
        }
        out = m;
        return true;
    }
    catch (const juce::OSCFormatError& e)
    {
        error = T ("Ungültige OSC-Adresse: ") + e.description;
        return false;
    }
}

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

    std::mutex lock;
    std::map<InstanceId, Gen> gens;

private:
    ShowControl& owner;
};

// ===================================================================== Steuerung

ShowControl::ShowControl (ShowController& c, const media::EngineClock& clk) : controller (c), clock (clk)
{
    oscIn.addListener (this);
    tcThread = std::make_unique<TimecodeThread> (*this);
}

ShowControl::~ShowControl()
{
    tcThread.reset();
    oscIn.removeListener (this);
    oscIn.disconnect();
    for (auto& in : midiInputs) in->stop();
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

void ShowControl::configure (const WorkspaceSettings& ws)
{
    const auto& s = ws.control;
    // OSC-Empfang
    if (! s.oscEnabled) { oscIn.disconnect(); oscPort = 0; }
    else if (s.oscPort != oscPort)
    {
        oscIn.disconnect();
        if (oscIn.connect (s.oscPort)) oscPort = s.oscPort;
        else
        {
            oscPort = 0;
            controller.log (T ("OSC-Port ") + juce::String (s.oscPort) + T (" ist belegt – OSC-Empfang aus."));
        }
    }

    // Netzwerk-Ziele
    {
        std::lock_guard<std::mutex> g (lock);
        networkPatches = ws.networkPatches;
        senders.clear();
        for (auto& n : networkPatches)
        {
            auto snd = std::make_unique<juce::OSCSender>();
            if (snd->connect (u8 (n.host), n.port)) senders[n.id] = std::move (snd);
        }
        settings = s;
    }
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
            if (p->osc)
            {
                juce::OSCMessage m { juce::OSCAddressPattern ("/x") };
                juce::String err;
                if (! showcontrol::parseOscMessage (u8 (c.network.message), m, err)) return err.toStdString();
            }
            return {};
        }
        case CueType::Midi:
        case CueType::Timecode:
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

void ShowControl::sendMidi (const juce::MidiMessage& m)
{
    std::lock_guard<std::mutex> g (lock);
    if (midiOut != nullptr)
        midiOut->sendMessageNow (m);
}

void ShowControl::fire (const Cue& c, double)
{
    switch (c.type)
    {
        case CueType::Network:
        {
            std::lock_guard<std::mutex> g (lock);
            const NetworkPatch* p = nullptr;
            for (auto& n : networkPatches) if (n.id == c.network.patch) p = &n;
            if (p == nullptr) return;
            if (p->osc)
            {
                juce::OSCMessage m { juce::OSCAddressPattern ("/x") };
                juce::String err;
                auto it = senders.find (p->id);
                if (it != senders.end() && showcontrol::parseOscMessage (u8 (c.network.message), m, err))
                    it->second->send (m);
            }
            else
            {
                juce::DatagramSocket sock;
                const auto text = u8 (c.network.message).toStdString();
                sock.write (u8 (p->host), p->port, text.data(), (int) text.size());
            }
            break;
        }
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

juce::String ShowControl::receivedTimecode () const
{
    std::lock_guard<std::mutex> g (lock);
    return lastTimecode < 0.0 ? juce::String ("--:--:--:--") : Timecode::fromSeconds (lastTimecode, mtcFormat).toString();
}

void ShowControl::oscBundleReceived (const juce::OSCBundle& b)
{
    for (auto& e : b)
    {
        if (e.isMessage()) oscMessageReceived (e.getMessage());
        else if (e.isBundle()) oscBundleReceived (e.getBundle());
    }
}

void ShowControl::oscMessageReceived (const juce::OSCMessage& m)
{
    auto addr = m.getAddressPattern().toString();
    noteIncoming ("OSC " + addr);
    // QLab-Präfix /workspace/<id> ignorieren
    if (addr.startsWith ("/workspace/"))
        addr = addr.fromFirstOccurrenceOf ("/workspace/", false, false).fromFirstOccurrenceOf ("/", true, false);
    juce::StringArray parts;
    parts.addTokens (addr, "/", "");
    parts.removeEmptyStrings();
    if (parts.isEmpty()) return;

    auto cueByNumber = [this] (const juce::String& n)
    {
        ShowController::Guard g (controller.modelLock());
        const Cue* c = controller.workspace().findByNumber (n.toStdString());
        return c != nullptr ? c->id : CueId {};
    };
    const auto cmd = parts[0].toLowerCase();
    if (cmd == "go") controller.go (controller.mainListId());
    else if (cmd == "stop" || cmd == "hardstop") controller.stopAll();
    else if (cmd == "panic") controller.panic();
    else if (cmd == "pause") controller.pauseAll();
    else if (cmd == "resume") controller.resumeAll();
    else if (cmd == "reset") { controller.stopAll(); }
    else if (cmd == "playhead" && parts.size() >= 2)
    {
        ShowController::Guard g (controller.modelLock());
        const auto list = controller.mainListId();
        if (parts[1] == "next") controller.engine().playheadNext (list);
        else if (parts[1] == "previous") controller.engine().playheadPrevious (list);
        else if (Cue* c = controller.workspace().findByNumber (parts[1].toStdString()))
            controller.engine().setPlayhead (controller.workspace().listOf (c)->id, c->id);
    }
    else if (cmd == "cue" && parts.size() >= 3)
    {
        const CueId id = cueByNumber (parts[1]);
        if (id.empty()) { controller.log (T ("OSC: Cue „") + parts[1] + T ("“ nicht gefunden")); return; }
        const auto action = parts[2].toLowerCase();
        if (action == "start" || action == "go") controller.startCue (id);
        else if (action == "stop" || action == "hardstop") controller.stopCue (id);
        else if (action == "pause") controller.pauseOrResumeCue (id);
        else if (action == "resume") controller.pauseOrResumeCue (id);
        else if (action == "load") controller.loadCue (id, m.size() > 0 && m[0].isFloat32() ? m[0].getFloat32() : m.size() > 0 && m[0].isInt32() ? (double) m[0].getInt32() : 0.0);
        else if (action == "panic") controller.panicCue (id);
    }
}

void ShowControl::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& m)
{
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
    noteIncoming ("MIDI " + m.getDescription());
    int hours, minutes, seconds, frames;
    juce::MidiMessage::SmpteTimecodeType type;
    if (m.isFullFrame())
    {
        m.getFullFrameParameters (hours, minutes, seconds, frames, type);
        const auto f = type == juce::MidiMessage::fps24 ? TimecodeFormat::Fps24 : type == juce::MidiMessage::fps25 ? TimecodeFormat::Fps25
                     : type == juce::MidiMessage::fps30drop ? TimecodeFormat::Fps2997Drop : TimecodeFormat::Fps30;
        { std::lock_guard<std::mutex> g (lock); mtcFormat = f; lastTimecode = -1.0; } // Sprung: keine Auslöser dazwischen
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
    { std::lock_guard<std::mutex> g (lock); mtcFormat = (TimecodeFormat) ltcFormat.load(); }
    juce::MessageManager::callAsync ([this, seconds] { handleTimecode (seconds); });
}

void ShowControl::handleTimecode (double seconds)
{
    double prev;
    {
        std::lock_guard<std::mutex> g (lock);
        if (! settings.timecodeEnabled) { lastTimecode = seconds; return; }
        prev = lastTimecode;
        lastTimecode = seconds;
    }
    if (prev < 0.0 || seconds < prev || seconds - prev > 2.0)
        return; // Sprung oder Start: nur Zeit merken
    std::vector<CueId> hits;
    {
        ShowController::Guard g (controller.modelLock());
        controller.workspace().forEach ([&] (Cue& c)
        {
            if (c.timecodeTrigger >= 0.0 && c.timecodeTrigger > prev && c.timecodeTrigger <= seconds) hits.push_back (c.id);
        });
    }
    for (auto& id : hits) controller.startCue (id);
}

// ----------------------------------------------------------------- Script

void ShowControl::runScript (const std::string& code, const std::string& cueName)
{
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
        std::lock_guard<std::mutex> g (lock);
        for (auto& n : networkPatches)
            if (u8 (n.name) == a.arguments[0].toString())
                if (auto it = senders.find (n.id); it != senders.end())
                {
                    juce::OSCMessage m { juce::OSCAddressPattern ("/x") };
                    juce::String err;
                    if (showcontrol::parseOscMessage (a.arguments[1].toString(), m, err)) it->second->send (m);
                }
        return juce::var();
    });
    js.registerNativeObject ("avc", api);
    const auto r = js.execute (u8 (code));
    if (r.failed())
        controller.log (T ("Script ") + u8 (cueName) + T (" fehlgeschlagen: ") + r.getErrorMessage());
}
} // namespace avc::app
