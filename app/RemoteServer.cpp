// SPDX-License-Identifier: AGPL-3.0-or-later
#include "RemoteServer.h"

#include <algorithm>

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
.cue .e{background:none;padding:6px 10px;font-size:18px;color:var(--dim)}
#sheet{position:fixed;inset:0;background:rgba(0,0,0,.6);display:none;align-items:flex-end;justify-content:center}
#sheet.open{display:flex}
#form{background:var(--panel);border:1px solid var(--line);border-radius:16px 16px 0 0;width:100%;max-width:560px;max-height:88vh;overflow:auto;padding:16px}
#form h3{margin:0 0 10px;font-size:17px}
#form label{display:grid;grid-template-columns:110px 1fr;align-items:center;gap:10px;margin:8px 0;color:var(--dim);font-size:13px}
#form input,#form select,#form textarea{background:var(--light);color:var(--text);border:1px solid var(--line);border-radius:8px;padding:9px;font:15px system-ui,sans-serif;width:100%}
#form input[type=checkbox]{width:22px;height:22px}
#form textarea{min-height:64px}
#form .btns{display:grid;grid-template-columns:1fr 1fr;gap:10px;margin-top:14px}
#save{background:var(--accent);color:#fff}
#err{color:#f87171;font-size:13px;min-height:18px;margin-top:6px}
</style></head><body>
<header><button id="go">GO</button><button id="panic">STOP</button><button id="stop">Sofort stoppen</button></header>
<div class="row"><button id="previous">▲</button><button id="next">▼</button><button id="pause">Pause</button><button id="resume">Weiter</button></div>
<div id="standby"><small>STANDBY</small><b id="sb">–</b><p id="notes"></p></div>
<div id="running"></div>
<div id="list"></div>
<div id="status">Verbinde …</div>
<div style="text-align:center;padding:0 0 8px"><a href="/licht" style="color:var(--dim);font-size:13px">Licht-Dashboard</a></div>
<div id="sheet"><div id="form"><h3 id="ftitle">Cue bearbeiten</h3><div id="fields"></div><div id="err"></div>
<div class="btns"><button id="cancel">Abbrechen</button><button id="save">Sichern</button></div></div></div>
<script>
let pin='';try{pin=sessionStorage.getItem('avcpin')||''}catch(e){}
const $=id=>document.getElementById(id);
async function call(path,method,body){
  const r=await fetch(path,{method:method||'GET',headers:{'X-AVC-PIN':pin,'Content-Type':'application/json'},cache:'no-store',body:body});
  if(r.status===400||r.status===403){const j=await r.json().catch(()=>({}));throw new Error(j.error||r.status)}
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
    $('list').innerHTML=s.cues.map(c=>`<div class="cue ${c.standby?'standby':''} ${c.status==='running'||c.status==='preWait'?'running':''}" data-id="${esc(c.uniqueID)}" style="padding-left:${12+c.depth*18}px"><span class="n">${esc(c.number)}</span><span>${esc(c.name)}</span><span class="t">${esc(c.type)}</span><button class="e" title="Bearbeiten">✎</button></div>`).join('');
    document.querySelectorAll('.cue').forEach(e=>{e.onclick=()=>cmd('standby',e.dataset.id);
      e.querySelector('.e').onclick=ev=>{ev.stopPropagation();edit(e.dataset.id)}});
    $('status').textContent=s.workspace+(s.showMode?' · Show-Modus':'');
  }catch(e){$('status').textContent='Keine Verbindung'}}
// Bearbeiten: Felder je nach Cue-Typ, gesendet werden nur geänderte Werte
const LABELS={number:'Nummer',name:'Name',notes:'Notizen',preWait:'Pre-Wait (s)',postWait:'Post-Wait (s)',duration:'Dauer (s)',
  continue:'Fortsetzen',level:'Pegel (dB)',opacity:'Deckkraft (0–1)',translationX:'Position X (px)',translationY:'Position Y (px)',
  scale:'Größe (1 = 100 %)',rotation:'Drehung (°)',color:'Farbe',armed:'Aktiviert',flagged:'Markiert'};
const COLORS=[['none','Keine'],['#e74c3c','Rot'],['#e67e22','Orange'],['#f1c40f','Gelb'],['#2ecc71','Grün'],['#3498db','Blau'],['#9b59b6','Lila'],['#95a5a6','Grau']]; // wie im Inspector
let current=null,editId='';
async function edit(id){
  try{current=await call('/api/cue/'+encodeURIComponent(id))}catch(e){return}
  editId=id;$('ftitle').textContent=(current.number?current.number+'  ':'')+current.displayName;$('err').textContent='';
  let h='';
  for(const k of Object.keys(LABELS)){if(!(k in current))continue;const v=current[k];
    if(k==='notes')h+=`<label>${LABELS[k]}<textarea data-k="${k}">${esc(v)}</textarea></label>`;
    else if(k==='continue')h+=`<label>${LABELS[k]}<select data-k="${k}">${[['none','Nein'],['autoContinue','Auto-Continue'],['autoFollow','Auto-Follow']].map(o=>`<option value="${o[0]}" ${o[0]===v?'selected':''}>${o[1]}</option>`).join('')}</select></label>`;
    else if(k==='color'){const opts=COLORS.some(o=>o[0]===v)?COLORS:COLORS.concat([[v,v]]);
      h+=`<label>${LABELS[k]}<select data-k="${k}">${opts.map(o=>`<option value="${o[0]}" ${o[0]===v?'selected':''}>${o[1]}</option>`).join('')}</select></label>`}
    else if(typeof v==='boolean')h+=`<label>${LABELS[k]}<input type="checkbox" data-k="${k}" ${v?'checked':''}></label>`;
    else if(k==='level')h+=`<label>${LABELS[k]}<input inputmode="decimal" data-k="${k}" placeholder="−∞" value="${v===null?'':String(+v.toFixed(2)).replace('.',',')}"></label>`;
    else if(typeof v==='number')h+=`<label>${LABELS[k]}<input inputmode="decimal" data-k="${k}" value="${String(+v.toFixed(3)).replace('.',',')}"></label>`;
    else h+=`<label>${LABELS[k]}<input data-k="${k}" value="${esc(v)}"></label>`}
  $('fields').innerHTML=h;$('sheet').classList.add('open')}
$('cancel').onclick=()=>$('sheet').classList.remove('open');
$('save').onclick=async()=>{
  const out={};
  document.querySelectorAll('#fields [data-k]').forEach(e=>{const k=e.dataset.k,old=current[k];let v;
    if(e.type==='checkbox')v=e.checked;
    else if(k==='level')v=e.value.trim()===''?null:e.value.trim();
    else if(typeof old==='number')v=e.value.trim();
    else v=e.value;
    const same=typeof old==='number'?parseFloat(String(v).replace(',','.'))===+old.toFixed(3)||parseFloat(String(v).replace(',','.'))===old:v===old;
    if(!same)out[k]=v});
  if(!Object.keys(out).length){$('sheet').classList.remove('open');return}
  try{await call('/api/edit/'+encodeURIComponent(editId),'POST',JSON.stringify(out));$('sheet').classList.remove('open');refresh()}
  catch(e){$('err').textContent=e.message==='pin'?'Kennwort falsch':e.message}};
refresh();setInterval(refresh,500);
</script></body></html>)HTML";

// Licht-Dashboard für das Tablet: je Scheinwerfer ein Regler pro Kanal
const char* const kLight = R"HTML(<!DOCTYPE html>
<html lang="de"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>AVC Studio – Licht</title>
<style>
body{margin:0;background:#121212;color:#ededed;font:15px system-ui,-apple-system,Segoe UI,sans-serif;padding:12px}
header{display:flex;gap:10px;align-items:center;margin-bottom:12px}
header b{font-size:19px;margin-right:auto}
a,button{border:0;border-radius:10px;background:#242426;color:#ededed;font:600 15px system-ui,sans-serif;padding:11px 16px;text-decoration:none}
#grid{display:grid;grid-template-columns:repeat(auto-fill,minmax(250px,1fr));gap:10px}
.fx{background:#1b1b1c;border:1px solid #2f2f32;border-radius:12px;padding:12px}
.fx h4{margin:0 0 6px}
label{display:grid;grid-template-columns:70px 1fr 38px;gap:8px;align-items:center;color:#9c9c9f;font-size:13px;margin:8px 0}
input[type=range]{width:100%;height:34px;accent-color:#ff8a1f}
#status{color:#9c9c9f;font-size:12px;text-align:center;padding:10px}
</style></head><body>
<header><b>Licht</b><a href="/">Cues</a><button id="off">Alles auf 0</button></header>
<div id="grid"></div><div id="status">Verbinde …</div>
<script>
let pin='';try{pin=sessionStorage.getItem('avcpin')||''}catch(e){}
const $=id=>document.getElementById(id);
async function call(path,method,body){
  const r=await fetch(path,{method:method||'GET',headers:{'X-AVC-PIN':pin,'Content-Type':'application/json'},cache:'no-store',body:body});
  if(r.status===401){pin=prompt('Kennwort der Fernbedienung')||'';try{sessionStorage.setItem('avcpin',pin)}catch(e){};throw new Error('pin')}
  if(!r.ok)throw new Error(r.status);return r.json()}
function esc(s){return String(s).replace(/[&<>"]/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]))}
let shape='',held=null,pending={},busy=false;
async function send(){
  if(busy)return;const k=Object.keys(pending)[0];if(!k)return;const v=pending[k];delete pending[k];busy=true;
  try{await call('/api/light','POST',v)}catch(e){}busy=false;send()}
async function refresh(){
  try{const s=await call('/api/light');
    const now=JSON.stringify(s.fixtures.map(f=>[f.id,f.name,f.channels.map(c=>c.param)]));
    if(now!==shape){shape=now;
      $('grid').innerHTML=s.fixtures.map(f=>`<div class="fx"><h4>${esc(f.name)}</h4>${f.channels.map(c=>`<label>${esc(c.param)}<input type="range" min="0" max="100" data-f="${esc(f.id)}" data-p="${esc(c.param)}"><span></span></label>`).join('')}</div>`).join('');
      document.querySelectorAll('input[type=range]').forEach(e=>{
        e.oninput=()=>{e.nextElementSibling.textContent=e.value;pending[e.dataset.f+'|'+e.dataset.p]=JSON.stringify({fixture:e.dataset.f,param:e.dataset.p,value:+e.value});send()};
        e.onpointerdown=()=>held=e})}
    const values={};s.fixtures.forEach(f=>f.channels.forEach(c=>values[f.id+'|'+c.param]=c.value));
    document.querySelectorAll('input[type=range]').forEach(e=>{const k=e.dataset.f+'|'+e.dataset.p;
      if(e!==held&&!(k in pending)){e.value=values[k];e.nextElementSibling.textContent=values[k]}});
    $('status').textContent=s.fixtures.length?'':'Noch keine Scheinwerfer angelegt.';
  }catch(e){$('status').textContent='Keine Verbindung'}}
addEventListener('pointerup',()=>held=null);addEventListener('pointercancel',()=>held=null);
$('off').onclick=()=>call('/api/light/off','POST').then(refresh).catch(()=>{});
refresh();setInterval(refresh,700);
</script></body></html>)HTML";

// Countdown für die Bühne (nur lesen, ohne Kennwort): große Restzeit des wichtigsten laufenden Cues.
// ?cue=5 zeigt nur diesen Cue; ?uhr=1 zeigt zusätzlich die Uhrzeit.
const char* const kCountdown = R"HTML(<!DOCTYPE html>
<html lang="de"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>AVC Studio – Countdown</title>
<style>
html,body{margin:0;height:100%;background:#000;color:#ededed;font-family:system-ui,-apple-system,Segoe UI,sans-serif;overflow:hidden}
body{display:flex;flex-direction:column;align-items:center;justify-content:center;text-align:center}
#name{font-size:6vh;color:#9c9c9f;max-width:94vw;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
#time{font:700 30vh ui-monospace,Consolas,monospace;letter-spacing:-.02em;line-height:1;margin:2vh 0}
#time.warn{color:#facc15}#time.end{color:#ef4444}#time.idle{color:#3a3a3d}#time.pre{color:#60a5fa}
#bar{width:80vw;height:1.6vh;background:#1b1b1c;border-radius:1vh;overflow:hidden}
#fill{height:100%;background:#ff8a1f;width:0}
#more{margin-top:4vh;font-size:3.4vh;color:#9c9c9f;line-height:1.5}
#clock{position:fixed;top:2vh;right:3vw;font:600 5vh ui-monospace,monospace;color:#67676b}
</style></head><body>
<div id="clock"></div><div id="name">–</div><div id="time" class="idle">--:--</div><div id="bar"><div id="fill"></div></div><div id="more"></div>
<script>
const q=new URLSearchParams(location.search),only=q.get('cue'),showClock=q.get('uhr');
const $=id=>document.getElementById(id);
const fmt=s=>{s=Math.max(0,Math.ceil(s));const h=Math.floor(s/3600),m=Math.floor(s/60)%60,x=s%60;return(h?h+':'+String(m).padStart(2,'0'):m)+':'+String(x).padStart(2,'0')};
async function tick(){
  if(showClock)$('clock').textContent=new Date().toLocaleTimeString('de-DE');
  let r=[];try{r=await (await fetch('/api/countdown',{cache:'no-store'})).json()}catch(e){$('name').textContent='Keine Verbindung';return}
  if(only)r=r.filter(c=>c.number===only);
  // wichtigster Cue: endlicher mit der längsten Restzeit, sonst der erste
  const fin=r.filter(c=>c.remaining>=0||c.phase==='preWait');
  const main=fin.sort((a,b)=>(b.phase==='preWait'?b.preWaitRemaining:b.remaining)-(a.phase==='preWait'?a.preWaitRemaining:a.remaining))[0]||r[0];
  const t=$('time');
  if(!main){$('name').textContent=only?'Cue '+only+' läuft nicht':'Kein Cue läuft';t.textContent='--:--';t.className='idle';$('fill').style.width='0';$('more').textContent='';return}
  $('name').textContent=(main.number?main.number+'  ':'')+main.name+(main.phase==='paused'?'  (Pause)':'');
  if(main.phase==='preWait'){t.textContent=fmt(main.preWaitRemaining);t.className='pre';$('fill').style.width='0'}
  else if(main.remaining<0){t.textContent='∞';t.className='';$('fill').style.width='100%'}
  else{t.textContent=fmt(main.remaining);t.className=main.remaining<=5?'end':main.remaining<=15?'warn':'';
    $('fill').style.width=(main.duration>0?Math.min(100,100*main.elapsed/main.duration):0)+'%'}
  $('more').innerHTML=r.filter(c=>c!==main).slice(0,4).map(c=>`${c.number?c.number+'  ':''}${String(c.name).replace(/[&<>]/g,'')}  ·  ${c.remaining<0?'∞':fmt(c.remaining)}`).join('<br>')}
tick();setInterval(tick,200);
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

bool RemoteServer::start (int port, const std::string& p, const std::vector<AccessCode>& c)
{
    pin = p;
    codes = c;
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

juce::StringArray RemoteServer::addresses () const
{
    if (boundPort == 0) return {};
    // Rangfolge: 192.168.x.x (Heim-/Router-Netz) vor 10.x.x.x vor 172.16–31 (oft WSL/Docker/Hyper-V); 169.254 (ohne Netz) entfällt
    struct Item { int rank; juce::String text; };
    std::vector<Item> items;
    for (auto& a : juce::IPAddress::getAllAddresses())
    {
        if (a.isIPv6) continue;
        const auto t = a.toString();
        if (t == "127.0.0.1" || t.startsWith ("169.254.") || t == "0.0.0.0") continue;
        const int rank = t.startsWith ("192.168.") ? 0 : t.startsWith ("10.") ? 1 : 2;
        items.push_back ({ rank, "http://" + t + ":" + juce::String (boundPort) });
    }
    std::stable_sort (items.begin(), items.end(), [] (const Item& x, const Item& y) { return x.rank < y.rank; });
    juce::StringArray out;
    for (auto& i : items) out.addIfNotAlreadyThere (i.text);
    if (out.isEmpty()) out.add ("http://localhost:" + juce::String (boundPort));
    return out;
}

juce::String RemoteServer::address () const
{
    const auto all = addresses();
    return all.isEmpty() ? juce::String() : all[0];
}

namespace
{
    // Kleinschreibung nur für ASCII: die Länge bleibt gleich, sodass Positionen im Original passen
    // (juce::String::toLowerCase kann bei UTF-8 die Bytezahl ändern und Versätze verschieben)
    std::string asciiLower (std::string t)
    {
        for (auto& ch : t)
            if (ch >= 'A' && ch <= 'Z') ch = (char) (ch - 'A' + 'a');
        return t;
    }
}

void RemoteServer::run ()
{
    while (! threadShouldExit() && listener != nullptr)
    {
        std::unique_ptr<juce::StreamingSocket> s (listener->waitForNextConnection());
        if (s == nullptr) continue;
        try { serve (*s); }
        catch (const std::exception& e)
        {
            // eine fehlerhafte Anfrage darf den Server nie beenden
            try { respond (*s, 500, "text/plain; charset=utf-8", std::string ("Interner Fehler: ") + e.what()); } catch (...) {}
        }
        catch (...) {}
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
    // Inhalt (für Bearbeiten): Content-Length lesen, höchstens 64 KB
    const auto headEnd = req.find ("\r\n\r\n") + 4;
    size_t contentLength = 0;
    {
        const auto lower = asciiLower (req.substr (0, headEnd));
        if (const auto h = lower.find ("\r\ncontent-length:"); h != std::string::npos)
        {
            const auto e = lower.find ("\r\n", h + 17);
            contentLength = (size_t) std::max (0, juce::String (req.substr (h + 17, e == std::string::npos ? std::string::npos : e - h - 17)).trim().getIntValue());
        }
    }
    if (contentLength > 65536) { respond (s, 400, "text/plain", "zu groß"); return; }
    while (req.size() < headEnd + contentLength)
    {
        if (s.waitUntilReady (true, 2000) <= 0) return;
        const int n = s.read (buf, sizeof buf, false);
        if (n <= 0) return;
        req.append (buf, (size_t) n);
    }
    const auto body = req.substr (headEnd, contentLength);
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
    if (method == "GET" && (path == "/licht" || path == "/licht.html"))
    {
        respond (s, 200, "text/html; charset=utf-8", kLight);
        return;
    }
    // Countdown-Anzeige: nur lesen, daher ohne Kennwort
    if (method == "GET" && (path == "/countdown" || path == "/countdown.html"))
    {
        respond (s, 200, "text/html; charset=utf-8", kCountdown);
        return;
    }
    if (method == "GET" && path == "/api/countdown")
    {
        respond (s, 200, "application/json; charset=utf-8", remote::runningJson (controller).dump());
        return;
    }
    // Kennwort für die Schnittstelle: das Hauptkennwort darf alles, weitere Codes haben eine Rolle (ansehen, steuern, bearbeiten)
    AccessRole role = AccessRole::Edit;
    if (! pin.empty() || ! codes.empty())
    {
        std::string given;
        const auto lower = asciiLower (req.substr (0, headEnd));
        if (const auto h = lower.find ("\r\nx-avc-pin:"); h != std::string::npos)
        {
            const auto start = h + 12, end = req.find ("\r\n", start);
            given = juce::String (req.substr (start, end - start)).trim().toStdString();
        }
        role = accessRoleFor (given, pin, codes);
        if (role == AccessRole::None) { respond (s, 401, "application/json", "{\"error\":\"pin\"}"); return; }
    }
    // Schreibende Zugriffe brauchen mindestens „steuern“, Änderungen an Cues „bearbeiten“
    if (method == "POST")
    {
        const bool edit = path.rfind ("/api/edit/", 0) == 0;
        if (! accessRoleAllows (role, edit ? AccessRole::Edit : AccessRole::Control))
        {
            respond (s, 403, "application/json; charset=utf-8", "{\"error\":\"Diese Rolle darf das nicht\"}");
            return;
        }
    }
    if (method == "GET" && path == "/api/state")
    {
        respond (s, 200, "application/json; charset=utf-8", remote::stateJson (controller).dump());
        return;
    }
    // Licht: GET liefert Scheinwerfer und Werte, POST setzt einen Wert bzw. alles auf 0
    if (path == "/api/light" && method == "GET")
    {
        respond (s, 200, "application/json; charset=utf-8", remote::lightJson (controller).dump());
        return;
    }
    if (path == "/api/light/off" && method == "POST")
    {
        remote::lightsOff (controller);
        respond (s, 200, "application/json", "{\"status\":\"ok\"}");
        return;
    }
    if (path == "/api/light" && method == "POST")
    {
        const auto j = nlohmann::json::parse (body, nullptr, false);
        const bool ok = j.is_object() && j.value ("fixture", nlohmann::json()).is_string() && j.value ("param", nlohmann::json()).is_string()
                        && j.value ("value", nlohmann::json()).is_number()
                        && remote::setLight (controller, j["fixture"].get<std::string>(), j["param"].get<std::string>(), j["value"].get<double>());
        if (ok) respond (s, 200, "application/json", "{\"status\":\"ok\"}");
        else respond (s, 400, "application/json", "{\"error\":\"unbekannter Scheinwerfer\"}");
        return;
    }
    // Cue bearbeiten: GET /api/cue/<Nummer oder Kennung> liefert die Felder, POST /api/edit/<…> mit JSON ändert sie
    if (method == "GET" && path.rfind ("/api/cue/", 0) == 0)
    {
        const auto f = remote::cueFields (controller, urlDecode (path.substr (9)));
        if (f.is_null()) respond (s, 404, "application/json", "{\"error\":\"Cue nicht gefunden\"}");
        else respond (s, 200, "application/json; charset=utf-8", f.dump());
        return;
    }
    if (method == "POST" && path.rfind ("/api/edit/", 0) == 0)
    {
        const auto fields = nlohmann::json::parse (body, nullptr, false);
        if (fields.is_discarded() || ! fields.is_object()) { respond (s, 400, "application/json", "{\"error\":\"JSON erwartet\"}"); return; }
        bool denied = false;
        const auto err = remote::editCue (controller, urlDecode (path.substr (10)), fields, denied);
        if (err.empty()) respond (s, 200, "application/json; charset=utf-8", remote::cueFields (controller, urlDecode (path.substr (10))).dump());
        else respond (s, denied ? 403 : 400, "application/json; charset=utf-8", nlohmann::json ({ { "error", err } }).dump());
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
