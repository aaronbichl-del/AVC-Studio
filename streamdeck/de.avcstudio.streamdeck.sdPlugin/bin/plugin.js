// AVC Studio – Stream-Deck-Plugin (ohne Fremdpakete, Node.js 20)
// Steuert AVC Studio per OSC (wie QLab, Port 53000) und zeigt Standby-Cue und Cue-Zustände auf den Tasten.
// SPDX-License-Identifier: AGPL-3.0-or-later
"use strict";

const net = require("net");
const dgram = require("dgram");
const crypto = require("crypto");

const PLUGIN = "de.avcstudio.streamdeck";
const POLL_MS = 400;
const OFFLINE_MS = 2500;

// --------------------------------------------------------------------------- WebSocket (Client, RFC 6455)

class WsClient {
    constructor (port, onOpen, onText) {
        this.onText = onText;
        this.buffer = Buffer.alloc (0);
        this.open = false;
        const key = crypto.randomBytes (16).toString ("base64");
        this.sock = net.connect (port, "127.0.0.1", () => {
            this.sock.write (`GET / HTTP/1.1\r\nHost: 127.0.0.1:${port}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n`
                           + `Sec-WebSocket-Key: ${key}\r\nSec-WebSocket-Version: 13\r\n\r\n`);
        });
        this.sock.on ("data", (d) => {
            this.buffer = Buffer.concat ([this.buffer, d]);
            if (! this.open) {
                const end = this.buffer.indexOf ("\r\n\r\n");
                if (end < 0) return;
                const head = this.buffer.slice (0, end).toString();
                if (! / 101 /.test (head.split ("\r\n")[0])) { this.sock.destroy(); return; }
                this.buffer = this.buffer.slice (end + 4);
                this.open = true;
                onOpen();
            }
            this.parse();
        });
        this.sock.on ("close", () => process.exit (0)); // Stream Deck beendet das Plugin
        this.sock.on ("error", () => process.exit (1));
    }

    parse () {
        for (;;) {
            const b = this.buffer;
            if (b.length < 2) return;
            const op = b[0] & 0x0f, masked = (b[1] & 0x80) !== 0;
            let len = b[1] & 0x7f, pos = 2;
            if (len === 126) { if (b.length < 4) return; len = b.readUInt16BE (2); pos = 4; }
            else if (len === 127) { if (b.length < 10) return; len = Number (b.readBigUInt64BE (2)); pos = 10; }
            const maskPos = pos;
            if (masked) pos += 4;
            if (b.length < pos + len) return;
            let payload = b.slice (pos, pos + len);
            if (masked) payload = payload.map ((x, i) => x ^ b[maskPos + (i % 4)]);
            this.buffer = b.slice (pos + len);
            if (op === 0x1) this.onText (payload.toString ("utf8"));
            else if (op === 0x9) this.frame (0xA, payload);   // Ping → Pong
            else if (op === 0x8) this.sock.end();
            // Fortsetzungsrahmen schickt Stream Deck nicht
        }
    }

    frame (op, payload) {
        const len = payload.length;
        const head = len < 126 ? Buffer.from ([0x80 | op, 0x80 | len])
                   : len < 65536 ? Buffer.from ([0x80 | op, 0x80 | 126, len >> 8, len & 0xff])
                   : Buffer.concat ([Buffer.from ([0x80 | op, 0x80 | 127]), (() => { const x = Buffer.alloc (8); x.writeBigUInt64BE (BigInt (len)); return x; })()]);
        const mask = crypto.randomBytes (4);
        const body = Buffer.from (payload.map ((x, i) => x ^ mask[i % 4]));
        this.sock.write (Buffer.concat ([head, mask, body]));
    }

    send (obj) { if (this.open) this.frame (0x1, Buffer.from (JSON.stringify (obj), "utf8")); }
}

// --------------------------------------------------------------------------- OSC

// OSC-Text: mit Null abschließen und auf ein Vielfaches von 4 Bytes auffüllen
function oscString (s) { const b = Buffer.from (s, "utf8"); return Buffer.concat ([b, Buffer.alloc (4 - (b.length % 4))]); }

// Argumente: Zahlen mit Punkt = float, ganze Zahlen = int, sonst Text
function encodeOsc (address, args) {
    let tags = ",";
    const parts = [];
    for (const a of args || []) {
        if (typeof a === "number" && Number.isInteger (a)) { tags += "i"; const x = Buffer.alloc (4); x.writeInt32BE (a); parts.push (x); }
        else if (typeof a === "number") { tags += "f"; const x = Buffer.alloc (4); x.writeFloatBE (a); parts.push (x); }
        else { tags += "s"; parts.push (oscString (String (a))); }
    }
    return Buffer.concat ([oscString (address), oscString (tags), ...parts]);
}

function readString (b, pos) {
    const end = b.indexOf (0, pos);
    if (end < 0) return null;
    return { s: b.slice (pos, end).toString ("utf8"), next: (end + 4) & ~3 };
}

function decodeOsc (b) {
    const a = readString (b, 0);
    if (! a || a.s[0] !== "/") return null;
    const t = readString (b, a.next);
    if (! t) return { address: a.s, args: [] };
    let pos = t.next;
    const args = [];
    for (const tag of t.s.slice (1)) {
        if (tag === "s") { const x = readString (b, pos); if (! x) return null; args.push (x.s); pos = x.next; }
        else if (tag === "i") { args.push (b.readInt32BE (pos)); pos += 4; }
        else if (tag === "f") { args.push (b.readFloatBE (pos)); pos += 4; }
        else if (tag === "T") args.push (true);
        else if (tag === "F") args.push (false);
    }
    return { address: a.s, args };
}

// Eine Verbindung je Ziel (Host:Port); Antworten kommen an unseren UDP-Port zurück
class Target {
    constructor (host, port) {
        this.host = host;
        this.port = port;
        this.lastReply = 0;
        this.waiting = new Map(); // Adresse → Rückrufe
        this.sock = dgram.createSocket ("udp4");
        this.sock.on ("message", (msg) => this.receive (msg));
        this.sock.on ("error", () => {});
        this.sock.bind (0);
    }
    get online () { return Date.now() - this.lastReply < OFFLINE_MS; }
    send (address, args) {
        try { this.sock.send (encodeOsc (address, args), this.port, this.host); } catch (e) {}
    }
    // Abfrage mit Antwort (QLab-Format: /reply/<adresse> mit JSON); gleiche Abfragen werden gebündelt
    query (address, cb) {
        const now = Date.now();
        const w = this.waiting.get (address);
        if (w && now - w.since < 1000) { w.cbs.push (cb); return; }
        this.waiting.set (address, { since: now, cbs: [cb] }); // ältere, unbeantwortete Abfrage verwerfen
        this.send (address, []);
    }
    receive (msg) {
        const m = decodeOsc (msg);
        if (! m || ! m.address.startsWith ("/reply")) return;
        this.lastReply = Date.now();
        const addr = m.address.slice (6);
        let data = null;
        try { const j = JSON.parse (m.args[0]); if (j.status === "ok") data = j.data; } catch (e) {}
        const w = this.waiting.get (addr);
        if (w) { this.waiting.delete (addr); for (const cb of w.cbs) cb (data); }
    }
}

const targets = new Map();
function target (settings) {
    const host = (settings.host || "127.0.0.1").trim() || "127.0.0.1";
    const port = parseInt (settings.port, 10) || 53000;
    const key = host + ":" + port;
    if (! targets.has (key)) targets.set (key, new Target (host, port));
    return targets.get (key);
}

// --------------------------------------------------------------------------- Tastenbilder (SVG)

const C = { bg: "#1b1b1c", panel: "#242426", accent: "#ff8a1f", dark: "#d9620b", text: "#ededed", dim: "#9c9c9f", red: "#d22c2c", run: "#ffb35c", pause: "#60a5fa", ok: "#4ade80" };

function esc (s) { return String (s).replace (/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" }[c])); }
function clip (s, n) { s = String (s || ""); return s.length > n ? s.slice (0, n - 1) + "…" : s; }

// Name auf bis zu zwei Zeilen verteilen
function lines (name, n) {
    const words = clip (name, n * 2).split (/\s+/);
    const out = [""];
    for (const w of words) {
        const cur = out[out.length - 1];
        if ((cur + " " + w).trim().length <= n) out[out.length - 1] = (cur + " " + w).trim();
        else if (out.length < 2) out.push (clip (w, n));
    }
    return out;
}

function svg (body, bg) {
    const s = `<svg xmlns="http://www.w3.org/2000/svg" width="144" height="144" viewBox="0 0 144 144"><rect width="144" height="144" rx="0" fill="${bg || C.bg}"/>${body}</svg>`;
    return "data:image/svg+xml;charset=utf8," + encodeURIComponent (s);
}

function textLines (arr, y, size, color) {
    return arr.map ((l, i) => `<text x="72" y="${y + i * (size + 4)}" font-family="Segoe UI, Arial" font-size="${size}" font-weight="600" fill="${color}" text-anchor="middle">${esc (l)}</text>`).join ("");
}

const OFFLINE = (label) => svg (textLines ([label], 62, 22, C.dim) + textLines (["keine", "Verbindung"], 96, 16, C.dim));

function goImage (standby) {
    const grad = `<defs><linearGradient id="g" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="#ff9a3a"/><stop offset="1" stop-color="${C.dark}"/></linearGradient></defs>`;
    const top = `${grad}<rect x="8" y="8" width="128" height="64" rx="14" fill="url(#g)"/><text x="72" y="56" font-family="Segoe UI, Arial" font-size="40" font-weight="800" fill="#fff" text-anchor="middle">GO</text>`;
    if (! standby) return svg (top + textLines (["Ende der", "Liste"], 98, 17, C.dim));
    const num = standby.number ? textLines ([clip (standby.number, 8)], 96, 18, C.accent) : "";
    return svg (top + num + textLines ([clip (standby.name, 14)], standby.number ? 122 : 106, 16, C.text));
}

function plainImage (label, icon) {
    return svg (icon + textLines ([label], 124, 20, C.text));
}

const ICONS = {
    stop: (c) => `<rect x="44" y="22" width="56" height="56" rx="8" fill="${c}"/>`,
    hardstop: (c) => `<rect x="44" y="22" width="56" height="56" rx="8" fill="none" stroke="${c}" stroke-width="10"/>`,
    pause: (c) => `<rect x="46" y="22" width="18" height="56" rx="4" fill="${c}"/><rect x="80" y="22" width="18" height="56" rx="4" fill="${c}"/>`,
    resume: (c) => `<path d="M50 22 L98 50 L50 78 Z" fill="${c}"/>`,
    up: (c) => `<path d="M72 20 L104 60 L82 60 L82 80 L62 80 L62 60 L40 60 Z" fill="${c}"/>`,
    down: (c) => `<path d="M72 80 L104 40 L82 40 L82 20 L62 20 L62 40 L40 40 Z" fill="${c}"/>`,
    osc: (c) => `<text x="72" y="66" font-family="Consolas, monospace" font-size="34" font-weight="700" fill="${c}" text-anchor="middle">OSC</text>`,
};

function cueImage (kind, cue, color) {
    // Cue-Taste: Rand und Punkt zeigen den Zustand
    const status = cue ? cue.status : "unknown";
    const ring = status === "running" ? C.run : status === "preWait" ? "#facc15" : status === "paused" ? C.pause : status === "broken" ? C.red : C.panel;
    const verb = kind === "cuestart" ? "▶" : kind === "cuestop" ? "■" : "❚❚";
    const fill = color || C.panel;
    const body = `<rect x="4" y="4" width="136" height="136" rx="16" fill="${fill}" fill-opacity="0.25" stroke="${ring}" stroke-width="${status === "idle" || status === "loaded" ? 2 : 8}"/>`
               + `<text x="20" y="40" font-family="Segoe UI, Arial" font-size="22" fill="${C.dim}">${verb}</text>`
               + (cue ? textLines ([clip (cue.number, 7)], 42, 24, C.accent).replace ('x="72"', 'x="88"') + textLines (lines (cue.name, 12), 84, 17, C.text)
                      : textLines (["Cue", "fehlt"], 72, 20, C.dim));
    return svg (body);
}

// --------------------------------------------------------------------------- Aktionen

const ACTIONS = {
    go:        { press: (t) => t.send ("/go"), label: "GO" },
    stop:      { press: (t) => t.send ("/panic"), label: "STOP", icon: () => ICONS.stop (C.red) },
    hardstop:  { press: (t) => t.send ("/hardStop"), label: "Sofort", icon: () => ICONS.hardstop (C.red) },
    pause:     { press: (t) => t.send ("/pause"), label: "Pause", icon: () => ICONS.pause (C.pause) },
    resume:    { press: (t) => t.send ("/resume"), label: "Weiter", icon: () => ICONS.resume (C.ok) },
    previous:  { press: (t) => t.send ("/playhead/previous"), label: "Zurück", icon: () => ICONS.up (C.text) },
    next:      { press: (t) => t.send ("/playhead/next"), label: "Vor", icon: () => ICONS.down (C.text) },
    cuestart:  { press: (t, s) => s.cue && t.send (`/cue/${s.cue}/start`) },
    cuestop:   { press: (t, s) => s.cue && t.send (`/cue/${s.cue}/stop`) },
    cuepause:  { press: (t, s) => s.cue && t.send (`/cue/${s.cue}/togglePause`) },
    osc:       { press: (t, s) => s.address && t.send (s.address, parseArgs (s.args)), label: "OSC", icon: () => ICONS.osc (C.accent) },
    playhead:  {}, // Drehregler (Stream Deck +)
    param:     {}, // Drehregler: Pegel und Geometrie
};

function parseArgs (text) {
    if (! text) return [];
    return String (text).match (/"[^"]*"|\S+/g).map ((a) => {
        if (a.startsWith ('"')) return a.slice (1, -1);
        if (/^-?\d+$/.test (a)) return parseInt (a, 10);
        if (/^-?\d*\.\d+$/.test (a)) return parseFloat (a);
        return a;
    });
}

// --------------------------------------------------------------------------- Drehregler für Pegel und Geometrie

// Eigenschaft: OSC-Pfad nach /cue/<n>/, Schritt je Raste, Grundwert (Drücken), Anzeige, Balken 0 … 100
const PARAMS = {
    level:        { path: (s) => `sliderLevel/${Math.max (0, parseInt (s.output, 10) || 0)}`, step: 1, reset: 0,
                    title: (s) => (parseInt (s.output, 10) || 0) > 0 ? `Ausgang ${parseInt (s.output, 10)}` : "Pegel",
                    show: (v) => v === null ? "−∞ dB" : `${fmt (v, 1)} dB`, bar: (v) => v === null ? 0 : (v + 60) / 72 * 100 },
    translationX: { path: () => "translationX", step: 10, reset: 0, title: () => "Position X", show: (v) => `${fmt (v, 0)} px`, bar: (v) => 50 + v / 1920 * 50 },
    translationY: { path: () => "translationY", step: 10, reset: 0, title: () => "Position Y", show: (v) => `${fmt (v, 0)} px`, bar: (v) => 50 + v / 1080 * 50 },
    scale:        { path: () => "scaleX", step: 0.02, reset: 1, title: () => "Größe", show: (v) => `${fmt (v * 100, 0)} %`, bar: (v) => v / 2 * 100 },
    rotation:     { path: () => "rotation", step: 1, reset: 0, title: () => "Drehung", show: (v) => `${fmt (v, 0)}°`, bar: (v) => 50 + v / 360 * 50 },
    opacity:      { path: () => "opacity", step: 0.02, reset: 1, title: () => "Deckkraft", show: (v) => `${fmt (v * 100, 0)} %`, bar: (v) => v * 100 },
};

// Zahl mit deutschem Komma und echtem Minuszeichen
function fmt (v, digits) { return Number (v).toFixed (digits).replace (".", ",").replace ("-", "−"); }

function paramOf (settings) { return PARAMS[settings.param] || PARAMS.level; }
function cueOf (settings) { return String (settings.cue || "").trim() || "playhead"; }
function stepOf (settings, p) { const x = parseFloat (String (settings.step || "").replace (",", ".")); return x > 0 ? x : p.step; }

// Antwort auf eine Abfrage: Zahl oder "-inf" (stumm)
function paramValue (data) { return data === "-inf" || data === null || data === undefined ? null : Number (data); }

function paramFeedback (settings, data) {
    const p = paramOf (settings), v = paramValue (data);
    const cue = cueOf (settings) === "playhead" ? "Standby" : `Cue ${cueOf (settings)}`;
    if (data === undefined) return { title: `${cue} · ${p.title (settings)}`, value: "–", indicator: { value: 0 } };
    return { title: `${cue} · ${p.title (settings)}`, value: p.show (v), indicator: { value: Math.round (Math.max (0, Math.min (100, p.bar (v)))) } };
}

// Drehen: relativ ändern (/+ oder /-), damit mehrere Regler und die Oberfläche sich nicht in die Quere kommen
function paramRotate (t, settings, ticks) {
    const p = paramOf (settings);
    const amount = stepOf (settings, p) * Math.abs (ticks);
    t.send (`/cue/${cueOf (settings)}/${p.path (settings)}/${ticks > 0 ? "+" : "-"}`, [amount]);
}

function paramReset (t, settings) {
    const p = paramOf (settings);
    t.send (`/cue/${cueOf (settings)}/${p.path (settings)}`, [p.reset]);
}

// --------------------------------------------------------------------------- Stream Deck

const args = {};
for (let i = 2; i < process.argv.length - 1; i += 2) args[process.argv[i].replace (/^-/, "")] = process.argv[i + 1];

const contexts = new Map(); // context → { kind, settings, image, controller }
let ws = null;

function kindOf (actionUuid) { return actionUuid.slice (PLUGIN.length + 1); }

function setImage (ctx, image) {
    const c = contexts.get (ctx);
    if (! c || c.image === image) return;
    c.image = image;
    ws.send ({ event: "setImage", context: ctx, payload: { image, target: 0 } });
}

function setFeedback (ctx, payload) {
    const c = contexts.get (ctx);
    const key = JSON.stringify (payload);
    if (! c || c.feedback === key) return;
    c.feedback = key;
    ws.send ({ event: "setFeedback", context: ctx, payload });
}

function refresh (ctx) {
    const c = contexts.get (ctx);
    if (! c) return;
    const t = target (c.settings);
    const a = ACTIONS[c.kind] || {};
    if (c.controller === "Encoder" && c.kind === "param") {
        const p = paramOf (c.settings);
        t.query (`/cue/${cueOf (c.settings)}/${p.path (c.settings)}`, (data) => setFeedback (ctx, paramFeedback (c.settings, data)));
        if (! t.online) setFeedback (ctx, { title: "AVC Studio", value: "keine Verbindung", indicator: { value: 0 } });
        return;
    }
    if (c.controller === "Encoder") {
        // Drehregler: Standby-Cue im Display
        t.query ("/cue/playhead", (cue) => setFeedback (ctx, { title: "Playhead", value: cue ? `${cue.number ? cue.number + "  " : ""}${clip (cue.name, 16)}` : "Ende der Liste" }));
        if (! t.online) setFeedback (ctx, { title: "AVC Studio", value: "keine Verbindung" });
        return;
    }
    if (c.kind === "go") {
        t.query ("/cue/playhead", (cue) => setImage (ctx, goImage (cue)));
        if (! t.online) setImage (ctx, OFFLINE ("GO"));
        return;
    }
    if (c.kind.startsWith ("cue")) {
        const n = String (c.settings.cue || "").trim();
        if (! n) { setImage (ctx, svg (textLines (["Cue-Nummer", "einstellen"], 66, 17, C.dim))); return; }
        t.query (`/cue/${n}`, (cue) => setImage (ctx, cueImage (c.kind, cue, c.settings.color)));
        if (! t.online) setImage (ctx, OFFLINE (n));
        return;
    }
    if (a.icon) setImage (ctx, plainImage (a.label, a.icon()));
}

function handle (msg) {
    let m;
    try { m = JSON.parse (msg); } catch (e) { return; }
    const ctx = m.context;
    switch (m.event) {
        case "willAppear":
            contexts.set (ctx, { kind: kindOf (m.action), settings: (m.payload && m.payload.settings) || {}, controller: m.payload && m.payload.controller });
            refresh (ctx);
            break;
        case "willDisappear":
            contexts.delete (ctx);
            break;
        case "didReceiveSettings":
            if (contexts.has (ctx)) { contexts.get (ctx).settings = m.payload.settings || {}; contexts.get (ctx).image = null; refresh (ctx); }
            break;
        case "keyDown": {
            const c = contexts.get (ctx);
            if (! c) break;
            const a = ACTIONS[c.kind];
            if (a && a.press) a.press (target (c.settings), c.settings);
            setTimeout (() => refresh (ctx), 80);
            break;
        }
        case "dialRotate": {
            const c = contexts.get (ctx);
            if (! c) break;
            const t = target (c.settings), ticks = m.payload.ticks || 0;
            if (c.kind === "param") { paramRotate (t, c.settings, ticks); setTimeout (() => refresh (ctx), 40); break; }
            for (let i = 0; i < Math.min (Math.abs (ticks), 10); ++i) t.send (ticks > 0 ? "/playhead/next" : "/playhead/previous");
            setTimeout (() => refresh (ctx), 60);
            break;
        }
        case "dialDown": case "touchTap": {
            const c = contexts.get (ctx);
            if (c && c.kind === "param") paramReset (target (c.settings), c.settings);
            else if (c) target (c.settings).send ("/go");
            setTimeout (() => refresh (ctx), 80);
            break;
        }
    }
}

if (require.main === module) {
    ws = new WsClient (parseInt (args.port, 10), () => ws.send ({ event: args.registerEvent, uuid: args.pluginUUID }), handle);
    // Regelmäßig abfragen (Standby, Cue-Zustände, Verbindung)
    setInterval (() => { for (const ctx of contexts.keys()) refresh (ctx); }, POLL_MS);
}

module.exports = { encodeOsc, decodeOsc, parseArgs, goImage, cueImage, paramFeedback, paramRotate, paramReset }; // für Tests
