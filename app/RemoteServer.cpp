// SPDX-License-Identifier: AGPL-3.0-or-later
#include "RemoteServer.h"

#include "RemoteApi.h"
#include "ShowController.h"

namespace avc::app
{
namespace
{
// Die Seite der Fernbedienung: Dunkelgrau mit Orange wie die App, GO groß, Standby, Cue-Liste, laufende Cues
const char* const kPage = R"HTML(<!DOCTYPE html>
<html lang="de"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<title>AVC Studio – Fernbedienung</title>
<style>
:root{--bg:#121212;--panel:#1b1b1c;--light:#242426;--line:#2f2f32;--text:#ededed;--dim:#9c9c9f;--accent:#ff8a1f;--go:#ff8a1f;--panic:#d22c2c;--run:#ffb35c;--pause:#60a5fa}
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
body{margin:0;background:var(--bg);color:var(--text);font:15px system-ui,-apple-system,Segoe UI,sans-serif;display:flex;flex-direction:column;height:100vh}
header{display:grid;grid-template-columns:1fr 1fr;gap:10px;padding:12px}
button{border:0;border-radius:12px;color:var(--text);background:var(--light);font:600 16px system-ui,sans-serif;padding:14px;cursor:pointer}
button:active{filter:brightness(1.25)}
#go{grid-column:1/3;background:linear-gradient(#ff9a3a,#d9620b);color:#fff;font-size:42px;padding:22px;letter-spacing:2px}
#panic{background:var(--panic)}
.row{display:grid;grid-template-columns:repeat(4,1fr);gap:10px;padding:0 12px}
#standby{margin:12px;padding:14px;background:var(--panel);border:1px solid var(--line);border-radius:12px}
#standby small{color:var(--dim);letter-spacing:1px;font-size:11px}
#standby b{display:block;font-size:22px;margin-top:4px}
#standby p{margin:6px 0 0;color:#facc15}
#running{padding:0 12px;display:flex;flex-direction:column;gap:6px}
.run{background:var(--panel);border-radius:10px;padding:8px 12px;display:flex;justify-content:space-between;border-left:4px solid var(--run)}
.run.paused{border-color:var(--pause)}
#list{flex:1;overflow:auto;margin:12px;background:var(--panel);border:1px solid var(--line);border-radius:12px}
.cue{display:flex;gap:12px;padding:12px;border-bottom:1px solid var(--line);align-items:center}
.cue .n{width:52px;color:var(--dim);font-family:ui-monospace,monospace}
.cue.standby{background:rgba(255,138,31,.15)}
.cue.running .n{color:var(--run)}
.cue .t{margin-left:auto;color:var(--dim);font-size:12px}
#status{color:var(--dim);font-size:12px;text-align:center;padding:6px}
</style></head><body>
<header><button id="go">GO</button><button id="panic">PANIK</button><button id="stop">Alles stoppen</button></header>
<div class="row"><button id="previous">▲</button><button id="next">▼</button><button id="pause">Pause</button><button id="resume">Weiter</button></div>
<div id="standby"><small>STANDBY</small><b id="sb">–</b><p id="notes"></p></div>
<div id="running"></div>
<div id="list"></div>
<div id="status">Verbinde …</div>
<script>
let pin='';try{pin=sessionStorage.getItem('avcpin')||''}catch(e){}
const $=id=>document.getElementById(id);
async function call(path,method){
  const r=await fetch(path,{method:method||'GET',headers:{'X-AVC-PIN':pin},cache:'no-store'});
  if(r.status===401){pin=prompt('Kennwort der Fernbedienung')||'';try{sessionStorage.setItem('avcpin',pin)}catch(e){};throw new Error('pin')}
  if(!r.ok)throw new Error(r.status);return r.headers.get('content-type')&&r.headers.get('content-type').includes('json')?r.json():null}
const cmd=(c,cue)=>call('/api/'+c+(cue?'/'+encodeURIComponent(cue):''),'POST').then(refresh).catch(()=>{});
['go','panic','stop','pause','resume','next','previous'].forEach(id=>$(id).onclick=()=>cmd(id));
const fmt=s=>s<0?'∞':Math.floor(s/60)+':'+String(Math.floor(s%60)).padStart(2,'0');
function esc(s){return String(s).replace(/[&<>"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]))}
async function refresh(){
  try{const s=await call('/api/state');
    $('sb').textContent=s.standby?((s.standby.number?s.standby.number+'  ':'')+s.standby.name):'Ende der Liste';
    $('notes').textContent=s.standby?s.standby.notes:'';
    $('running').innerHTML=s.running.map(r=>`<div class="run ${r.phase==='paused'?'paused':''}"><span>${esc(r.number)} ${esc(r.name)}</span><span>${fmt(r.remaining)}</span></div>`).join('');
    $('list').innerHTML=s.cues.map(c=>`<div class="cue ${c.standby?'standby':''} ${c.status==='running'||c.status==='preWait'?'running':''}" data-id="${esc(c.uniqueID)}" style="padding-left:${12+c.depth*18}px"><span class="n">${esc(c.number)}</span><span>${esc(c.name)}</span><span class="t">${esc(c.type)}</span></div>`).join('');
    document.querySelectorAll('.cue').forEach(e=>e.onclick=()=>cmd('standby',e.dataset.id));
    $('status').textContent=s.workspace+(s.showMode?' · Show-Modus':'');
  }catch(e){$('status').textContent='Keine Verbindung'}}
refresh();setInterval(refresh,500);
</script></body></html>)HTML";

    void respond (juce::StreamingSocket& s, int code, const char* type, const std::string& body)
    {
        const char* text = code == 200 ? "OK" : code == 401 ? "Unauthorized" : code == 404 ? "Not Found" : code == 403 ? "Forbidden" : "Bad Request";
        std::string head = "HTTP/1.1 " + std::to_string (code) + " " + text + "\r\nContent-Type: " + type
                           + "\r\nCache-Control: no-store\r\nConnection: close\r\nContent-Length: " + std::to_string (body.size()) + "\r\n\r\n";
        head += body;
        s.write (head.data(), (int) head.size());
    }

    std::string urlDecode (const std::string& in)
    {
        return juce::URL::removeEscapeChars (juce::String::fromUTF8 (in.c_str())).toStdString();
    }
}

RemoteServer::RemoteServer (ShowController& c) : juce::Thread ("AVC Fernbedienung"), controller (c) {}

RemoteServer::~RemoteServer() { stop(); }

bool RemoteServer::start (int port, const std::string& p)
{
    pin = p;
    if (port == boundPort && listener != nullptr) return true;
    stop();
    if (port <= 0) return true;
    auto l = std::make_unique<juce::StreamingSocket>();
    if (! l->createListener (port)) return false;
    listener = std::move (l);
    boundPort = port;
    startThread();
    return true;
}

void RemoteServer::stop ()
{
    if (listener != nullptr) listener->close();
    stopThread (2000);
    listener.reset();
    boundPort = 0;
}

juce::String RemoteServer::address () const
{
    if (boundPort == 0) return {};
    for (auto& a : juce::IPAddress::getAllAddresses())
        if (! a.isIPv6 && a.toString() != "127.0.0.1") return "http://" + a.toString() + ":" + juce::String (boundPort);
    return "http://localhost:" + juce::String (boundPort);
}

void RemoteServer::run ()
{
    while (! threadShouldExit() && listener != nullptr)
    {
        std::unique_ptr<juce::StreamingSocket> s (listener->waitForNextConnection());
        if (s == nullptr) continue;
        serve (*s);
    }
}

void RemoteServer::serve (juce::StreamingSocket& s)
{
    // Anfrage lesen (nur Kopf; Befehle haben keinen Inhalt)
    std::string req;
    char buf[4096];
    while (req.find ("\r\n\r\n") == std::string::npos && req.size() < 16384)
    {
        if (s.waitUntilReady (true, 2000) <= 0) return;
        const int n = s.read (buf, sizeof buf, false);
        if (n <= 0) return;
        req.append (buf, (size_t) n);
    }
    if (isSuspended && isSuspended()) { respond (s, 403, "text/plain; charset=utf-8", "Netzwerk ist übersteuert"); return; }
    const auto lineEnd = req.find ("\r\n");
    const auto first = req.substr (0, lineEnd);
    const auto sp1 = first.find (' '), sp2 = first.find (' ', sp1 + 1);
    if (sp1 == std::string::npos || sp2 == std::string::npos) { respond (s, 400, "text/plain", "bad request"); return; }
    const auto method = first.substr (0, sp1);
    auto path = first.substr (sp1 + 1, sp2 - sp1 - 1);
    if (const auto q = path.find ('?'); q != std::string::npos) path = path.substr (0, q);

    if (method == "GET" && (path == "/" || path == "/index.html"))
    {
        respond (s, 200, "text/html; charset=utf-8", kPage);
        return;
    }
    // Kennwort für die Schnittstelle
    if (! pin.empty())
    {
        std::string given;
        const auto lower = juce::String (req).toLowerCase().toStdString();
        if (const auto h = lower.find ("\r\nx-avc-pin:"); h != std::string::npos)
        {
            const auto start = h + 12, end = req.find ("\r\n", start);
            given = juce::String (req.substr (start, end - start)).trim().toStdString();
        }
        if (given != pin) { respond (s, 401, "application/json", "{\"error\":\"pin\"}"); return; }
    }
    if (method == "GET" && path == "/api/state")
    {
        respond (s, 200, "application/json; charset=utf-8", remote::stateJson (controller).dump());
        return;
    }
    if (method == "POST" && path.rfind ("/api/", 0) == 0)
    {
        auto rest = path.substr (5);
        std::string cue;
        if (const auto slash = rest.find ('/'); slash != std::string::npos)
        {
            cue = urlDecode (rest.substr (slash + 1));
            rest = rest.substr (0, slash);
        }
        if (remote::command (controller, rest, cue)) respond (s, 200, "application/json", "{\"status\":\"ok\"}");
        else respond (s, 404, "application/json", "{\"error\":\"unbekannt\"}");
        return;
    }
    respond (s, 404, "text/plain", "not found");
}
} // namespace avc::app
