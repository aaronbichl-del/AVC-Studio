// SPDX-License-Identifier: AGPL-3.0-or-later
#include "BrowserSource.h"

namespace avc::media
{
// ---------------------------------------------------------------- WebSocket (nur Client, nur was CDP braucht)
class BrowserPage::WebSocket
{
public:
    bool connect (int port, const juce::String& path)
    {
        if (! sock.connect ("127.0.0.1", port, 3000)) return false;
        juce::Random r;
        juce::MemoryBlock key (16);
        for (size_t i = 0; i < 16; ++i) static_cast<std::uint8_t*> (key.getData())[i] = (std::uint8_t) r.nextInt (256);
        const juce::String req = "GET " + path + " HTTP/1.1\r\nHost: 127.0.0.1:" + juce::String (port)
                               + "\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: "
                               + juce::Base64::toBase64 (key.getData(), key.getSize()) + "\r\nSec-WebSocket-Version: 13\r\n\r\n";
        if (sock.write (req.toRawUTF8(), (int) req.getNumBytesAsUTF8()) < 0) return false;
        juce::String head;
        char c;
        while (! head.endsWith ("\r\n\r\n"))
        {
            if (sock.waitUntilReady (true, 3000) != 1 || sock.read (&c, 1, true) != 1) return false;
            head += c;
        }
        return head.startsWith ("HTTP/1.1 101");
    }

    bool sendText (const juce::String& text) { return sendFrame (0x1, text.toRawUTF8(), text.getNumBytesAsUTF8()); }

    // nächste vollständige Textnachricht; leer bei Zeitablauf, false bei Verbindungsende
    bool receive (juce::String& out, int timeoutMs)
    {
        out.clear();
        std::vector<char> msg;
        for (;;)
        {
            if (sock.waitUntilReady (true, timeoutMs) != 1) return true; // Zeitablauf: weiter offen
            std::uint8_t h[2];
            if (! readAll (h, 2)) return false;
            const int op = h[0] & 0x0F;
            const bool fin = (h[0] & 0x80) != 0;
            std::uint64_t len = h[1] & 0x7F;
            if (len == 126) { std::uint8_t b[2]; if (! readAll (b, 2)) return false; len = (std::uint64_t) b[0] << 8 | b[1]; }
            else if (len == 127) { std::uint8_t b[8]; if (! readAll (b, 8)) return false; len = 0; for (auto v : b) len = len << 8 | v; }
            std::uint8_t mask[4] = {};
            if (h[1] & 0x80) if (! readAll (mask, 4)) return false;
            if (len > (std::uint64_t) 256 * 1024 * 1024) return false; // unplausibel
            std::vector<char> payload ((size_t) len);
            if (len > 0 && ! readAll (payload.data(), (int) len)) return false;
            if (h[1] & 0x80) for (size_t i = 0; i < payload.size(); ++i) payload[i] ^= (char) mask[i % 4];
            if (op == 0x8) return false;                                       // Ende
            if (op == 0x9) { sendFrame (0xA, payload.data(), payload.size()); continue; } // Ping → Pong
            if (op == 0xA) continue;
            msg.insert (msg.end(), payload.begin(), payload.end());
            if (fin)
            {
                out = juce::String::fromUTF8 (msg.data(), (int) msg.size());
                return true;
            }
            timeoutMs = 5000; // Rest der Nachricht folgt gleich
        }
    }

private:
    bool readAll (void* dst, int n)
    {
        auto* p = static_cast<char*> (dst);
        while (n > 0)
        {
            if (sock.waitUntilReady (true, 5000) != 1) return false;
            const int r = sock.read (p, n, false);
            if (r <= 0) return false;
            p += r;
            n -= r;
        }
        return true;
    }
    bool sendFrame (int op, const void* data, size_t n)
    {
        std::vector<std::uint8_t> f;
        f.push_back ((std::uint8_t) (0x80 | op));
        if (n < 126) f.push_back ((std::uint8_t) (0x80 | n));
        else if (n < 65536) { f.push_back (0x80 | 126); f.push_back ((std::uint8_t) (n >> 8)); f.push_back ((std::uint8_t) n); }
        else { f.push_back (0x80 | 127); for (int i = 7; i >= 0; --i) f.push_back ((std::uint8_t) ((std::uint64_t) n >> (8 * i))); }
        const std::uint8_t mask[4] = { 0x12, 0x34, 0x56, 0x78 }; // Clients müssen maskieren
        f.insert (f.end(), mask, mask + 4);
        for (size_t i = 0; i < n; ++i) f.push_back (static_cast<const std::uint8_t*> (data)[i] ^ mask[i % 4]);
        return sock.write (f.data(), (int) f.size()) == (int) f.size();
    }
    juce::StreamingSocket sock;
};

// ---------------------------------------------------------------- Browser

juce::File BrowserPage::findBrowser ()
{
    juce::StringArray paths;
#if JUCE_WINDOWS
    for (auto var : { "ProgramFiles(x86)", "ProgramFiles", "LOCALAPPDATA" })
    {
        const auto base = juce::SystemStats::getEnvironmentVariable (var, {});
        if (base.isEmpty()) continue;
        paths.add (base + "\\Microsoft\\Edge\\Application\\msedge.exe");
        paths.add (base + "\\Google\\Chrome\\Application\\chrome.exe");
    }
#elif JUCE_MAC
    paths.add ("/Applications/Microsoft Edge.app/Contents/MacOS/Microsoft Edge");
    paths.add ("/Applications/Google Chrome.app/Contents/MacOS/Google Chrome");
#else
    for (auto name : { "/usr/bin/microsoft-edge", "/usr/bin/google-chrome", "/usr/bin/chromium", "/usr/bin/chromium-browser" }) paths.add (name);
#endif
    for (auto& p : paths)
        if (juce::File (p).existsAsFile()) return juce::File (p);
    return {};
}

BrowserPage::BrowserPage (const std::string& url, int w, int h) : width (std::max (16, w)), height (std::max (16, h))
{
    if (! start (url) && error.empty()) error = "Webseite konnte nicht geladen werden";
}

BrowserPage::~BrowserPage()
{
    ws.reset();
    // Browser ordentlich beenden (beendet auch alle Unterprozesse); nur den Startprozess abzuschießen
    // ließe Chrome/Edge weiterlaufen und das Profil gesperrt
    if (devtoolsPort > 0 && process.isRunning())
    {
        WebSocket browser;
        if (browser.connect (devtoolsPort, browserPath))
            browser.sendText ("{\"id\":1,\"method\":\"Browser.close\",\"params\":{}}");
        process.waitForProcessToFinish (3000);
    }
    process.kill();
    // Profil löschen; gesperrte Dateien (Windows) brauchen einen Moment
    for (int i = 0; i < 20 && profile.exists(); ++i)
        if (! profile.deleteRecursively()) juce::Thread::sleep (100);
}

// Profile früherer Abstürze aufräumen (älter als ein Tag)
static void removeStaleProfiles ()
{
    const auto temp = juce::File::getSpecialLocation (juce::File::tempDirectory);
    const auto cutoff = juce::Time::getCurrentTime() - juce::RelativeTime::days (1);
    for (auto& dir : temp.findChildFiles (juce::File::findDirectories, false, "avc-web-*"))
        if (dir.getLastModificationTime() < cutoff)
            dir.deleteRecursively();
}

bool BrowserPage::start (const std::string& url)
{
    removeStaleProfiles();
    const auto browser = findBrowser();
    if (browser == juce::File())
    {
        error = "Kein Browser gefunden (Microsoft Edge oder Google Chrome wird benötigt)";
        return false;
    }
    profile = juce::File::getSpecialLocation (juce::File::tempDirectory)
                  .getChildFile ("avc-web-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()));
    profile.createDirectory();
    juce::StringArray args { browser.getFullPathName(), "--headless=new", "--remote-debugging-port=0",
                             "--user-data-dir=" + profile.getFullPathName(), "--no-first-run", "--no-default-browser-check",
                             "--hide-scrollbars", "--autoplay-policy=no-user-gesture-required", "--force-device-scale-factor=1",
                             "--window-size=" + juce::String (width) + "," + juce::String (height),
                             "about:blank" };
    if (! process.start (args, 0))
    {
        error = "Browser ließ sich nicht starten: " + browser.getFullPathName().toStdString();
        return false;
    }
    // Der Browser schreibt Port und Pfad der DevTools-Schnittstelle in sein Profil
    const auto portFile = profile.getChildFile ("DevToolsActivePort");
    // erster Start eines frischen Profils kann (Edge unter Windows) deutlich länger dauern
    juce::StringArray lines;
    for (int i = 0; i < 600; ++i)
    {
        lines.clear();
        if (portFile.existsAsFile()) lines.addLines (portFile.loadFileAsString());
        if (lines.size() >= 2 && lines[0].trim().getIntValue() > 0) break; // vollständig geschrieben
        juce::Thread::sleep (50);
    }
    if (lines.size() < 2)
    {
        error = "Browser antwortet nicht (DevTools)";
        return false;
    }
    devtoolsPort = lines[0].trim().getIntValue();
    browserPath = lines[1].trim();
    ws = std::make_unique<WebSocket>();
    if (! ws->connect (devtoolsPort, browserPath))
    {
        error = "Keine Verbindung zum Browser";
        return false;
    }
    // Seite anlegen und an diese Verbindung hängen (flaches Protokoll mit sessionId)
    // die beim Start geöffnete Seite verwenden (neu angelegte Seiten zeichnet der kopflose Browser nicht immer)
    juce::String targetId;
    for (int attempt = 0; attempt < 100 && targetId.isEmpty(); ++attempt)
    {
        const auto targets = waitFor (send ("Target.getTargets", new juce::DynamicObject(), false), 3000)["targetInfos"];
        if (auto* arr = targets.getArray())
            for (auto& t : *arr)
                if (t["type"].toString() == "page") { targetId = t["targetId"].toString(); break; }
        if (targetId.isEmpty()) juce::Thread::sleep (100);
    }
    if (targetId.isEmpty())
    {
        error = "Browser-Seite ließ sich nicht öffnen";
        return false;
    }
    // direkt mit der Seite verbinden (bleibt über Navigationen hinweg bestehen)
    ws = std::make_unique<WebSocket>();
    if (! ws->connect (lines[0].trim().getIntValue(), "/devtools/page/" + targetId))
    {
        error = "Keine Verbindung zur Browser-Seite";
        return false;
    }
    auto* color = new juce::DynamicObject();
    color->setProperty ("r", 0); color->setProperty ("g", 0); color->setProperty ("b", 0); color->setProperty ("a", 0);
    auto* bg = new juce::DynamicObject();
    bg->setProperty ("color", juce::var (color));
    waitFor (send ("Emulation.setDefaultBackgroundColorOverride", bg, true), 3000); // durchsichtiger Hintergrund
    auto* m = new juce::DynamicObject();
    m->setProperty ("width", width); m->setProperty ("height", height); m->setProperty ("deviceScaleFactor", 1); m->setProperty ("mobile", false);
    waitFor (send ("Emulation.setDeviceMetricsOverride", m, true), 3000);
    waitFor (send ("Page.enable", new juce::DynamicObject(), true), 3000);
    auto* nav = new juce::DynamicObject();
    nav->setProperty ("url", juce::String::fromUTF8 (url.c_str()));
    const auto navResult = waitFor (send ("Page.navigate", nav, true), 15000);
    // ERR_ABORTED meldet Chrome auch, wenn eine laufende Navigation ersetzt wird – kein echter Fehler
    if (navResult["errorText"].toString().isNotEmpty() && navResult["errorText"].toString() != "net::ERR_ABORTED")
    {
        error = "Seite nicht erreichbar: " + navResult["errorText"].toString().toStdString();
        return false;
    }
    // bis die Seite geladen ist – vorher lehnt Chrome Screencast und Bildschirmfotos ab
    for (const auto until = juce::Time::getMillisecondCounter() + 10000; juce::Time::getMillisecondCounter() < until;)
    {
        juce::String text;
        if (! ws->receive (text, 100)) break;
        if (text.isNotEmpty() && juce::JSON::parse (text)["method"].toString() == "Page.loadEventFired") break;
    }
    // Seite in den Vordergrund (sonst liefert der kopflose Browser keine Bilder)
    waitFor (send ("Page.bringToFront", new juce::DynamicObject(), true), 3000);
    auto* sc = new juce::DynamicObject();
    sc->setProperty ("format", "png");
    sc->setProperty ("maxWidth", width); sc->setProperty ("maxHeight", height); sc->setProperty ("everyNthFrame", 1);
    const auto started = waitFor (send ("Page.startScreencast", sc, true), 3000, true);
    // manche kopflosen Browser bieten kein Screencast: dann einzelne Bildschirmfotos abholen
    screencast = ! started.isVoid() && started.getDynamicObject() != nullptr && ! lastWasError;
    return true;
}

int BrowserPage::send (const juce::String& method, const juce::var& params, bool inSession)
{
    auto* o = new juce::DynamicObject();
    const int id = nextId++;
    o->setProperty ("id", id);
    o->setProperty ("method", method);
    o->setProperty ("params", params);
    juce::ignoreUnused (inSession); // Verbindung gehört direkt zur Seite
    if (ws != nullptr) ws->sendText (juce::JSON::toString (juce::var (o), true));
    return id;
}

juce::var BrowserPage::waitFor (int id, int timeoutMs, bool)
{
    lastWasError = false;
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    while (ws != nullptr && juce::Time::getMillisecondCounter() < until)
    {
        juce::String text;
        if (! ws->receive (text, 200)) { error = "Verbindung zum Browser verloren"; return {}; }
        if (text.isEmpty()) continue;
        const auto msg = juce::JSON::parse (text);
        if (juce::SystemStats::getEnvironmentVariable ("AVC_CDP_DEBUG", {}).isNotEmpty()) fprintf (stderr, "CDP <- %s\n", text.substring (0, 300).toRawUTF8());
        if ((int) msg["id"] == id)
        {
            lastWasError = msg.hasProperty ("error");
            return msg["result"];
        }
        handle (msg, nullptr);
    }
    return {};
}

bool BrowserPage::handle (const juce::var& msg, std::vector<std::uint8_t>* png)
{
    if (msg["method"].toString() != "Page.screencastFrame") return false;
    const auto& params = msg["params"];
    auto* ack = new juce::DynamicObject();
    ack->setProperty ("sessionId", params["sessionId"]); // Bestätigung, sonst kommen keine weiteren Bilder
    send ("Page.screencastFrameAck", ack, true);
    if (png == nullptr) return false;
    juce::MemoryOutputStream out;
    if (! juce::Base64::convertFromBase64 (out, params["data"].toString())) return false;
    png->assign (static_cast<const std::uint8_t*> (out.getData()), static_cast<const std::uint8_t*> (out.getData()) + out.getDataSize());
    return true;
}

bool BrowserPage::nextPng (std::vector<std::uint8_t>& png, int timeoutMs)
{
    if (ws == nullptr) return false;
    // Screencast schickt Bilder nur bei Änderungen – und manche kopflosen Browser gar keine:
    // kommt binnen 1,5 s nichts, auf Bildschirmfotos umstellen
    if (screencast && ! gotScreencastFrame)
    {
        const auto until = juce::Time::getMillisecondCounter() + 1500;
        while (juce::Time::getMillisecondCounter() < until)
        {
            juce::String text;
            if (! ws->receive (text, 100)) { error = "Verbindung zum Browser verloren"; ws.reset(); return false; }
            if (text.isNotEmpty() && handle (juce::JSON::parse (text), &png)) { gotScreencastFrame = true; return true; }
        }
        screencast = false;
        send ("Page.stopScreencast", new juce::DynamicObject(), true);
    }
    if (! screencast)
    {
        // Bildschirmfoto der Seite (mit Alpha), höchstens 30 je Sekunde
        const double now = juce::Time::getMillisecondCounterHiRes();
        if (now < nextShotAt) juce::Thread::sleep ((int) (nextShotAt - now));
        nextShotAt = std::max (nextShotAt + 1000.0 / 30.0, juce::Time::getMillisecondCounterHiRes());
        auto* p = new juce::DynamicObject();
        p->setProperty ("format", "png");
        p->setProperty ("fromSurface", true);
        const auto r = waitFor (send ("Page.captureScreenshot", p, true), timeoutMs);
        if (r["data"].toString().isEmpty()) return false;
        juce::MemoryOutputStream out;
        if (! juce::Base64::convertFromBase64 (out, r["data"].toString())) return false;
        png.assign (static_cast<const std::uint8_t*> (out.getData()), static_cast<const std::uint8_t*> (out.getData()) + out.getDataSize());
        return true;
    }
    const auto until = juce::Time::getMillisecondCounter() + (juce::uint32) timeoutMs;
    while (juce::Time::getMillisecondCounter() < until)
    {
        juce::String text;
        if (! ws->receive (text, 100)) { error = "Verbindung zum Browser verloren"; ws.reset(); return false; }
        if (text.isNotEmpty() && handle (juce::JSON::parse (text), &png)) return true;
    }
    return false;
}
} // namespace avc::media
