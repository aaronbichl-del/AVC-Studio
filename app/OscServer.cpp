// SPDX-License-Identifier: AGPL-3.0-or-later
#include <avc/Stability.h>
#include "OscServer.h"

#include "RemoteApi.h"
#include <avc/CueProperties.h>
#include "ShowController.h"

#include <cmath>

namespace avc::app
{
namespace
{
    juce::String u8 (const std::string& s) { return juce::String::fromUTF8 (s.c_str()); }
    constexpr juce::uint32 kClientTimeoutMs = 61000; // wie QLab
}

OscServer::OscServer (ShowController& c) : juce::Thread ("AVC OSC"), controller (c) {}

OscServer::~OscServer()
{
    *alive = false;
    listen (0);
}

bool OscServer::listen (int port)
{
    if (port == boundPort && (port == 0 || socket != nullptr)) return true;
    if (socket != nullptr) socket->shutdown();
    stopThread (2000);
    socket.reset();
    boundPort = 0;
    if (port <= 0) return true;
    auto s = std::make_unique<juce::DatagramSocket> (false);
    if (! s->bindToPort (port)) return false;
    socket = std::move (s);
    boundPort = port;
    startThread();
    return true;
}

bool OscServer::isLocalAddress (const juce::String& ip)
{
    if (ip.startsWith ("127.") || ip == "::1") return true;
    for (auto& a : juce::IPAddress::getAllAddresses()) if (a.toString() == ip) return true;
    return false;
}

void OscServer::run ()
{
    std::vector<std::uint8_t> buf (65536);
    while (! threadShouldExit())
    {
        if (socket == nullptr || socket->waitUntilReady (true, 100) <= 0) continue;
        juce::String ip;
        int port = 0;
        const int n = socket->read (buf.data(), (int) buf.size(), false, ip, port);
        if (n <= 0) continue;
        std::vector<OscMessage> msgs;
        if (! decodeOsc (buf.data(), (size_t) n, msgs)) continue;
        // Texte mit ungültigen Zeichen verwerfen (sie würden später beim JSON-Schreiben abbrechen)
        std::erase_if (msgs, [] (const OscMessage& m)
        {
            if (! isValidUtf8 (m.address)) return true;
            for (auto& a : m.args)
                if (a.type == OscArg::Type::String && ! isValidUtf8 (a.s)) return true;
            return false;
        });
        // Lebenszeichen des Hauptrechners sofort werten: eine beschäftigte Oberfläche darf keine Übernahme auslösen
        for (auto& m : msgs)
            if (m.address == "/avc/heartbeat" && ! (isSuspended && isSuspended (isLocalAddress (ip))))
                controller.backupHeartbeat();
        std::erase_if (msgs, [] (const OscMessage& m) { return m.address == "/avc/heartbeat"; });
        if (msgs.empty()) continue;
        auto token = alive;
        juce::MessageManager::callAsync ([this, token, msgs = std::move (msgs), ip, port]
        {
            if (! *token) return;
            for (auto& m : msgs)
            {
                // ein unerwarteter Fehler in einem Netzbefehl darf die Show nicht beenden
                try { handle (m, ip, port); }
                catch (const std::exception& e) { controller.log (juce::String ("OSC: Befehl verworfen – ") + e.what()); }
            }
        });
    }
}

void OscServer::send (const juce::String& ip, int port, const OscMessage& m)
{
    if (socket == nullptr || port <= 0) return;
    if (isSuspended && isSuspended (isLocalAddress (ip))) return;
    const auto bytes = encodeOsc (m);
    socket->write (ip, port, bytes.data(), (int) bytes.size());
}

void OscServer::reply (const juce::String& ip, int port, const std::string& address, const std::string& status, const std::string& dataJson)
{
    // QLab: /reply/<adresse> mit JSON {"workspace_id", "address", "status", "data"}
    std::string j = "{\"workspace_id\":" + nlohmann::json (remote::workspaceId (controller)).dump() + ",\"address\":" + nlohmann::json (address).dump()
                    + ",\"status\":\"" + status + "\"";
    if (! dataJson.empty()) j += ",\"data\":" + dataJson;
    j += "}";
    send (ip, port, { "/reply" + address, { OscArg::text (j) } });
}

OscServer::Client& OscServer::client (const juce::String& ip, int port)
{
    auto& c = clients[(ip + ":" + juce::String (port)).toStdString()];
    c.ip = ip;
    c.port = port;
    c.lastSeen = juce::Time::getMillisecondCounter();
    return c;
}

void OscServer::handle (const OscMessage& m, const juce::String& ip, int port)
{
    ShowController::SourceScope src ("OSC");
    const bool local = isLocalAddress (ip);
    if (isSuspended && isSuspended (local)) return;
    if (onIncoming) onIncoming ("OSC " + u8 (m.address) + " (" + ip + ")");
    auto& cl = client (ip, port);

    std::string addr = m.address;
    // QLab-Präfix /workspace/<id> ignorieren
    if (addr.rfind ("/workspace/", 0) == 0)
    {
        const auto rest = addr.find ('/', 11);
        addr = rest == std::string::npos ? "/" : addr.substr (rest);
    }
    std::vector<juce::String> parts;
    for (auto& p : juce::StringArray::fromTokens (u8 (addr), "/", "")) if (p.isNotEmpty()) parts.push_back (p);
    if (parts.empty()) return;

    const auto cmd = parts[0];
    std::string data, status = "ok";
    bool isQuery = false, known = true;

    if (cmd == "go") controller.go (controller.mainListId());
    else if (cmd == "stop" || cmd == "hardStop" || cmd == "hardstop") controller.stopAll();
    else if (cmd == "panic" || cmd == "panicInTime") controller.panic();
    else if (cmd == "pause") controller.pauseAll();
    else if (cmd == "resume") controller.resumeAll();
    else if (cmd == "reset") controller.stopAll();
    else if (cmd == "thump") { isQuery = true; data = "\"thump\""; }
    else if (cmd == "avc" && parts.size() >= 2 && parts[1] == "heartbeat") { controller.backupHeartbeat(); return; } // Lebenszeichen vom Hauptrechner
    else if (cmd == "version") { isQuery = true; data = nlohmann::json (std::string ("AVC Studio ") + JUCE_APPLICATION_VERSION_STRING).dump(); }
    else if (cmd == "workspaces")
    {
        isQuery = true;
        data = nlohmann::json::array ({ { { "uniqueID", remote::workspaceId (controller) }, { "displayName", remote::workspaceId (controller) }, { "hasPasscode", false } } }).dump();
    }
    else if (cmd == "connect" || cmd == "disconnect") isQuery = true;
    else if (cmd == "alwaysReply") cl.alwaysReply = m.args.empty() || m.args[0].asNumber() != 0.0;
    else if (cmd == "listen") { cl.listening = true; isQuery = true; }
    else if (cmd == "ignore") { cl.listening = false; isQuery = true; }
    else if (cmd == "cueLists") { isQuery = true; data = remote::cueListsJson (controller).dump(); }
    else if (cmd == "runningCues" || cmd == "runningOrPausedCues") { isQuery = true; data = remote::runningJson (controller).dump(); }
    else if (cmd == "playhead" || cmd == "playbackPosition")
    {
        const auto list = controller.mainListId();
        ShowController::Guard g (controller.modelLock());
        if (parts.size() >= 2)
        {
            if (parts[1] == "next") controller.engine().playheadNext (list);
            else if (parts[1] == "previous") controller.engine().playheadPrevious (list);
            else if (Cue* c = controller.workspace().findByNumber (parts[1].toStdString()))
                controller.engine().setPlayhead (controller.workspace().listOf (c)->id, c->id);
            else status = "error";
        }
        else if (! m.args.empty())
        {
            const auto id = remote::findCue (controller, m.args[0].asString());
            if (const Cue* c = controller.workspace().find (id)) controller.engine().setPlayhead (controller.workspace().listOf (c)->id, c->id);
            else status = "error";
        }
        else
        {
            isQuery = true;
            data = nlohmann::json (controller.engine().playhead (list)).dump();
        }
    }
    else if (cmd == "networkPatch" && parts.size() >= 2)
    {
        // /networkPatch/<Name>/enabled [0|1] – Netzwerk-Ziel schalten oder abfragen (AVC-Erweiterung)
        const auto key = parts[1].toStdString();
        if (parts.size() >= 3 && parts[2] == "enabled" && ! m.args.empty())
        {
            if (! controller.setNetworkPatchEnabled (key, m.args[0].asNumber() != 0.0)) status = "error";
        }
        else
        {
            isQuery = true;
            ShowController::Guard g (controller.modelLock());
            status = "error";
            for (auto& n : controller.workspace().settings.networkPatches)
                if (n.id == key || u8 (n.name).equalsIgnoreCase (parts[1])) { data = n.enabled ? "1" : "0"; status = "ok"; }
        }
    }
    else if (cmd == "select" && parts.size() >= 2) isQuery = false; // Auswahl ist Sache der Oberfläche
    else if ((cmd == "cue" || cmd == "cue_id") && parts.size() >= 2) isQuery = handleCue (parts, m, data, status);
    else if (cmd == "undo") { if (! controller.undo()) status = "error"; }
    else if (cmd == "redo") { if (! controller.redo()) status = "error"; }
    else if (cmd == "save") { juce::String err; if (! controller.save (err)) status = "error"; }
    else
    {
        // OSC-Auslöser je Cue: stimmt die Adresse mit dem Auslöser eines Cues überein, startet er
        std::vector<CueId> hits;
        {
            ShowController::Guard g (controller.modelLock());
            controller.workspace().forEach ([&] (Cue& c) { if (! c.oscTrigger.empty() && c.armed && c.oscTrigger == m.address) hits.push_back (c.id); });
        }
        for (auto& id : hits) controller.startCue (id);
        known = ! hits.empty();
    }

    if (! known)
    {
        controller.log (u8 ("OSC: unbekannter Befehl ") + u8 (m.address));
        status = "error";
    }
    if (isQuery || cl.alwaysReply || ! known)
        reply (ip, port, m.address, status, data);
    controller.sendChangeMessage();
}

bool OscServer::handleCue (const std::vector<juce::String>& parts, const OscMessage& m, std::string& data, std::string& status)
{
    const CueId id = remote::findCue (controller, parts[1].toStdString());
    if (id.empty())
    {
        controller.log (u8 ("OSC: Cue „") + parts[1] + u8 ("“ nicht gefunden"));
        status = "error";
        return true;
    }
    if (parts.size() < 3) { data = remote::cueJson (controller, id, false).dump(); return true; }
    const auto action = parts[2];
    // Befehle
    if (action == "start" || action == "go") { controller.startCue (id); return false; }
    if (action == "stop" || action == "hardStop" || action == "hardstop") { controller.stopCue (id); return false; }
    if (action == "pause" || action == "resume" || action == "togglePause") { controller.pauseOrResumeCue (id); return false; }
    // Slice-Sprung während der Wiedergabe (AVC-Erweiterung): /cue/<n>/sliceJump <Nr ab 1>, /nextSlice, /previousSlice
    if (action == "nextSlice") { controller.jumpToSlice (id, 1, true); return false; }
    if (action == "previousSlice") { controller.jumpToSlice (id, -1, true); return false; }
    if (action == "sliceJump" && ! m.args.empty()) { controller.jumpToSlice (id, (int) m.args[0].asNumber() - 1, false); return false; }
    if (action == "panic") { controller.panicCue (id); return false; }
    if (action == "reset") { controller.stopCue (id); return false; }
    if (action == "load" || action == "loadAt")
    {
        controller.loadCue (id, m.args.empty() ? 0.0 : m.args[0].asNumber());
        return false;
    }
    if (action == "preview" || action == "audition") { controller.audition (id); return false; }

    // Zahlen-Eigenschaften nach QLab (Pegel, Geometrie, Deckkraft): /cue/<n>/sliderLevel/0 [dB],
    // /cue/<n>/translationX [px] …; mit /+ bzw. /- am Ende relativ ändern (für Drehregler)
    {
        std::vector<std::string> path;
        for (size_t i = 2; i < parts.size(); ++i) path.push_back (parts[i].toStdString());
        int sign = 0;
        if (path.size() >= 2 && (path.back() == "+" || path.back() == "-"))
        {
            sign = path.back() == "+" ? 1 : -1;
            path.pop_back();
        }
        std::optional<double> current;
        {
            ShowController::Guard g (controller.modelLock());
            if (const Cue* c = controller.workspace().find (id)) current = getCueProperty (*c, path);
        }
        if (current)
        {
            if (m.args.empty() && sign == 0)
            {
                data = std::isinf (*current) ? "\"-inf\"" : nlohmann::json (*current).dump();
                return true;
            }
            if (m.args.empty()) { status = "error"; return true; }
            double value = m.args[0].asNumber();
            if (sign != 0)
            {
                const bool level = path[0] == "sliderLevel" || path[0] == "level";
                value = (std::isinf (*current) && level ? -60.0 : *current) + sign * value;
            }
            bool ok = false;
            static const char dialMerge = 0; // schnelle Folgen (Drehregler) ergeben einen Rückgängig-Schritt
            controller.edit (u8 ("OSC: ") + parts[2], [&] (Workspace& w)
            {
                if (Cue* c = w.find (id)) ok = setCueProperty (*c, path, value);
            }, &dialMerge);
            if (! ok) status = "error";
            return false;
        }
    }

    // Eigenschaften: ohne Argument abfragen, mit Argument setzen
    const auto prop = action.toStdString();
    if (m.args.empty())
    {
        const auto j = remote::cueJson (controller, id, prop == "children" || prop == "cues");
        if (prop == "children" || prop == "cues") data = j.value ("cues", nlohmann::json::array()).dump();
        else if (prop == "valuesForKeys") data = j.dump();
        else if (j.contains (prop)) data = j[prop].dump();
        else if (prop == "displayName") data = j["name"].dump();
        else status = "error";
        return true;
    }
    if (controller.showMode) { status = "denied"; return true; }
    const auto& a = m.args[0];
    bool ok = true;
    controller.edit (u8 ("OSC: ") + u8 (prop), [&] (Workspace& w)
    {
        Cue* c = w.find (id);
        if (c == nullptr) { ok = false; return; }
        if (prop == "name") c->name = a.asString();
        else if (prop == "number") { if (! w.isNumberUsed (a.asString())) c->number = a.asString(); else ok = false; }
        else if (prop == "notes") c->notes = a.asString();
        else if (prop == "armed") c->armed = a.asNumber() != 0.0;
        else if (prop == "flagged") c->flagged = a.asNumber() != 0.0;
        else if (prop == "preWait") c->preWait = std::max (0.0, a.asNumber());
        else if (prop == "postWait") c->postWait = std::max (0.0, a.asNumber());
        else ok = false;
    });
    if (! ok) status = "error";
    return false;
}

void OscServer::tick ()
{
    const auto nowMs = juce::Time::getMillisecondCounter();
    for (auto it = clients.begin(); it != clients.end();)
        it = nowMs - it->second.lastSeen > kClientTimeoutMs ? clients.erase (it) : std::next (it);
    bool anyListening = false;
    for (auto& [k, c] : clients) anyListening = anyListening || c.listening;
    if (! anyListening) return;

    // Laufende Cues und Playheads vergleichen
    std::set<std::string> running;
    std::map<std::string, std::string> playheads;
    {
        ShowController::Guard g (controller.modelLock());
        for (auto& ri : controller.engine().running (controller.now())) running.insert (ri.cue);
        for (auto& l : controller.workspace().lists) playheads[l->id] = controller.engine().playhead (l->id);
    }
    const auto ws = remote::workspaceId (controller);
    std::vector<OscMessage> updates;
    for (auto& id : running) if (lastRunning.count (id) == 0) updates.push_back ({ "/update/workspace/" + ws + "/cue_id/" + id, {} });
    for (auto& id : lastRunning) if (running.count (id) == 0) updates.push_back ({ "/update/workspace/" + ws + "/cue_id/" + id, {} });
    for (auto& [list, ph] : playheads)
        if (lastPlayheads[list] != ph)
            updates.push_back ({ "/update/workspace/" + ws + "/cueList/" + list + "/playbackPosition", { OscArg::text (ph) } });
    lastRunning = std::move (running);
    lastPlayheads = std::move (playheads);
    for (auto& [k, c] : clients)
        if (c.listening)
            for (auto& u : updates) send (c.ip, c.port, u);
}
} // namespace avc::app
