/* Hoptics-MC web dashboard: data, live feed, views. MIT licence. Needs core.js first. */
"use strict";
const DEMO = window.HX_DEMO || null;
const store = (k, v) => { try { if (v === undefined) return localStorage.getItem("hx_" + k); localStorage.setItem("hx_" + k, v); } catch (e) { return null; } };
// "Verified": a channel message you sent that this many different live-feed observers heard (0 = off; this browser only)
const verifyAt = () => { const v = store("verify"); return v !== null && ["0", "1", "2", "3", "5"].includes(v) ? Number(v) : 2; };
const verified = (m) => { const n = verifyAt(); return !!(m.me && !m.fail && n && (m.ob || 0) >= n); };

// ------------------------------------------------------------------ talking to the node
const API = DEMO ? DEMO.api : {
  async login(pin) {
    const r = await fetch("/api/login", { method: "POST", headers: { "Content-Type": "application/json" }, body: JSON.stringify({ pin }) });
    return r.ok ? { ok: true } : Object.assign({ ok: false }, await r.json().catch(() => ({ error: "No answer (" + r.status + ")" })));
  },
  async state() { // only what the page doesn't have yet: contacts version, last packet and message, history end
    const r = await fetch(`/api/state?cv=${S.cv}&ps=${S.rfSeq}&ms=${S.msgSeq}&hv=${S.histEnd}`, { cache: "no-store" });
    if (r.status === 401) return null;
    if (!r.ok) throw new Error("HTTP " + r.status);
    return r.json();
  },
  async logout() { await fetch("/api/logout", { method: "POST" }).catch(() => 0); },
  async log() { const r = await fetch("/api/log", { cache: "no-store" }); if (!r.ok) throw new Error("HTTP " + r.status); return r.text(); },
  async tile(z, x, y, blob) { // one tile of a tile pack; retried while the node is busy
    for (let i = 0; ; i++) {
      const r = await fetch(`/api/tile?z=${z}&x=${x}&y=${y}`, { method: "POST", headers: { "Content-Type": "image/png", "X-Hoptics": "1" }, body: blob });
      if (r.ok) return { ok: true };
      const j = await r.json().catch(() => ({}));
      if (r.status !== 503 || i >= 4) return { ok: false, full: r.status === 507, error: j.error || "HTTP " + r.status };
      await new Promise((ok) => setTimeout(ok, 600));
    }
  },
  async send(c, text) { // c: a channel number, or "r:<key>" for a room server
    const room = typeof c === "string" && c.startsWith("r:");
    const r = await fetch("/api/send", { method: "POST", headers: { "Content-Type": "application/json", "X-Hoptics": "1" }, body: JSON.stringify(room ? { r: c.slice(2), text } : { c, text }) });
    const j = await r.json().catch(() => ({}));
    return r.ok ? { ok: true } : { ok: false, error: j.error || "No answer (" + r.status + ")" };
  },
  // managing a repeater or room server: a = login|status|neigh|acl|telem|cmd|close; the answers come with remoteState()
  async remote(a, k, extra) {
    const r = await fetch("/api/remote", { method: "POST", headers: { "Content-Type": "application/json", "X-Hoptics": "1" }, body: JSON.stringify(Object.assign({ a, k }, extra || {})) });
    const j = await r.json().catch(() => ({}));
    return r.ok ? Object.assign({ ok: true }, j) : { ok: false, error: j.error || "No answer (" + r.status + ")" };
  },
  async remoteState() { const r = await fetch("/api/remote", { cache: "no-store" }); if (!r.ok) throw new Error("HTTP " + r.status); return r.json(); },
  async join(name) {
    const r = await fetch("/api/channel", { method: "POST", headers: { "Content-Type": "application/json", "X-Hoptics": "1" }, body: JSON.stringify({ name }) });
    const j = await r.json().catch(() => ({}));
    return r.ok ? { ok: true, i: j.i } : { ok: false, error: j.error || "No answer (" + r.status + ")" };
  },
  async advert(flood) { // this node's advert: to the whole mesh, or zero hop (direct range only)
    const r = await fetch("/api/advert", { method: "POST", headers: { "Content-Type": "application/json", "X-Hoptics": "1" }, body: JSON.stringify({ flood }) });
    const j = await r.json().catch(() => ({}));
    return r.ok ? { ok: true } : { ok: false, error: j.error || "No answer (" + r.status + ")" };
  },
  async settings(body) { // the node's name, radio and path hash size (any of them)
    const r = await fetch("/api/settings", { method: "POST", headers: { "Content-Type": "application/json", "X-Hoptics": "1" }, body: JSON.stringify(body) });
    const j = await r.json().catch(() => ({}));
    return r.ok ? { ok: true } : { ok: false, error: j.error || "No answer (" + r.status + ")" };
  },
  async clearTiles() { const r = await fetch("/api/tiles/clear", { method: "POST", headers: { "X-Hoptics": "1" } }); return r.ok; },
  // the microSD card
  async files(path, from) {
    const r = await fetch(`/api/files?path=${encodeURIComponent(path)}&from=${from || 0}`, { cache: "no-store" });
    const j = await r.json().catch(() => ({}));
    return r.ok ? j : { error: j.error || "No answer (" + r.status + ")" };
  },
  fileUrl(path) { return "/api/files/get?path=" + encodeURIComponent(path); },
  put(path, file, replace, progress) { return this.upload("/api/files/put?path=" + encodeURIComponent(path) + (replace ? "&replace=1" : ""), file, progress); },
  async fileOp(op, path) { // "mkdir" or "delete"
    const r = await fetch(`/api/files/${op}?path=${encodeURIComponent(path)}`, { method: "POST", headers: { "X-Hoptics": "1" } });
    const j = await r.json().catch(() => ({}));
    return r.ok ? { ok: true } : { ok: false, error: j.error || "No answer (" + r.status + ")" };
  },
  async backup(keys) {
    const r = await fetch("/api/backup" + (keys ? "?keys=1" : ""), { method: "POST", headers: { "X-Hoptics": "1" } });
    const j = await r.json().catch(() => ({}));
    return r.ok && j.backup ? j : { error: j.error || "No answer (" + r.status + ")" };
  },
  async restore(blob, parts) {
    const q = ["contacts", "channels", "settings"].map((k) => k + "=" + (parts[k] ? 1 : 0)).join("&");
    const r = await fetch("/api/restore?" + q, { method: "POST", headers: { "Content-Type": "application/json", "X-Hoptics": "1" }, body: blob });
    const j = await r.json().catch(() => ({}));
    return r.ok ? j : { error: j.error || "No answer (" + r.status + ")" };
  },
  async site() { // the site check's latest report
    const r = await fetch("/api/site", { cache: "no-store" });
    if (r.status === 401) return null;
    if (!r.ok) throw new Error("HTTP " + r.status);
    return r.json();
  },
  async chq() { // Chasqui: the team as this radio sees it (never the team code)
    const r = await fetch("/api/chq", { cache: "no-store" });
    if (r.status === 401) return null;
    if (!r.ok) throw new Error("HTTP " + r.status);
    return r.json();
  },
  async chqDo(op, extra) {
    const r = await fetch("/api/chq", { method: "POST", headers: { "Content-Type": "application/json", "X-Hoptics": "1" }, body: JSON.stringify(Object.assign({ op }, extra || {})) });
    const j = await r.json().catch(() => ({}));
    return r.ok && j.ok ? { ok: true, msg: j.msg || "Done" } : { ok: false, error: j.error || "No answer (" + r.status + ")" };
  },
  async siteRun() {
    const r = await fetch("/api/site/run", { method: "POST", headers: { "X-Hoptics": "1" } });
    const j = await r.json().catch(() => ({}));
    return r.ok ? { ok: true } : { ok: false, wait: j.wait || 0, error: j.error || "No answer (" + r.status + ")" };
  },
  // Reach's lookups, on the server set for the live feed: the node asks it and hands its reply over (reach.js checks it)
  async reach(k, a, d) {
    let r;
    for (let i = 0; ; i++) { // one at a time: another browser's may be running
      r = await fetch("/api/reach", { method: "POST", headers: { "Content-Type": "application/json", "X-Hoptics": "1" }, body: JSON.stringify({ k, a, d: d || 0 }) });
      if (r.status !== 429 || i > 9) break;
      await new Promise((ok) => setTimeout(ok, 1500));
    }
    const why = async (x) => (await x.json().catch(() => ({}))).error || "No answer (" + x.status + ")";
    if (!r.ok) throw new Error((await why(r)) + ".");
    const id = (await r.json()).id;
    for (const t0 = Date.now(); Date.now() - t0 < 100000;) {
      await new Promise((ok) => setTimeout(ok, k === "links" ? 1200 : 400));
      const g = await fetch("/api/reach?id=" + id, { cache: "no-store" });
      if (g.status === 202) continue;
      if (g.ok) try { return await g.json(); } catch (e) { throw new Error("Its reply wasn't understood."); }
      const w = await why(g);
      if (w === "not found") return null;
      throw new Error(w + ".");
    }
    throw new Error("It took too long.");
  },
  async trace(codes) { // one trace packet there and back: { snr, back }, or null when none came back
    const r = await fetch("/api/trace", { method: "POST", headers: { "Content-Type": "application/json", "X-Hoptics": "1" }, body: JSON.stringify({ p: codes.join("") }) });
    if (!r.ok) throw new Error(((await r.json().catch(() => ({}))).error || "No answer (" + r.status + ")") + ".");
    for (const t0 = Date.now(); Date.now() - t0 < 33000;) {
      await new Promise((ok) => setTimeout(ok, 1500));
      const g = await fetch("/api/trace", { cache: "no-store" });
      if (!g.ok) continue;
      const t = await g.json();
      if (t.done) return { snr: t.snr, back: t.back };
      if (!t.busy) break;
    }
    return null;
  },
  update(file, progress) { return this.upload("/api/update", file, progress); },
  upload(url, file, progress) { // XHR: fetch has no upload progress
    return new Promise((done) => {
      const x = new XMLHttpRequest();
      x.open("POST", url);
      x.setRequestHeader("Content-Type", "application/octet-stream");
      x.setRequestHeader("X-Hoptics", "1");
      x.upload.onprogress = (e) => e.lengthComputable && progress(e.loaded / e.total);
      x.onload = () => { let j = {}; try { j = JSON.parse(x.responseText) || {}; } catch (e) { } done(x.status === 200 ? { ok: true, confirm: j.confirm === true } : { ok: false, status: x.status, error: j.error || "No answer (" + x.status + ")" }); };
      x.onerror = () => done({ ok: false, error: "The connection dropped" });
      x.send(file);
    });
  },
};

// ------------------------------------------------------------------ what the page knows
const S = {
  snap: null, chKeys: [], chKeySig: "", cv: 0, histEnd: 0, hist: null, lastUp: 0,
  packets: [], seenPk: new Map(), // newest first; seen: packet id -> entry (merges the internet's copies)
  rfSeq: 0, msgSeq: 0,
  rfLog: [], // every packet the radio heard or sent, copies too, newest last (Reach counts the copies)
  msgs: [], seenMsg: new Map(), // id -> the message, so a sent one can take new counts
  nodes: new Map(), // 12-hex key -> {key, name, type, lat, lon, last, hops, contact, fav}
  observers: new Map(), // observer name -> {key, n}
  netMin: new Map(), rfMin: new Map(), // unix minute -> count
  unread: new Map(), feedState: "off", feedCount: 0,
  beams: [], paused: false,
};
const me = () => (S.snap && S.snap.node) || {};
HxCharts.setMiles(inMiles);
const myPos = () => { const n = me(); return n.lat !== undefined && n.lat !== null ? { lat: n.lat, lon: n.lon } : null; };
// a path hash (1-3 bytes) or a key prefix: the node it is, or the likeliest (a repeater before anything else, then the
// nearest, then the latest heard) with guess set: certain only when 2 bytes or more fit one known node and no other
function nodeFor(prefix) {
  if (!prefix) return null;
  const all = [...S.nodes.values()].filter((n) => n.key.startsWith(prefix)), rep = all.filter((n) => n.type === 2 || n.type === 3), l = rep.length ? rep : all;
  if (!l.length) return null;
  const at = myPos(), far = (n) => { const d = at && n.lat !== undefined && n.lat !== null ? distKm(at, n) : NaN; return Number.isFinite(d) ? d : 1e6; };
  l.sort((a, b) => far(a) - far(b) || (b.last || 0) - (a.last || 0));
  return prefix.length >= 4 && all.length === 1 ? l[0] : { ...l[0], guess: true };
}
function namePills(box) { // "@[Name]", the MeshCore apps' way to name someone, drawn as @Name (text only)
  const w = document.createTreeWalker(box, NodeFilter.SHOW_TEXT), l = [];
  while (w.nextNode()) if (/@\[[^\]\n]{1,40}\]/.test(w.currentNode.data) && !w.currentNode.parentNode.closest("a")) l.push(w.currentNode);
  for (const t of l) t.replaceWith(...t.data.split(/(@\[[^\]\n]{1,40}\])/).filter(Boolean).map((p) => (/^@\[[^\]\n]{1,40}\]$/.test(p) ? el("span", "who", "@" + p.slice(2, -1)) : p)));
}
const hopName = (x) => { const n = nodeFor(x); return n && n.name ? n.name + (n.guess ? " ?" : "") : ""; };
function upsertNode(key, patch) {
  key = key.slice(0, 12);
  let n = S.nodes.get(key);
  if (!n) { n = { key, name: "", type: 0 }; S.nodes.set(key, n); }
  for (const k in patch) if (patch[k] !== undefined && patch[k] !== null && patch[k] !== "") n[k] = patch[k];
  return n;
}

// An advert the node passes on was heard by its radio and its signature checked there. One from the internet feed
// comes straight from the CoreScope server to this browser, so anyone feeding that server could make one up: the page
// checks its signature itself (#8). A forged one makes no node at all. One this browser can't check (no Ed25519 here)
// is marked "unverified". Either way an internet advert never changes the name or place of a node this radio heard
// or has as a contact, and an older one never replaces a newer, so a genuine advert replayed can't move a node back
function advertNode(p, src, t) {
  if (src !== "net") return putAdvert(p, "radio", t);
  advertCheck(p.pay).then((ok) => {
    if (ok === false) return; // forged, or not an advert at all
    putAdvert(p, ok ? "signed" : "unverified", t);
    UI.soon();
  });
}
function putAdvert(p, how, t) {
  const n = S.nodes.get(p.key.slice(0, 12)), vouched = n && (n.contact || n.signed === "radio");
  const stale = n && n.advTs && p.advTs <= n.advTs;
  if (how !== "radio" && (vouched || stale)) { if (!n.last || t > n.last) n.last = t; return; }
  upsertNode(p.key, { name: p.name, type: p.nodeType, lat: p.lat, lon: p.lon, last: t, advert: true, advTs: how === "radio" ? 0 : p.advTs,
    signed: how === "unverified" ? false : how, unverified: how === "unverified" });
}

function bump(map, t) { const m = Math.floor(t / 60); map.set(m, (map.get(m) || 0) + 1); if (map.size > 180) map.delete(Math.min(...map.keys())); }

function addPacket(p, src, extra) {
  // the same packet from the radio and from the internet is one entry: the internet's copies add observers
  const old = S.seenPk.get(p.id);
  if (old) {
    if (src === "net" && extra.obs && !old.obs.has(extra.obs)) { old.obs.add(extra.obs); old.fresh = Date.now(); }
    if (src === "rf" && old.src === "net") { old.src = "both"; Object.assign(old, extra); if (p.type === "ADVERT" && p.key) advertNode(p, "rf", old.t); }
    return old;
  }
  const { obs: oname, ...rest } = extra;
  const e = Object.assign({ src, fresh: Date.now() }, p, rest);
  e.obs = new Set(oname ? [oname] : []);
  S.packets.unshift(e);
  S.seenPk.set(p.id, e);
  if (S.packets.length > 600) S.seenPk.delete(S.packets.pop().id);
  bump(src === "rf" ? S.rfMin : S.netMin, e.t);
  if (p.type === "ADVERT" && p.key) advertNode(p, src, e.t);
  queueBeam(e);
  return e;
}
function addMsg(m) {
  const id = m.c + "|" + m.f + "|" + m.x + "|" + Math.round(m.t / 30);
  const had = S.seenMsg.get(id);
  if (had) { // the node sends a message of ours again when repeaters or observers heard it: only the counts are new
    if (m.me) { had.rp = m.rp; had.fh = m.fh; had.ob = m.ob; had.fail = m.fail; }
    return;
  }
  m.id = id; S.seenMsg.set(id, m);
  S.msgs.push(m);
  if (S.msgs.length > 800) S.seenMsg.delete(S.msgs.shift().id);
  if (!(UI.view === "messages" && UI.chan === m.c) && !m.old) S.unread.set(m.c, (S.unread.get(m.c) || 0) + 1);
}

// a fresh snapshot from the node
function takeSnapshot(d) {
  if (d.up < S.lastUp) { S.rfLog = []; S.cv = 0; S.rfSeq = 0; S.msgSeq = 0; S.histEnd = 0; } // the node restarted: its numbers did too
  S.lastUp = d.up || 0;
  if (d.hw) Object.assign(d.node, d.hw);
  if (d.cv !== undefined) S.cv = d.cv;
  if (d.hist) { S.hist = d.hist; S.histEnd = d.hist.end; }
  d.hist = S.hist || {};
  S.snap = d;
  const sig = (d.channels || []).map((c) => c.i + c.k).join(",");
  if (sig !== S.chKeySig) { S.chKeySig = sig; S.chKeys = channelKeys(d.channels || []); }
  for (const c of d.contacts || []) upsertNode(c.k, { name: c.n, type: c.t, hops: c.h, last: c.last, lat: c.lat, lon: c.lon, fav: c.fav, contact: true, unverified: false });
  const first = !S.rfSeq;
  for (const r of (d.packets || []).slice().sort((a, b) => a.s - b.s)) {
    if (r.s <= S.rfSeq) continue;
    S.rfSeq = r.s;
    if (r.id) { S.rfLog.push(r); if (S.rfLog.length > 800) S.rfLog.shift(); }
    addPacket({ id: r.id || "rf" + r.s, type: r.ty, flood: r.fl, path: r.p || [], hashSize: r.hs || 1, len: r.len, name: r.f, key: r.k, lat: r.lat, lon: r.lon, nodeType: r.nt },
      "rf", { t: r.t, rssi: r.rssi, snr: r.snr, mine: r.me, from: r.f, quiet: first });
  }
  for (const m of (d.msgs || []).slice().sort((a, b) => a.s - b.s)) {
    if (m.s <= S.msgSeq) continue;
    S.msgSeq = m.s;
    addMsg({ c: m.r ? "r:" + m.r : m.c, f: m.f, x: m.x, t: m.t, h: m.h, snr: m.snr, me: m.me, net: m.net, rp: m.rp, fh: m.fh, ob: m.ob, fail: m.fail, old: first });
  }
}

// ------------------------------------------------------------------ the live feed, straight from the browser
const Feed = {
  ws: null, url: "", backoff: 3000, timer: 0, sim: null, fails: 0, opened: false,
  want() { return store("feed") !== "0"; },
  // the region filter set on the node: only its observers' packets count. The node reads which observers those are
  // (the server's list is closed to other sites' pages); until it has, with its own feed on, nothing gets in here
  region: "", allow: new Set(), obsRaw: "",
  filter(f) {
    this.region = (f && f.region) || "";
    const raw = (this.region && f.obs) || "";
    if (raw === this.obsRaw) return;
    this.obsRaw = raw; this.allow = new Set(String(raw).toLowerCase().match(/[0-9a-f]{12}/g) || []);
  },
  allows(oid) { return !this.region || this.allow.has(oid.slice(0, 12).toLowerCase()); },
  start(url) {
    if (!this.want() || !url) { this.stop(); return; }
    if (this.url === url) return; // already on it: connected, waiting to retry, or refused
    this.stop(); this.url = url;
    if (DEMO) { this.sim = DEMO.feed((m) => this.onMsg(m)); S.feedState = "live"; return; }
    this.connect();
  },
  connect() {
    const url = this.url;
    let u = url.replace(/^https?:/, (m) => (m === "https:" ? "wss:" : "ws:"));
    if (!/^wss?:\/\//.test(u)) u = "wss://" + u;
    if (!/\/[^/]/.test(u.replace(/^wss?:\/\//, ""))) u = u.replace(/\/?$/, "/ws");
    S.feedState = "connecting"; UI.chips();
    try { this.ws = new WebSocket(u); } catch (e) { this.retry(); return; }
    this.ws.onopen = () => { S.feedState = "live"; this.backoff = 3000; this.fails = 0; this.opened = true; UI.chips(); };
    this.ws.onmessage = (e) => { try { this.onMsg(JSON.parse(e.data)); } catch (x) {} };
    this.ws.onclose = () => { this.ws = null; if (this.url) this.retry(); };
    this.ws.onerror = () => {}; // onclose follows and decides what to show
  },
  retry() {
    // a server that never once let this browser in (CoreScope turns away pages from other sites) is left alone,
    // instead of the chip flicking between Connecting and Internet down every few seconds
    if (++this.fails >= 3 && !this.opened) { S.feedState = "refused"; this.timer = 0; UI.chips(); return; }
    if (this.fails >= 2) { S.feedState = "failed"; UI.chips(); } // a single drop just reconnects ("Connecting")
    clearTimeout(this.timer);
    this.timer = setTimeout(() => { this.timer = 0; if (this.url) this.connect(); }, this.backoff); this.backoff = Math.min(this.backoff * 2, 120000);
  },
  stop() { this.url = ""; clearTimeout(this.timer); this.timer = 0; this.fails = 0; this.opened = false; this.backoff = 3000; if (this.ws) { this.ws.onclose = null; this.ws.close(); } this.ws = null; if (this.sim) this.sim.stop(); this.sim = null; S.feedState = "off"; },
  onMsg(j) {
    const pick = (o, k, d = 0) => { if (!o || typeof o !== "object" || d > 4) return undefined; if (k in o) return o[k]; for (const v of Object.values(o)) { const r = pick(v, k, d + 1); if (r !== undefined) return r; } };
    const raw = pick(j, "raw_hex");
    if (typeof raw !== "string" || raw.length < 4) return;
    const p = decodePacket(unhex(raw));
    if (!p) return;
    const obs = String(pick(j, "observer_name") || "").slice(0, 32), oid = String(pick(j, "observer_id") || "");
    if (!this.allows(oid)) return;
    if (obs && oid.length >= 12) { S.observers.set(obs, { key: oid.slice(0, 12).toLowerCase() }); upsertNode(oid, { observer: true }); }
    const snr = pick(j, "snr");
    S.feedCount++;
    const e = addPacket(p, "net", { t: nowS(), obs, snr: typeof snr === "number" ? snr : null });
    if (p.ct && e.obs.size === 1) {
      const m = decryptGroup(p, S.chKeys);
      if (m) addMsg({ c: m.ch, f: m.from, x: m.text, t: m.t || nowS(), net: true });
    }
    UI.soon();
  },
};

// a map's full-screen button; null where the browser has no full screen for a page (iPhone)
function fullBtn(host) {
  if (!document.fullscreenEnabled) return null;
  const b = el("button", "btn", "⛶"); b.type = "button"; b.title = "Full screen"; b.setAttribute("aria-label", "Full screen");
  b.onclick = () => (document.fullscreenElement === host ? document.exitFullscreen() : host.requestFullscreen()).catch(() => {});
  return b;
}
// ------------------------------------------------------------------ the map (OpenStreetMap tiles, canvas on top)
class SlippyMap {
  constructor(host, o) {
    this.o = Object.assign({ lat: 38.6, lon: -121.3, z: 10 }, o);
    this.host = host; host.classList.add("mapwrap"); host.replaceChildren();
    this.tl = el("div", "tiles"); this.cv = el("canvas"); host.append(this.tl, this.cv);
    this.att = el("div", "attrib"); this.att.append("© ", Object.assign(el("a", "", "OpenStreetMap"), { href: "https://www.openstreetmap.org/copyright", target: "_blank", rel: "noopener" }), " contributors");
    host.append(this.att);
    this.lat = this.o.lat; this.lon = this.o.lon; this.z = this.o.z; this.imgs = new Map();
    this.ptrs = new Map(); this.moved = false; this.anim = 0;
    const ctl = (e) => !!(e.target.closest && e.target.closest(".mapctl,.layers,.mapcard,.attrib,button,a,input")); // a press on these is theirs: capturing it would take their click
    host.addEventListener("pointerdown", (e) => { if (ctl(e)) return; host.setPointerCapture(e.pointerId); this.ptrs.set(e.pointerId, [e.clientX, e.clientY]); this.moved = false; this.pinch = null; });
    host.addEventListener("pointermove", (e) => {
      if (!this.ptrs.has(e.pointerId)) { if (this.o.onHover) { const r = host.getBoundingClientRect(); this.o.onHover(e.clientX - r.left, e.clientY - r.top); } return; }
      const prev = this.ptrs.get(e.pointerId); this.ptrs.set(e.pointerId, [e.clientX, e.clientY]);
      if (this.ptrs.size === 2) {
        const [a, b] = [...this.ptrs.values()], d = Math.hypot(a[0] - b[0], a[1] - b[1]);
        if (!this.pinch) this.pinch = d;
        else if (d / this.pinch > 1.6 || d / this.pinch < 0.62) { const r = host.getBoundingClientRect(); this.zoomAt(d > this.pinch ? 1 : -1, (a[0] + b[0]) / 2 - r.left, (a[1] + b[1]) / 2 - r.top); this.pinch = d; }
        this.moved = true; return;
      }
      const dx = e.clientX - prev[0], dy = e.clientY - prev[1];
      if (Math.abs(dx) + Math.abs(dy) > 0) { if (Math.hypot(dx, dy) > 1) this.moved = true; this.panBy(-dx, -dy); }
    });
    const up = (e) => {
      if (this.ptrs.size === 1 && !this.moved && this.o.onClick) { const r = host.getBoundingClientRect(); this.o.onClick(e.clientX - r.left, e.clientY - r.top); }
      this.ptrs.delete(e.pointerId);
    };
    host.addEventListener("pointerup", up); host.addEventListener("pointercancel", (e) => this.ptrs.delete(e.pointerId));
    host.addEventListener("wheel", (e) => { if (ctl(e)) return; e.preventDefault(); const r = host.getBoundingClientRect(); this.zoomAt(e.deltaY < 0 ? 1 : -1, e.clientX - r.left, e.clientY - r.top); }, { passive: false });
    host.addEventListener("dblclick", (e) => { if (ctl(e)) return; const r = host.getBoundingClientRect(); this.zoomAt(1, e.clientX - r.left, e.clientY - r.top); });
    new ResizeObserver(() => this.render()).observe(host);
  }
  world(lat, lon, z = this.z) {
    const n = 256 * 2 ** z, s = Math.sin(clamp(lat, -85, 85) * Math.PI / 180);
    return [((lon + 180) / 360) * n, (0.5 - Math.log((1 + s) / (1 - s)) / (4 * Math.PI)) * n];
  }
  unworld(x, y, z = this.z) {
    const n = 256 * 2 ** z, lon = (x / n) * 360 - 180, k = Math.PI - (2 * Math.PI * y) / n;
    return { lat: (180 / Math.PI) * Math.atan(Math.sinh(k)), lon };
  }
  size() { const r = this.host.getBoundingClientRect(); return [r.width, r.height]; }
  xy(lat, lon) { const [w, h] = this.size(), [cx, cy] = this.world(this.lat, this.lon), [x, y] = this.world(lat, lon); return [x - cx + w / 2, y - cy + h / 2]; }
  ll(x, y) { const [w, h] = this.size(), [cx, cy] = this.world(this.lat, this.lon); return this.unworld(cx + x - w / 2, cy + y - h / 2); }
  panBy(dx, dy) { const [cx, cy] = this.world(this.lat, this.lon), p = this.unworld(cx + dx, cy + dy); this.lat = p.lat; this.lon = p.lon; this.render(); }
  zoomAt(dz, x, y) {
    const z = clamp(this.z + dz, 3, 17); if (z === this.z) return;
    const p = this.ll(x, y); this.z = z;
    const [w, h] = this.size(), [px, py] = this.world(p.lat, p.lon), c = this.unworld(px - x + w / 2, py - y + h / 2);
    this.lat = c.lat; this.lon = c.lon; this.render();
  }
  view(lat, lon, z) { this.lat = lat; this.lon = lon; if (z) this.z = z; this.render(); }
  fit(pts, maxZ = 14) {
    if (!pts.length) return;
    const [w, h] = this.size();
    let z = maxZ;
    for (; z > 3; z--) {
      const xy = pts.map((p) => this.world(p.lat, p.lon, z)), xs = xy.map((p) => p[0]), ys = xy.map((p) => p[1]);
      if (Math.max(...xs) - Math.min(...xs) < w - 80 && Math.max(...ys) - Math.min(...ys) < h - 80) break;
    }
    const xy = pts.map((p) => this.world(p.lat, p.lon, z)), cx = (Math.min(...xy.map((p) => p[0])) + Math.max(...xy.map((p) => p[0]))) / 2, cy = (Math.min(...xy.map((p) => p[1])) + Math.max(...xy.map((p) => p[1]))) / 2;
    const c = this.unworld(cx, cy, z); this.view(c.lat, c.lon, z);
  }
  render() {
    if (this.raf) return;
    this.raf = requestAnimationFrame(() => { this.raf = 0; this.paint(); });
  }
  paint() {
    const [w, h] = this.size(); if (!w) return;
    const [cx, cy] = this.world(this.lat, this.lon), z = this.z, n = 2 ** z;
    const x0 = Math.floor((cx - w / 2) / 256), x1 = Math.floor((cx + w / 2) / 256), y0 = Math.max(0, Math.floor((cy - h / 2) / 256)), y1 = Math.min(n - 1, Math.floor((cy + h / 2) / 256));
    const want = new Set();
    for (let ty = y0; ty <= y1; ty++) for (let tx = x0; tx <= x1; tx++) {
      const wx = ((tx % n) + n) % n, k = `${z}/${tx}/${ty}`;
      want.add(k);
      let im = this.imgs.get(k);
      if (!im) {
        im = new Image(); im.decoding = "async"; im.alt = ""; im.referrerPolicy = "strict-origin-when-cross-origin";
        im.onload = () => im.classList.add("ok");
        im.src = `https://tile.openstreetmap.org/${z}/${wx}/${ty}.png`;
        this.imgs.set(k, im); this.tl.append(im);
      }
      im.style.transform = `translate(${Math.round(tx * 256 - cx + w / 2)}px,${Math.round(ty * 256 - cy + h / 2)}px)`;
    }
    for (const [k, im] of this.imgs) if (!want.has(k)) { im.remove(); this.imgs.delete(k); }
    this.overlay();
  }
  overlay() { // only the canvas: markers and beams move, the tiles don't
    const [w, h] = this.size(); if (!w) return;
    const [g] = fitCanvas(this.cv, h);
    g.clearRect(0, 0, w, h);
    if (this.o.onDraw) this.o.onDraw(g, this, w, h);
  }
}

// ------------------------------------------------------------------ beams: a packet's hops drawn as light along the path
function queueBeam(e) {
  if (e.quiet) return;
  S.beams.push({ e, t0: performance.now() });
  if (S.beams.length > 60) S.beams.shift();
  if (UI.view === "map" && UI.map) UI.map.render();
}
function beamPoints(e) {
  const pts = [];
  if (e.type === "ADVERT" && e.lat !== undefined) pts.push({ lat: e.lat, lon: e.lon });
  for (const h of e.path || []) { const n = nodeFor(h); if (n && n.lat !== undefined) pts.push(n); }
  let end = null;
  if (e.src !== "net") end = myPos();
  else if (e.obs.size) { const o = S.observers.get([...e.obs][0]); const n = o && nodeFor(o.key); if (n && n.lat !== undefined) end = n; }
  if (end) pts.push(end);
  return pts.filter((p, i) => !i || p.lat !== pts[i - 1].lat || p.lon !== pts[i - 1].lon);
}

// ------------------------------------------------------------------ the page
const ICON = {
  overview: "M3 13h8V3H3zm0 8h8v-6H3zm10 0h8V11h-8zm0-18v6h8V3z",
  live: "M2 12h3l3-8 4 16 3-8h7",
  map: "M9 4 3 6v14l6-2 6 2 6-2V4l-6 2zm0 0v14m6-12v14",
  messages: "M4 4h16v12H8l-4 4z",
  los: "M3 20 9 9l4 6 3-4 5 9zM16 4l5 3",
  nodes: "M12 3a3 3 0 1 1 0 6 3 3 0 0 1 0-6zM5 15a3 3 0 1 1 0 6 3 3 0 0 1 0-6zm14 0a3 3 0 1 1 0 6 3 3 0 0 1 0-6zM12 9v3m0 0-5 4m5-4 5 4",
  device: "M7 3h10v18H7zM10 18h4",
  files: "M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z",
  site: "M3 12h3l2-5 3 10 2-7 2 4h6M4 20h16",
  team: "M8 11a3 3 0 1 0 0-6 3 3 0 0 0 0 6zm8 0a3 3 0 1 0 0-6 3 3 0 0 0 0 6zM2 20c0-3 3-5 6-5s6 2 6 5m-2-4.6c1-.3 2-.4 4-.4 3 0 6 2 6 5",
  reach: "M12 12h.01M8.5 15.5a5 5 0 0 1 0-7m7 0a5 5 0 0 1 0 7M5.6 18.4a9 9 0 0 1 0-12.8m12.8 0a9 9 0 0 1 0 12.8",
  manage: "M12 8a4 4 0 1 1 0 8 4 4 0 0 1 0-8zm0-6v3m0 14v3M2 12h3m14 0h3M5 5l2 2m10 10 2 2M5 19l2-2M17 7l2-2",
};
const VIEWS = [["overview", "Overview"], ["live", "Live"], ["map", "Map"], ["messages", "Messages"], ["reach", "Reach"], ["los", "Line of sight"], ["nodes", "Nodes"], ["manage", "Manage"], ["team", "Chasqui"], ["device", "Device"], ["site", "Site check"], ["files", "Files"]];
function svgIcon(d) {
  const s = document.createElementNS("http://www.w3.org/2000/svg", "svg");
  s.setAttribute("viewBox", "0 0 24 24"); s.setAttribute("fill", "none"); s.setAttribute("stroke", "currentColor"); s.setAttribute("stroke-width", "1.8"); s.setAttribute("stroke-linecap", "round"); s.setAttribute("stroke-linejoin", "round");
  const p = document.createElementNS("http://www.w3.org/2000/svg", "path"); p.setAttribute("d", d); s.append(p); return s;
}
function toast(t) { const e = $("toast"); e.textContent = t; e.classList.add("on"); clearTimeout(toast.t); toast.t = setTimeout(() => e.classList.remove("on"), 2600); }

const UI = {
  view: "overview", chan: 0, built: new Set(), soonT: 0, map: null,
  soon() { if (this.soonT) return; this.soonT = setTimeout(() => { this.soonT = 0; this.render(); }, 400); },
  go(v) {
    if (!VIEWS.some((x) => x[0] === v)) v = "overview";
    this.view = v;
    document.querySelectorAll("nav button").forEach((b) => { b.classList.toggle("on", b.dataset.v === v); if (b.dataset.v === v && b.scrollIntoView) b.scrollIntoView({ block: "nearest", inline: "nearest" }); }); // a phone's tab bar scrolls: keep this tab in sight
    document.querySelectorAll(".view").forEach((s) => s.classList.toggle("on", s.id === "v-" + v));
    if (location.hash !== "#" + v) history.replaceState(null, "", "#" + v);
    if (!this.built.has(v)) { this.built.add(v); V[v].build(); }
    if (v === "messages") S.unread.delete(this.chan);
    if (V.reach.ui) V.reach.ui[v === "reach" ? "show" : "hide"]();
    this.render();
    if (v === "map" && this.map) this.map.render();
    HxScene.pause(v === "map"); // the map covers it: no drawing behind it
  },
  render() { if (!S.snap) return; this.chips(); this.badges(); const v = V[this.view]; if (v && this.built.has(this.view)) v.render(); },
  chips() {
    const n = me(), c = $("chips"); if (!c) return;
    c.replaceChildren();
    const chip = (cls, text, opt) => { const e = el("span", "chip " + cls + (opt ? " opt" : "")); e.append(el("i"), ...[].concat(text)); c.append(e); };
    const more = (t) => el("span", "hide-s", t); // left out on a phone, where the top bar has no room for it
    if (n.batt) chip(n.batt.pct >= 101 ? "ok" : n.batt.pct > 30 ? "ok" : n.batt.pct > 15 ? "warn" : "bad", n.batt.pct >= 101 ? ["USB", more("power")] : n.batt.pct >= 0 ? [n.batt.pct + "%", more((n.batt.mv / 1000).toFixed(2) + " V")] : (n.batt.mv / 1000).toFixed(2) + " V");
    if (S.feedState !== "refused") // a server that turns browsers away is a lasting fact (Settings says so), not an alarm
      chip(S.feedState === "live" ? "ok" : S.feedState === "off" ? "" : S.feedState === "connecting" ? "warn" : "bad", S.feedState === "live" ? "Internet live" : S.feedState === "off" ? "Internet off" : S.feedState === "connecting" ? "Connecting" : "Internet down", true);
    if (Poll.fails > 3) chip("bad", [more("Node not answering,"), "retrying"]);
    if (n.rssi) chip(n.rssi > -67 ? "ok" : n.rssi > -78 ? "warn" : "bad", "Wi-Fi " + n.rssi + " dBm", true);
    $("hdrName").textContent = n.name || "Hoptics-MC";
    const r = S.snap.radio || {};
    $("hdrSub").textContent = [n.board, r.freq ? r.freq.toFixed(3) + " MHz" : "", r.sf ? "SF" + r.sf + " BW" + r.bw : ""].filter(Boolean).join("  ·  ");
  },
  badges() {
    const total = [...S.unread.values()].reduce((a, b) => a + b, 0), b = $("msgBadge");
    if (b) { b.textContent = total; b.classList.toggle("hidden", !total); }
  },
};

// ---- team pins begin (harness/web/teammap_test.js)
const CHQ_COL = ["--green", "--cyan", "--amber", "--red", "--muted", "--blue", "--blue", "--blue"], CHQ_MK = ["Rally point", "Hazard", "Water", "Medical", "Checkpoint", "Note"];
// a stranger's text for the map: one line, no control characters or ones that turn the text around, cut to length
const pinText = (s, n) => (typeof s === "string" ? [...s.replace(/[\u0000-\u001f\u007f-\u009f\u061c\u200e\u200f\u2028-\u202e\u2066-\u2069]/g, " ")].slice(0, n).join("").trim() : "");
// the teammates and markers in an answer from /api/chq that have a real position, the ones who need help last (on top)
function teamPins(d, now) {
  if (!d || d.on !== true) return [];
  const at = (p) => (Array.isArray(p) && Number.isFinite(p[0]) && Number.isFinite(p[1]) && Math.abs(p[0]) <= 90 && Math.abs(p[1]) <= 180 && (p[0] || p[1]) ? { lat: p[0], lon: p[1] } : null);
  const when = (x) => (Number.isFinite(x) && x >= 0 ? now - x : 0), out = [];
  for (const m of (Array.isArray(d.marks) ? d.marks : []).slice(0, 64)) {
    const p = m && at(m.pos); if (!p) continue;
    const kind = CHQ_MK[Number.isInteger(m.k) ? m.k : 5] || "Note", label = pinText(m.l, 24), by = m.mine === true ? "you" : pinText(m.o, 32);
    out.push({ pin: "m|" + m.o + "|" + m.id, mark: true, ...p, name: label ? kind + ": " + label : kind, sub: kind, col: "--violet", by, old: m.old === true, seen: when(m.age) });
  }
  const run = [];
  for (const u of (Array.isArray(d.runners) ? d.runners : []).slice(0, 64)) {
    const p = u && at(u.pos); if (!p) continue;
    const st = Number.isInteger(u.st) && u.st >= 0 && u.st < CHQ_COL.length ? u.st : -1, help = u.help === true;
    run.push({ pin: "r|" + u.n, ...p, name: pinText(u.n, 32) || "?", sub: help ? "NEEDS HELP" : (Array.isArray(d.st) && pinText(d.st[st], 16)) || "Teammate", col: CHQ_COL[st] || "--muted", help,
      note: pinText(u.note, 48), hops: Number.isInteger(u.hops) && u.hops >= 0 ? u.hops : -1, seen: when(u.age), posAt: when(u.page) });
  }
  return out.concat(run.sort((a, b) => a.help - b.help));
}
// ---- team pins end

// ------------------------------------------------------------------ views
const V = {};
const card = (title, cls, extra) => { const c = el("section", "card " + (cls || "")); const h = el("h3"); h.append(title); if (extra) { h.append(el("span", "grow")); h.append(extra); } c.append(h); return c; };
// chart styles from Hoptics Scope (charts.js, shared with the Hoptics dashboard): a card keeps its classic chart and
// offers the others; the pick is kept per card in this browser. A style is rebuilt only when its data changes, so
// hovering a chart isn't interrupted by the refresh.
const STY = [];
function styleCard(c, classic, key, styles, build, sig) {
  const e = { sig, at: "" }, h = c.querySelector("h3");
  e.st = HxCharts.styled(key, classic ? [["classic", "Classic"], ...styles] : styles, (s) => {
    if (classic) classic.hidden = s !== "classic";
    if (s === "classic") { setTimeout(() => charts.forEach((x) => x.draw()), 0); return el("span"); }
    e.at = sig(); return build(s);
  });
  if (!h.querySelector(".grow")) h.append(el("span", "grow"));
  h.append(e.st.seg); c.append(e.st.body); STY.push(e); return e;
}
function refreshStyled() { for (const e of STY) { if (e.st.style === "classic") continue; const g = e.sig(); if (g !== e.at) { e.st.redraw(); e.at = g; } } }
function restyle() { for (const e of STY) if (e.st.style !== "classic") { e.at = ""; e.st.redraw(); } }
function seg(opts, cur, on) { const s = el("div", "seg"); for (const [v, t] of opts) { const b = el("button", v === cur ? "on" : "", t); b.onclick = () => { s.querySelectorAll("button").forEach((x) => x.classList.toggle("on", x === b)); on(v); }; s.append(b); } return s; }
const lastHour = () => S.packets.filter((p) => nowS() - p.t < 3600);

V.overview = {
  range: "30m", envSig: "",
  build() {
    const v = $("v-overview");
    const tiles = el("div", "tiles"); tiles.id = "ovTiles";
    const T = (id, k, c) => { const t = el("div", "tile"); t.style.setProperty("--c", css(c)); t.append(el("div", "k", k), Object.assign(el("div", "v", "-"), { id: id + "V" }), Object.assign(el("div", "s", ""), { id: id + "S" }), Object.assign(el("canvas"), { id: id + "C" })); tiles.append(t); };
    T("tNodes", "Nodes heard", "--cyan"); T("tRate", "Packets / min", "--green"); T("tNoise", "Noise floor", "--violet"); T("tBatt", "Battery", "--amber"); T("tAir", "Airtime sent", "--pink");
    const grid = el("div", "grid"); grid.style.marginTop = "14px";
    const tr = card("Traffic", "c8", seg([["30m", "30 min"], ["24h", "24 h"]], this.range, (r) => { this.range = r; this.render(); }));
    const trBox = tr.appendChild(el("div"));
    this.traffic = new Chart(trBox, { height: 220, type: "bar", stacked: true, unit: "" });
    this.trS = []; this.trSig = "";
    styleCard(tr, trBox, "mctraffic", [["stack", "Stacked"], ["lines", "Lines"]], (s) => HxCharts.timeChart(this.trS, { stack: s === "stack", height: 220, fmt: (v) => HxCharts.num(v) }), () => this.trSig);
    const mix = card("Packet types", "c4", el("span", "dim", "last hour"));
    const mixBox = mix.appendChild(el("div"));
    this.mix = new Donut(mixBox, { size: 160, label: "packets" });
    this.mixItems = []; this.mixSig = "";
    styleCard(mix, mixBox, "mcmix", [["bars", "Bars"]], () => HxCharts.bars(this.mixItems.map((x) => ({ label: x.n, value: x.v, tone: x.c, onClick: () => UI.go("live") }))), () => this.mixSig);
    const sig = card("Signal of packets this radio heard", "c6");
    this.sig = new Chart(sig.appendChild(el("div")), { height: 230, type: "scatter", xTime: false, unit: " dB", xFmt: (x) => Math.round(x) + " dBm", yFmt: (y) => fmtNum(y), legend: true,
      tipRows: (p) => [["RSSI", Math.round(p[0]) + " dBm"], ["SNR", p[1].toFixed(1) + " dB"]] });
    const hops = card("Hops travelled", "c3");
    this.hops = new Chart(hops.appendChild(el("div")), { height: 230, type: "bar", xTime: false, unit: " packets", xFmt: (x) => (x >= 8 ? "8+" : x === 0 ? "direct" : x + " hop" + (x > 1 ? "s" : "")), legend: false });
    const busy = card("Busiest repeaters", "c3", el("span", "dim", "last hour"));
    this.busy = busy.appendChild(el("div"));
    const noise = card("Noise floor and signal, 24 h", "c8");
    this.noise = new Chart(noise.appendChild(el("div")), { height: 200, type: "line", unit: " dBm" });
    const rm = card("Latest messages", "c4", Object.assign(el("button", "btn sm", "Open"), { onclick: () => UI.go("messages") }));
    this.recent = rm.appendChild(el("div"));
    this.envCard = card("Sensors on this radio", "c4", el("span", "dim", "every 30 s"));
    this.env = this.envCard.appendChild(el("div")); this.envCard.hidden = true;
    // nodes around this radio, as a honeycomb or on a radar: coloured by how recently each was heard
    const near = card("Nodes around this radio", "c12", el("span", "dim hide-s", "heard in the last 24 h"));
    const AGE = { good: "Heard in the last hour", warn: "In the last 6 hours", bad: "In the last 24 hours" };
    const nearList = () => {
      const now = nowS(), me = myPos();
      return [...S.nodes.values()].filter((n) => n.last && now - n.last < 86400).sort((a, b) => b.last - a.last).slice(0, 200).map((n) => {
        const age = now - n.last, tone = age < 3600 ? "good" : age < 21600 ? "warn" : "bad", name = n.name || n.key.slice(0, 8).toUpperCase();
        const rows = [["Heard", ago(n.last)], ...(n.hops >= 0 ? [["Hops", n.hops === 0 ? "direct" : String(n.hops)]] : [])];
        return { name, tone, rows, sub: rows, big: n.type === 2, halo: n.contact, ...HxCharts.place(me, n), onClick: () => UI.go("nodes") };
      });
    };
    styleCard(near, null, "mcnear", [["honey", "Honeycomb"], ["radar", "Radar"]], (s) => s === "radar"
      ? HxCharts.radar(nearList(), { size: 380, sweep: !matchMedia("(prefers-reduced-motion: reduce)").matches })
      : HxCharts.honeycomb(nearList(), { words: AGE, cols: 20 }),
    () => { const now = Math.floor(nowS() / 60), p = myPos(); let k = 0, c = 0; for (const n of S.nodes.values()) if (n.last && nowS() - n.last < 86400) { c++; k += n.last; } return c + ":" + k + ":" + now + ":" + (p ? p.lat + "," + p.lon : ""); });
    grid.append(tr, mix, sig, hops, busy, noise, rm, this.envCard, near);
    v.append(tiles, grid);
  },
  render() {
    { // the radio's own sensors (temperature, humidity, pressure...): text the node made, shown as text
      const env = (S.snap && S.snap.env) || [], sig = env.join("\n");
      if (sig !== this.envSig) {
        this.envSig = sig; this.envCard.hidden = !env.length; this.env.replaceChildren();
        for (const l of env) { const i = l.indexOf(": "), r = el("div"); r.style.cssText = "display:flex;justify-content:space-between;gap:12px;padding:6px 0;border-bottom:1px solid var(--line)";
          r.append(el("span", "muted", i > 0 ? l.slice(0, i) : l), el("b", "", i > 0 ? l.slice(i + 2) : "")); this.env.append(r); }
      }
    }
    const d = S.snap, now = nowS(), st = d.stats || {}, h = d.hist || {};
    const heard = [...S.nodes.values()].filter((n) => n.last && now - n.last < 86400).length;
    $("tNodesV").textContent = heard; $("tNodesS").textContent = "in 24 h · " + S.nodes.size + " known";
    const m = Math.floor(now / 60), rf = d.perMin ? d.perMin[d.perMin.length - 1] || 0 : S.rfMin.get(m) || 0, net = S.netMin.get(m - 1) || 0;
    $("tRateV").replaceChildren(String(rf), el("small", "", net ? "+" + net + " net" : "")); $("tRateS").textContent = (st.rx || 0) + " heard · " + (st.tx || 0) + " sent";
    $("tNoiseV").replaceChildren(st.noise ? String(st.noise) : "-", el("small", "", "dBm")); $("tNoiseS").textContent = st.noise ? noiseWord(st.noise, (S.snap.radio || {}).bw, (S.snap.radio || {}).floor) : "measuring";
    const b = d.node.batt || {};
    $("tBattV").replaceChildren(b.pct >= 101 ? "USB" : b.pct >= 0 ? String(b.pct) : "-", el("small", "", b.pct >= 0 && b.pct < 101 ? "%" : "")); $("tBattS").textContent = b.mv ? (b.mv / 1000).toFixed(2) + " V" : "";
    const air = d.up ? (st.airTxS || 0) / d.up * 100 : 0;
    $("tAirV").replaceChildren(air.toFixed(air < 10 ? 2 : 1), el("small", "", "%")); $("tAirS").textContent = Math.round((st.airTxS || 0) / 60) + " min since start";
    sparkline($("tNodesC"), (h.nodes || []).slice(-72), "--cyan"); sparkline($("tRateC"), (h.rx || []).slice(-72), "--green");
    sparkline($("tNoiseC"), (h.noise || []).slice(-72), "--violet"); sparkline($("tBattC"), (h.batt || []).slice(-72), "--amber"); sparkline($("tAirC"), (h.tx || []).slice(-72), "--pink");
    // traffic
    if (this.range === "30m") {
      const rfS = [], netS = [], pm = d.perMin || [];
      for (let i = 0; i < 30; i++) { const mm = m - 29 + i; rfS.push([mm * 60, pm.length === 30 ? pm[i] : S.rfMin.get(mm) || 0]); netS.push([mm * 60, S.netMin.get(mm) || 0]); }
      this.traffic.set([{ name: "This radio", color: "--cyan", data: rfS }, { name: "Internet (other observers)", color: "--violet", data: netS }], { type: "bar", stacked: true, unit: "" });
      this.trS = [{ name: "This radio", color: "--cyan", points: rfS }, { name: "Internet (other observers)", color: "--violet", points: netS }];
    } else {
      const step = h.step || 300, end = h.end || now, n = (h.rx || []).length, rx = [], tx = [];
      for (let i = 0; i < n; i++) { const t = end - (n - 1 - i) * step; rx.push([t, h.rx[i]]); tx.push([t, (h.tx || [])[i] || 0]); }
      this.traffic.set([{ name: "Heard", color: "--cyan", data: rx }, { name: "Sent", color: "--pink", data: tx }], { type: "area", stacked: false, unit: " / 5 min" });
      this.trS = [{ name: "Heard", color: "--cyan", points: rx }, { name: "Sent", color: "--pink", points: tx }];
    }
    this.trSig = this.range + ":" + this.trS.map((x) => x.points.map((q) => q[1]).join(",")).join("|");
    // mix
    const cnt = {};
    for (const p of lastHour()) cnt[p.type] = (cnt[p.type] || 0) + 1;
    this.mixItems = Object.entries(cnt).sort((a, b) => b[1] - a[1]).map(([t, v]) => ({ n: PT_NAME[t] || t, v, c: PT_COLOR[t] || "--muted" }));
    this.mix.set(this.mixItems); this.mixSig = JSON.stringify(this.mixItems);
    // signal scatter by type
    const by = {};
    for (const p of S.packets) if (p.src !== "net" && p.rssi && p.snr !== null && p.snr !== undefined) { (by[p.type] = by[p.type] || []).push([p.rssi, p.snr, (p.from || PT_NAME[p.type] || p.type) + "  ·  " + clock(p.t)]); if (Object.values(by).flat().length > 300) break; }
    this.sig.set(Object.entries(by).map(([t, data]) => ({ name: PT_NAME[t] || t, color: PT_COLOR[t] || "--muted", data })));
    // hops
    const hc = new Array(9).fill(0);
    for (const p of lastHour()) if (p.flood) hc[Math.min(8, p.path.length)]++;
    this.hops.set([{ name: "Packets", color: "--green", data: hc.map((v, i) => [i, v]) }]);
    // busiest repeaters
    const rep = new Map();
    for (const p of lastHour()) for (const x of p.path) rep.set(x, (rep.get(x) || 0) + 1);
    hbars(this.busy, [...rep.entries()].sort((a, b) => b[1] - a[1]).slice(0, 7).map(([x, v]) => { return { n: hopName(x) || x.toUpperCase(), v, c: "--green", title: x }; }), "--green");
    // noise 24 h
    const step = h.step || 300, end = h.end || now, nz = [], rs = [];
    (h.noise || []).forEach((v, i, a) => nz.push([end - (a.length - 1 - i) * step, v || null]));
    (h.rssi || []).forEach((v, i, a) => rs.push([end - (a.length - 1 - i) * step, v || null]));
    this.noise.set([{ name: "Noise floor", color: "--violet", data: nz }, { name: "Average signal heard", color: "--cyan", data: rs }]);
    // messages
    this.recent.replaceChildren();
    const last = S.msgs.slice(-5).reverse();
    if (!last.length) this.recent.append(el("div", "empty", "No channel messages yet"));
    for (const x of last) {
      const r = el("div", "who"); r.style.cssText = "margin:8px 0;align-items:flex-start";
      const t = el("div"); t.style.minWidth = "0";
      const top = el("div"); top.style.cssText = "display:flex;gap:6px;align-items:center;font-size:12px";
      top.append(el("b", "", x.f || "?"), el("span", "dim", chanName(x.c) + " · " + ago(x.t)));
      if (x.net) top.append(el("span", "tag net", "internet"));
      const tx = el("div", "", x.x); tx.style.cssText = "overflow:hidden;text-overflow:ellipsis;white-space:nowrap";
      t.append(top, tx); r.append(avatar(x.f, x.f), t); this.recent.append(r);
    }
    refreshStyled();
  },
};
function chanName(i) {
  if (typeof i === "string" && i.startsWith("r:")) { const n = S.nodes.get(i.slice(2)); return (n && n.name) || "Room " + i.slice(2, 8).toUpperCase(); }
  const c = (S.snap.channels || []).find((x) => x.i === i); return c ? c.n : "Channel " + i;
}
// room servers to list with the channels: ones with posts here, and the one logged in to on the Manage page
function roomChats() {
  const keys = new Set(S.msgs.filter((m) => typeof m.c === "string").map((m) => m.c));
  const rs = V.manage && V.manage.rs;
  if (rs && rs.on && rs.type === "room" && rs.state === "in") keys.add("r:" + rs.k);
  return [...keys].map((k) => ({ i: k, n: chanName(k), room: true }));
}

V.live = {
  src: "all", type: "", q: "", open: null,
  build() {
    const v = $("v-live"), c = card("Live traffic");
    const tb = el("div", "toolbar");
    tb.append(seg([["all", "All"], ["rf", "This radio"], ["net", "Internet"]], this.src, (s) => { this.src = s; this.render(); }));
    const types = el("div", "seg");
    for (const [t, n] of [["", "Any type"], ["ADVERT", "Adverts"], ["GROUP", "Channel"], ["TEXT", "Direct"], ["PATH", "Path"], ["TRACE", "Trace"]]) {
      const b = el("button", t === this.type ? "on" : "", n);
      b.onclick = () => { this.type = t; types.querySelectorAll("button").forEach((x) => x.classList.toggle("on", x === b)); this.render(); };
      types.append(b);
    }
    const q = el("input", "search"); q.placeholder = "Search name, path or observer"; q.oninput = () => { this.q = q.value.toLowerCase(); this.render(); };
    const pause = el("button", "btn sm", "Pause");
    pause.onclick = () => { S.paused = !S.paused; pause.textContent = S.paused ? "Resume" : "Pause"; pause.classList.toggle("on", S.paused); if (!S.paused) this.render(); };
    this.count = el("span", "dim");
    tb.append(types, q, pause, el("span", "grow"), this.count);
    const sc = el("div", "scroll"); sc.style.maxHeight = "calc(100vh - 250px)";
    const t = el("table", "tbl"), th = el("thead"), hr = el("tr");
    for (const [n, cls] of [["Type", ""], ["From", ""], ["Route", ""], ["Heard by", "hide-s"], ["Signal", "hide-s"], ["Time", ""]]) hr.append(el("th", cls, n));
    th.append(hr); this.tb = el("tbody"); t.append(th, this.tb); sc.append(t);
    c.append(tb, sc); v.append(c);
  },
  render() {
    if (S.paused) return;
    const q = this.q, rows = S.packets.filter((p) => (this.src === "all" || (this.src === "rf" ? p.src !== "net" : p.src !== "rf")) && (!this.type || p.type === this.type) &&
      (!q || (p.from || p.name || "").toLowerCase().includes(q) || p.path.join(" ").includes(q) || [...p.obs].join(" ").toLowerCase().includes(q))).slice(0, 200);
    this.count.textContent = rows.length + " shown";
    this.tb.replaceChildren();
    const now = Date.now();
    for (const p of rows) {
      const tr = el("tr", now - p.fresh < 1500 ? "new" : "");
      const pill = el("span", "pill", p.type); pill.style.setProperty("--c", ptColor(p.type));
      const td1 = el("td"); td1.append(pill);
      const who = el("div", "who"), name = p.from || p.name || (p.type === "ADVERT" && p.key ? p.key.slice(0, 8) : "");
      if (name) who.append(avatar(p.key || name, name), el("b", "", name)); else who.append(el("span", "dim", p.mine ? "this radio" : "-"));
      const td2 = el("td"); td2.append(who);
      const td3 = el("td"), hp = el("span", "hops");
      td3.append(el("span", "muted", (p.flood ? "flood " : "direct ") + p.path.length + " hop" + (p.path.length === 1 ? "" : "s") + " "));
      for (const x of p.path.slice(0, 5)) { const n = nodeFor(x), s = el("span", "", n && n.name ? n.name.slice(0, 10) + (n.guess ? " ?" : "") : x.toUpperCase()); s.title = x; hp.append(s); }
      if (p.path.length > 5) hp.append(el("span", "", "+" + (p.path.length - 5)));
      td3.append(hp);
      const td4 = el("td", "hide-s");
      if (p.src === "rf") td4.append(el("span", "tag", "this radio"));
      else { if (p.src === "both") td4.append(el("span", "tag", "this radio"), " "); const t = el("span", "tag net", p.obs.size + " observer" + (p.obs.size === 1 ? "" : "s")); t.title = [...p.obs].join(", "); td4.append(t); }
      const td5 = el("td", "hide-s mono", p.rssi ? p.rssi + " dBm / " + (p.snr > 0 ? "+" : "") + (p.snr || 0).toFixed(1) + " dB" : p.snr !== null && p.snr !== undefined ? "SNR " + p.snr.toFixed(1) : "-");
      const td6 = el("td", "muted", clock(p.t));
      tr.append(td1, td2, td3, td4, td5, td6);
      tr.onclick = () => { this.open = this.open === p.id ? null : p.id; this.render(); };
      this.tb.append(tr);
      if (this.open === p.id) {
        const dr = el("tr"), dd = el("td"); dd.colSpan = 6;
        const box = el("div", "detail");
        const kv = el("div", "kvlist");
        const add = (k, v) => kv.append(el("span", "", k), el("span", "", v));
        add("Type", PT_NAME[p.type] || p.type); add("Size", p.len + " bytes"); add("Route", (p.flood ? "Flood" : "Direct") + ", " + p.hashSize + "-byte hop hashes");
        add("Path", p.path.length ? p.path.map((x) => { const n = hopName(x); return x.toUpperCase() + (n ? " (" + n + ")" : ""); }).join(" → ") : "none");
        if (p.obs.size) add("Observers", [...p.obs].join(", "));
        if (p.lat !== undefined) add("Position", p.lat.toFixed(4) + ", " + p.lon.toFixed(4));
        box.append(kv); dd.append(box); dr.append(dd); this.tb.append(dr);
      }
    }
    if (!rows.length) { const tr = el("tr"), td = el("td", "empty", "Waiting for packets..."); td.colSpan = 6; tr.append(td); this.tb.append(tr); }
  },
};

V.map = {
  show: { rep: true, comp: true, room: true, team: true, beams: true, labels: true }, sel: null, fitted: false, pins: [],
  build() {
    const v = $("v-map"), host = el("div");
    v.append(host);
    this.m = UI.map = new SlippyMap(host, { onDraw: (g, m, w, h) => this.draw(g, m, w, h), onClick: (x, y) => this.click(x, y) });
    const ctl = el("div", "mapctl");
    const zin = el("button", "btn", "+"), zout = el("button", "btn", "−"), fit = el("button", "btn"), mine = el("button", "btn");
    fit.append(svgIcon("M4 9V4h5M20 9V4h-5M4 15v5h5M20 15v5h-5")); mine.append(svgIcon("M12 2v3m0 14v3M2 12h3m14 0h3M12 8a4 4 0 1 1 0 8 4 4 0 0 1 0-8z"));
    zin.onclick = () => { const [w, h] = this.m.size(); this.m.zoomAt(1, w / 2, h / 2); }; zout.onclick = () => { const [w, h] = this.m.size(); this.m.zoomAt(-1, w / 2, h / 2); };
    fit.onclick = () => this.fit(); mine.onclick = () => { const p = myPos(); if (p) this.m.view(p.lat, p.lon, Math.max(this.m.z, 12)); else toast("This node has no position yet"); };
    ctl.append(zin, zout, fit, mine); const full = fullBtn(host); if (full) ctl.append(full);
    this.putBtn = el("button", "btn hidden"); this.putBtn.append(svgIcon("M12 3l9 9-9 9-9-9z")); this.putBtn.title = "Place a team marker"; this.putBtn.onclick = () => this.put ? this.endPut() : this.startPut(5, ""); ctl.append(this.putBtn); // only while on a team
    const lay = el("details", "layers"), sum = el("summary", "", "Layers");
    lay.open = innerWidth > 720; lay.append(sum);
    for (const [k, n, c] of [["rep", "Repeaters", "--green"], ["comp", "Companions", "--blue"], ["room", "Rooms and sensors", "--violet"], ["team", "Team", "--amber"], ["beams", "Live beams", "--cyan"], ["labels", "Names", "--muted"]]) {
      const l = el("label"), cb = el("input"); cb.type = "checkbox"; cb.checked = this.show[k];
      cb.onchange = () => { this.show[k] = cb.checked; if (k === "team") { if (cb.checked) V.team.load(); this.setTeam(V.team.d); } this.m.render(); };
      const i = el("i"); i.style.background = css(c); l.append(cb, i, n); lay.append(l);
      if (k === "team") { this.teamRow = l; l.classList.add("hidden"); } // only while this radio is on a team
    }
    this.stats = el("div", "mapstats");
    this.cardEl = el("div", "mapcard hidden");
    host.append(ctl, lay, this.stats, this.cardEl);
    V.team.watch();
  },
  // the Chasqui team's answer: nothing is drawn off a team or with the layer off. An open teammate or marker follows it
  setTeam(d) {
    const off = !(d && d.on === true);
    this.teamRow.classList.toggle("hidden", off); this.putBtn.classList.toggle("hidden", off); if (off && this.put) this.endPut();
    this.pins = this.show.team ? teamPins(d, nowS()) : [];
    if (this.sel && this.sel.pin) { this.sel = this.pins.find((p) => p.pin === this.sel.pin) || null; if (this.sel) this.fillPin(); else this.cardEl.classList.add("hidden"); }
    if (UI.view === "map") this.m.render();
  },
  // a new team marker: click the map for its place (again to move it), then Send
  startPut(kind, label) {
    const c = this.cardEl, k = el("select"), l = el("input"), row = el("div"), send = el("button", "btn sm primary", "Send to the team"), no = el("button", "btn sm", "Cancel");
    CHQ_MK.forEach((t, i) => { const o = el("option", "", t); o.value = String(i); k.append(o); }); k.value = String(kind);
    l.maxLength = 24; l.placeholder = "Label (optional)"; l.autocomplete = "off"; l.value = label; k.style.width = l.style.width = "100%"; l.style.margin = "6px 0 8px"; row.style.cssText = "display:flex;gap:6px";
    const p = this.put = { lat: null, lon: null, at: el("div", "muted") };
    send.onclick = async () => { if (p.lat !== null && await V.team.act("mark", { n: Number(k.value), s: l.value, la: p.lat, lo: p.lon }) && this.put === p) this.endPut(); };
    no.onclick = () => this.endPut();
    row.append(send, no); c.replaceChildren(el("h4", "", "New marker"), p.at, k, l, row); c.classList.add("hidden");
    this.sel = null; this.putBtn.style.color = css("--amber"); this.m.render(); toast("Click the map where the marker goes");
  },
  endPut() { this.put = this.sel = null; this.putBtn.style.color = ""; this.cardEl.classList.add("hidden"); this.m.render(); },
  nodesShown() {
    return [...S.nodes.values()].filter((n) => n.lat !== undefined && n.lat !== null && (n.lat || n.lon) &&
      (n.type === 2 ? this.show.rep : n.type === 1 || !n.type ? this.show.comp : this.show.room));
  },
  fit() { // the recent nodes, leaving out the farthest few so one far-off node doesn't shrink everything
    let pts = this.nodesShown().filter((n) => !n.last || nowS() - n.last < 7 * 86400);
    const p = myPos();
    if (p && pts.length > 6) pts = pts.sort((a, b) => distKm(p, a) - distKm(p, b)).slice(0, Math.ceil(pts.length * 0.85));
    if (p) pts.push(p);
    if (pts.length) this.m.fit(pts);
  },
  render() {
    if (!this.fitted && S.snap) { this.fitted = true; const p = myPos(); if (p) this.m.view(p.lat, p.lon, 11); this.fit(); }
    this.stats.replaceChildren();
    const ns = this.nodesShown(), live = S.beams.filter((b) => performance.now() - b.t0 < 6000).length;
    for (const [c, t] of [["ok", ns.length + " on the map"], [live ? "ok" : "", live + " beams now"]]) { const e = el("span", "chip " + c); e.append(el("i"), t); this.stats.append(e); }
    this.m.render();
  },
  draw(g, m, w, h) {
    const now = nowS(), t = performance.now(), mp = myPos();
    // beams
    if (this.show.beams) {
      S.beams = S.beams.filter((b) => t - b.t0 < 6500);
      for (const b of S.beams) {
        const pts = beamPoints(b.e); if (pts.length < 2) continue;
        const xy = pts.map((p) => m.xy(p.lat, p.lon)), k = (t - b.t0) / 6500, col = ptColor(b.e.type);
        // segments light up one after another, then the whole route fades
        const segs = xy.length - 1, prog = Math.min(1, (t - b.t0) / 1800) * segs;
        g.lineCap = "round";
        for (let i = 0; i < segs; i++) {
          const f = clamp(prog - i, 0, 1); if (!f) break;
          const [x0, y0] = xy[i], [x1, y1] = xy[i + 1], x = x0 + (x1 - x0) * f, y = y0 + (y1 - y0) * f;
          g.globalAlpha = (1 - k) * 0.35; g.strokeStyle = col; g.lineWidth = 7; g.beginPath(); g.moveTo(x0, y0); g.lineTo(x, y); g.stroke();
          g.globalAlpha = 1 - k; g.lineWidth = 2.2; g.beginPath(); g.moveTo(x0, y0); g.lineTo(x, y); g.stroke();
          if (f < 1) { g.fillStyle = "#fff"; g.globalAlpha = 1 - k; g.beginPath(); g.arc(x, y, 3.5, 0, 7); g.fill(); }
        }
        const [sx, sy] = xy[0];
        g.globalAlpha = Math.max(0, 1 - k * 2.2); g.strokeStyle = col; g.lineWidth = 2; g.beginPath(); g.arc(sx, sy, 6 + k * 50, 0, 7); g.stroke();
        g.globalAlpha = 1;
      }
    }
    // nodes
    const label = this.show.labels && m.z >= 9, placed = [];
    g.font = "600 11px system-ui"; g.textBaseline = "middle";
    // repeaters and recent nodes first, so their names win where labels would overlap
    const order = this.nodesShown().sort((a, b) => (b.type === 2) - (a.type === 2) || (b.last || 0) - (a.last || 0));
    for (const n of order) {
      const [x, y] = m.xy(n.lat, n.lon); if (x < -20 || y < -20 || x > w + 20 || y > h + 20) continue;
      const old = !n.last || now - n.last > 86400 * 3;
      g.globalAlpha = old ? 0.45 : 1;
      const col = css(NT_COLOR[n.type] || "--muted");
      g.fillStyle = col; g.strokeStyle = css("--bg"); g.lineWidth = 2;
      g.beginPath();
      if (n.type === 2) { g.moveTo(x, y - 8); g.lineTo(x + 7, y + 5); g.lineTo(x - 7, y + 5); g.closePath(); }
      else if (n.type === 3 || n.type === 4) g.rect(x - 5.5, y - 5.5, 11, 11);
      else g.arc(x, y, 5.5, 0, 7);
      g.fill(); g.stroke();
      if (this.sel === n) { g.strokeStyle = css("--text"); g.lineWidth = 2; g.beginPath(); g.arc(x, y, 11, 0, 7); g.stroke(); }
      const tw = label && n.name ? g.measureText(n.name).width : 0, box = [x + 9, y - 9, x + 19 + tw, y + 9];
      if (tw && !placed.some((p) => box[0] < p[2] && box[2] > p[0] && box[1] < p[3] && box[3] > p[1])) {
        placed.push(box);
        g.fillStyle = css("--bar"); g.globalAlpha *= 0.85; g.beginPath(); g.roundRect ? g.roundRect(x + 9, y - 9, tw + 10, 18, 6) : g.rect(x + 9, y - 9, tw + 10, 18); g.fill();
        g.globalAlpha = old ? 0.45 : 1; g.fillStyle = css("--text"); g.fillText(n.name, x + 14, y + 0.5);
      }
    }
    g.globalAlpha = 1;
    if (mp) {
      const [x, y] = m.xy(mp.lat, mp.lon), pulse = (t % 2000) / 2000;
      g.fillStyle = css("--cyan"); g.globalAlpha = 0.25 * (1 - pulse); g.beginPath(); g.arc(x, y, 8 + pulse * 22, 0, 7); g.fill();
      g.globalAlpha = 1; g.shadowColor = g.fillStyle; g.shadowBlur = 14; g.beginPath(); g.arc(x, y, 7, 0, 7); g.fill(); g.shadowBlur = 0;
      g.strokeStyle = "#fff"; g.lineWidth = 2; g.stroke();
    }
    // the Chasqui team, on top: markers as diamonds, teammates in their status colour, a red ring round who needs help
    for (const p of this.pins) {
      const [x, y] = m.xy(p.lat, p.lon); if (x < -20 || y < -20 || x > w + 20 || y > h + 20) continue;
      const red = css("--red");
      g.globalAlpha = !p.mark && now - p.posAt > 900 && !p.help ? 0.55 : 1; // an old position
      g.fillStyle = css(p.col); g.strokeStyle = css("--bg"); g.lineWidth = 2; g.beginPath();
      if (p.mark) { g.moveTo(x, y - 8); g.lineTo(x + 8, y); g.lineTo(x, y + 8); g.lineTo(x - 8, y); g.closePath(); } else g.arc(x, y, 7, 0, 7);
      g.fill(); g.stroke();
      if (p.help) { g.strokeStyle = red; g.lineWidth = 3; g.beginPath(); g.arc(x, y, 12, 0, 7); g.stroke(); }
      if (this.sel === p) { g.strokeStyle = css("--text"); g.lineWidth = 2; g.beginPath(); g.arc(x, y, p.help ? 16 : 12, 0, 7); g.stroke(); }
      if (!p.help && !label) continue;
      const t2 = p.help ? p.name + " NEEDS HELP" : p.name, tw = g.measureText(t2).width, bx = x + (p.help ? 15 : 11);
      g.fillStyle = p.help ? red : css("--bar"); g.beginPath(); g.roundRect ? g.roundRect(bx, y - 9, tw + 10, 18, 6) : g.rect(bx, y - 9, tw + 10, 18); g.fill();
      g.fillStyle = p.help ? css("--bg") : css("--text"); g.fillText(t2, bx + 5, y + 0.5);
    }
    g.globalAlpha = 1;
    if (this.put && this.put.lat !== null) { // the new marker, not sent yet
      const [x, y] = m.xy(this.put.lat, this.put.lon);
      g.fillStyle = css("--amber"); g.strokeStyle = css("--text"); g.lineWidth = 2; g.beginPath(); g.moveTo(x, y - 9); g.lineTo(x + 9, y); g.lineTo(x, y + 9); g.lineTo(x - 9, y); g.closePath(); g.fill(); g.stroke();
    }
    if (this.sel) this.place();
    if (UI.view === "map" && (S.beams.length || mp) && !m.anim) m.anim = requestAnimationFrame(() => { m.anim = 0; m.overlay(); });
  },
  click(x, y) {
    if (this.put) {
      const at = this.m.ll(x, y), p = this.put;
      p.lat = Number(at.lat.toFixed(5)); p.lon = Number(((((at.lon + 180) % 360 + 360) % 360) - 180).toFixed(5)); // (the map goes on past the date line)
      p.at.textContent = p.lat.toFixed(5) + ", " + p.lon.toFixed(5);
      this.sel = p; this.cardEl.classList.remove("hidden"); this.m.render(); return;
    }
    let best = null, bd = 400;
    for (const n of this.nodesShown()) { const [nx, ny] = this.m.xy(n.lat, n.lon), d = (nx - x) ** 2 + (ny - y) ** 2; if (d < bd) { bd = d; best = n; } }
    for (const p of this.pins) { const [nx, ny] = this.m.xy(p.lat, p.lon), d = (nx - x) ** 2 + (ny - y) ** 2; if (d <= bd) { bd = d; best = p; } } // drawn on top, so they win
    this.sel = best;
    if (!best) { this.cardEl.classList.add("hidden"); this.m.render(); return; }
    const c = this.cardEl; c.replaceChildren(); c.classList.remove("hidden");
    if (best.pin) {
      const x = el("button", "btn sm", "Close"); x.onclick = () => { this.sel = null; c.classList.add("hidden"); this.m.render(); };
      this.pinEl = { h: el("h4"), s: el("div", "muted"), kv: el("div", "kv") };
      c.append(this.pinEl.h, this.pinEl.s, this.pinEl.kv, x); this.fillPin(); this.m.render(); return;
    }
    const hd = el("div", "who"); hd.append(avatar(best.key, best.name)); const tt = el("div"); tt.append(el("h4", "", best.name || best.key.toUpperCase()), el("div", "muted", (NT[best.type] || "Node") + (best.unverified ? " · unverified (internet only)" : ""))); hd.append(tt);
    const kv = el("div", "kv"), add = (k, v) => kv.append(el("span", "", k), el("span", "", v));
    add("Heard", best.last ? ago(best.last) + " ago" : "-"); if (best.hops !== undefined && best.hops !== null) add("Route", best.hops < 0 ? "flood" : best.hops === 0 ? "direct" : best.hops + " hops");
    const p = myPos(); if (p) { add("Distance", km(distKm(p, best))); add("Bearing", Math.round(bearing(p, best)) + "° " + compass(bearing(p, best))); }
    add("Key", best.key.toUpperCase());
    const bt = el("div"); bt.style.cssText = "display:flex;gap:6px";
    const los = el("button", "btn sm primary", "Line of sight"); los.onclick = () => { V.los.preset = { b: best.key }; UI.go("los"); };
    const close = el("button", "btn sm", "Close"); close.onclick = () => { this.sel = null; c.classList.add("hidden"); this.m.render(); };
    bt.append(los, close); c.append(hd, kv, bt); this.place();
  },
  fillPin() { // a teammate's or a marker's card: all text, never HTML
    const p = this.sel, e = this.pinEl, me = myPos(), age = (t) => { const a = ago(t); return t && a !== "now" ? a + " ago" : a; };
    e.h.textContent = p.name; e.s.textContent = p.mark ? "Team marker" : p.sub; e.s.style.color = p.help ? css("--red") : "";
    e.kv.replaceChildren();
    const add = (k, v) => e.kv.append(el("span", "", k), el("span", "", v));
    if (p.mark) { add("Kind", p.sub); add("Placed by", p.by || "?"); add("Age", p.old ? "from before the restart" : age(p.seen)); }
    else { add("Heard", age(p.seen)); add("Position", age(p.posAt)); add("Hops", p.hops < 0 ? "-" : p.hops === 0 ? "direct" : String(p.hops)); if (p.note) add("Note", p.note); }
    if (me) { add("Distance", km(distKm(me, p))); add("Bearing", Math.round(bearing(me, p)) + "° " + compass(bearing(me, p))); }
    this.place();
  },
  place() {
    const [x, y] = this.m.xy(this.sel.lat, this.sel.lon), [w, h] = this.m.size(), c = this.cardEl;
    c.style.left = clamp(x + 16, 8, w - 260) + "px"; c.style.top = clamp(y - 40, 8, h - (c.offsetHeight || 200) - 8) + "px";
  },
};

V.messages = {
  build() {
    const v = $("v-messages"), c = card("Channel messages", "", el("span", "dim hide-s", "Channels and room servers; sent from here, a message goes out from the node. Other direct messages stay on the radio."));
    const wrap = el("div", "chat"); this.list = el("div", "chans"); this.box = el("div", "msgs");
    const right = el("div"); right.style.cssText = "display:flex;flex-direction:column;min-width:0;min-height:0";
    const form = el("form"); form.style.cssText = "display:flex;gap:8px;padding:10px 0 0";
    this.input = el("input"); this.input.maxLength = 140; this.input.placeholder = "Message"; this.input.autocomplete = "off";
    this.input.style.cssText = "flex:1;min-width:0;background:var(--card2);border:1px solid var(--line);border-radius:10px;color:var(--text);padding:9px 12px;font:inherit";
    const go = el("button", "btn primary", "Send"); go.type = "submit";
    form.onsubmit = async (e) => {
      e.preventDefault();
      const text = this.input.value.trim(); if (!text) return;
      if (DEMO) { toast("Not in the demo"); return; }
      go.disabled = true;
      const r = await API.send(UI.chan, text);
      go.disabled = false;
      if (r.ok) { this.input.value = ""; this.scrolled = false; Poll.tick(); } else toast("Not sent: " + r.error);
      this.input.focus();
    };
    form.append(this.input, go);
    this.box.style.flex = "1"; right.append(this.box, form);
    // Reply on a message: the box starts with their @[Name] (one listener, so a re-drawn list can't lose the click)
    this.box.addEventListener("click", (e) => {
      const b = e.target.closest(".rep"); if (!b || !b.dataset.name) return;
      const v = withMention(this.input.value, b.dataset.name); this.input.value = v; this.input.focus(); this.input.setSelectionRange(v.length, v.length);
    });
    // joining a #hashtag channel (anyone who knows its name can read it, as in the MeshCore apps)
    const jf = el("form"); jf.style.cssText = "display:flex;gap:6px;padding:8px 0 0";
    const jn = el("input"); jn.placeholder = "#channel"; jn.maxLength = 30; jn.autocomplete = "off";
    jn.style.cssText = "flex:1;min-width:0;background:var(--card2);border:1px solid var(--line);border-radius:10px;color:var(--text);padding:7px 10px;font:inherit";
    const jb = el("button", "btn sm", "Join"); jb.type = "submit";
    jf.onsubmit = async (e) => {
      e.preventDefault();
      const name = jn.value.trim().toLowerCase(); if (!name) return;
      if (DEMO) { toast("Not in the demo"); return; }
      jb.disabled = true; const r = await API.join(name); jb.disabled = false;
      if (r.ok) { jn.value = ""; UI.chan = r.i; toast("Joined " + (name.startsWith("#") ? name : "#" + name)); Poll.tick(); } else toast("Not joined: " + r.error);
    };
    const rb = el("button", "btn sm", "Rooms"); rb.type = "button"; rb.title = "Log in to a room server to read and post";
    rb.onclick = () => V.manage.open(null, "room");
    jf.append(jn, jb, rb);
    const left = el("div"); left.style.cssText = "display:flex;flex-direction:column;min-width:0;min-height:0"; left.append(this.list, jf);
    wrap.append(left, right); c.append(wrap); v.append(c);
    // the reach log (as on Hoptics MT): every channel message sent from this node, how far it got, as a table and a CSV
    const csv = el("button", "btn sm", "Download CSV"); csv.onclick = () => this.csv();
    const vs = el("select"); vs.title = "Mark a sent message Verified when this many observers on the live feed heard it";
    vs.style.cssText = "background:var(--card2);border:1px solid var(--line);border-radius:10px;color:var(--text);padding:4px 8px;font:inherit;font-size:12px;margin-right:6px";
    for (const [v, t] of [[0, "Verified: off"], [1, "Verified at 1 observer"], [2, "Verified at 2 observers"], [3, "Verified at 3 observers"], [5, "Verified at 5 observers"]]) {
      const o = el("option", "", t); o.value = String(v); vs.append(o);
    }
    vs.value = String(verifyAt());
    vs.onchange = () => { store("verify", vs.value); this.sig = this.rsig = ""; this.render(); };
    const tools = el("span"); tools.append(vs, csv);
    const rc = card("Reach log", "", tools);
    rc.append(el("p", "muted", "Your channel messages: how many times this radio heard a repeater pass each one on, the most hops a copy had travelled, and the observers on the live feed that logged it. Repeaters out of this radio's earshot aren't counted. ✓ Verified means at least the chosen number of different observers logged it (needs the live feed on; the radio counts up to 8)."));
    const sc = el("div", "scroll"); sc.style.maxHeight = "320px";
    const t = el("table", "tbl"), th = el("thead"), hr = el("tr");
    for (const [n, cls] of [["Sent", ""], ["Channel", "hide-s"], ["Message", ""], ["Repeats", ""], ["Farthest", ""], ["Observers", "hide-s"]]) hr.append(el("th", cls, n));
    th.append(hr); this.rtb = el("tbody"); t.append(th, this.rtb); sc.append(t); rc.append(sc); v.append(rc);
  },
  sent() { return S.msgs.filter((m) => m.me).sort((a, b) => b.t - a.t); },
  renderReach() {
    const ms = this.sent();
    const sig = verifyAt() + ":" + ms.length + ":" + ms.map((m) => m.t + "." + (m.rp || 0) + "." + (m.fh || 0) + "." + (m.ob || 0)).join(",");
    if (sig === this.rsig) return;
    this.rsig = sig; this.rtb.replaceChildren();
    if (!ms.length) { const r = el("tr"), d = el("td", "dim", "Nothing sent yet: send a channel message and its reach shows here."); d.colSpan = 6; r.append(d); this.rtb.append(r); return; }
    for (const m of ms.slice(0, 200)) {
      const r = el("tr");
      r.append(el("td", "", ago(m.t)), el("td", "hide-s", chanName(m.c)), el("td", "", m.x.length > 60 ? m.x.slice(0, 60) + "…" : m.x),
        el("td", "", m.fail ? "not sent" : String(m.rp || 0)), el("td", "", m.rp ? m.fh + " hop" + (m.fh === 1 ? "" : "s") : "-"), el("td", "hide-s", String(m.ob || 0) + (verified(m) ? " ✓" : "")));
      this.rtb.append(r);
    }
  },
  // a spreadsheet of the log; a cell that starts like a formula is quoted so a spreadsheet won't run it
  csv() {
    const cell = (v) => { let s = String(v ?? ""); if (/^[=+\-@\t\r]/.test(s)) s = "'" + s; return '"' + s.replace(/"/g, '""') + '"'; };
    const rows = [["sent_utc", "channel", "message", "repeats", "farthest_hops", "observers", "verified", "not_sent"]];
    for (const m of this.sent()) rows.push([new Date(m.t * 1000).toISOString(), chanName(m.c), m.x, m.rp || 0, m.fh || 0, m.ob || 0, verified(m) ? 1 : 0, m.fail ? 1 : 0]);
    const a = el("a"); a.href = URL.createObjectURL(new Blob([rows.map((r) => r.map(cell).join(",")).join("\r\n") + "\r\n"], { type: "text/csv" }));
    a.download = "hoptics-mc-reach-" + new Date().toISOString().slice(0, 16).replace(/[:T]/g, "-") + ".csv"; a.click();
    setTimeout(() => URL.revokeObjectURL(a.href), 10000);
  },
  render() {
    const chans = (S.snap.channels || []).concat(roomChats());
    if (!chans.some((x) => x.i === UI.chan) && chans.length) UI.chan = chans[0].i;
    this.list.replaceChildren();
    for (const ch of chans) {
      const b = el("button", ch.i === UI.chan ? "on" : ""), u = S.unread.get(ch.i);
      const last = S.msgs.filter((m) => m.c === ch.i).slice(-1)[0];
      const t = el("div"); t.style.minWidth = "0"; t.append(el("div", "", ch.n)); const sub = el("div", "dim", last ? (last.f ? last.f + ": " : "") + last.x : ch.room ? "room server" : ch.k ? "no messages yet" : "private: stays on the radio"); sub.style.cssText = "font-size:12px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis;max-width:150px"; t.append(sub);
      b.append(el("span", "hash", ch.room ? "▣" : ch.n.startsWith("#") ? "#" : ch.n[0] || "?"), t);
      if (u) b.append(el("span", "u", String(u)));
      b.onclick = () => { UI.chan = ch.i; S.unread.delete(ch.i); UI.badges(); this.render(); };
      this.list.append(b);
    }
    const cur = chans.find((x) => x.i === UI.chan);
    this.input.placeholder = cur ? "Message " + cur.n : "Message";
    const ms = S.msgs.filter((m) => m.c === UI.chan).sort((a, b) => a.t - b.t);
    // the list is only re-drawn when what's in it changes: a button under the pointer stays put
    const sig = verifyAt() + ":" + UI.chan + ":" + ms.length + ":" + (ms.length ? ms[ms.length - 1].s + "/" + ms[ms.length - 1].t : "") + ":" + (me().name || "") +
      ":" + ms.filter((m) => m.me).map((m) => (m.rp || 0) + "." + (m.fh || 0) + "." + (m.ob || 0)).join(",");
    this.renderReach();
    if (sig === this.sig && this.box.childElementCount) return;
    this.sig = sig;
    const atEnd = this.box.scrollHeight - this.box.scrollTop - this.box.clientHeight < 60;
    this.box.replaceChildren();
    if (!ms.length) this.box.append(el("div", "empty", typeof UI.chan === "string" ? "No posts yet. The room sends them while this radio is logged in to it (Manage page)." : "No messages on this channel yet."));
    let day = "";
    for (const m of ms) {
      const d = new Date(m.t * 1000).toDateString();
      if (d !== day) { day = d; this.box.append(el("div", "daysep", new Date(m.t * 1000).toLocaleDateString([], { weekday: "long", month: "short", day: "numeric" }))); }
      const r = el("div", "m" + (m.me ? " mine" : "")), bub = el("div", "bub"), meta = el("div", "meta");
      const nm = el("b", "", m.me ? "You" : m.f || "?"); nm.style.color = keyColor(m.f || "?");
      meta.append(nm, el("span", "", clock(m.t)));
      if (m.me) { // what came back: repeaters heard passing it on (radio), observers that logged it (live feed)
        if (m.fail) meta.append(el("span", "tag", "not sent"));
        else if (m.rp) {
          const t = el("span", "tag ok", "heard " + m.rp + " repeat" + (m.rp > 1 ? "s" : "") + " · up to " + m.fh + " hop" + (m.fh > 1 ? "s" : ""));
          t.title = "This radio heard your message passed on " + m.rp + " time" + (m.rp > 1 ? "s" : "") + "; the farthest copy had travelled " + m.fh + " hop" + (m.fh > 1 ? "s" : "") + ". Repeaters out of earshot aren't counted.";
          meta.append(t);
        } else { const t = el("span", "tag", "sent"); t.title = "No repeater heard passing it on yet"; meta.append(t); }
        if (m.ob) { const t = el("span", "tag net", m.ob + " observer" + (m.ob > 1 ? "s" : "")); t.title = "Observers on the live feed that heard it"; meta.append(t); }
        if (verified(m)) { const t = el("span", "tag ok ver", "✓ Verified"); t.title = m.ob + " different observers on the live feed heard it (Verified at " + verifyAt() + "; change it in the Reach log)"; meta.append(t); }
      } else if (m.net) meta.append(el("span", "tag net", "via internet"));
      else if (m.h !== undefined && m.h !== null && m.h >= 0) meta.append(el("span", "tag", m.h === 0 ? "direct" : m.h + " hop" + (m.h > 1 ? "s" : "")));
      if (!m.me && m.f) { // reply: the box starts with their @[Name], as in the MeshCore apps
        const rb = el("button", "rep", "Reply"); rb.type = "button"; rb.title = "Reply to " + m.f; rb.dataset.name = m.f;
        meta.append(rb);
      }
      if (!m.me && mentions(m.x, me().name)) { r.classList.add("mention"); meta.append(el("span", "tag at", "@ you")); }
      const tx = el("div", "txt"); tx.append(HxRich.render(m.x)); namePills(tx); // links open in a new tab; a picture link shows the picture
      bub.append(meta, tx);
      r.append(avatar(m.f, m.me ? me().name : m.f), bub); this.box.append(r);
    }
    if (atEnd || !this.scrolled) { this.box.scrollTop = this.box.scrollHeight; this.scrolled = true; }
  },
};

V.los = {
  a: "me", b: "", ha: 2, hb: 10, ft: false, result: null, preset: null, pick: "",
  points() {
    const list = [];
    const p = myPos(); if (p) list.push({ id: "me", name: (me().name || "This node") + " (this node)", lat: p.lat, lon: p.lon });
    for (const n of [...S.nodes.values()].filter((n) => n.lat !== undefined && (n.lat || n.lon)).sort((a, b) => (b.type === 2) - (a.type === 2) || (a.name || "").localeCompare(b.name || ""))) list.push({ id: n.key, name: (n.name || n.key.toUpperCase()) + (n.type === 2 ? "  ▲" : ""), lat: n.lat, lon: n.lon, type: n.type });
    if (this.custom.a) list.push(this.custom.a); if (this.custom.b) list.push(this.custom.b);
    return list;
  },
  custom: {},
  build() {
    const v = $("v-los"), wrap = el("div", "los");
    const left = card("Line of sight"), right = el("div");
    left.append(el("p", "muted", "Pick two points, or click the map. The terrain between them comes from Open-Meteo (Copernicus 90 m elevation); the two positions are sent there to get it."));
    left.firstChild.nextSibling.style.cssText = "margin:0 0 14px;font-size:12.5px";
    const fld = (label, inp) => { const f = el("div", "field"); f.append(el("label", "", label), inp); return f; };
    this.selA = el("select"); this.selB = el("select");
    this.selA.onchange = () => { this.a = this.selA.value; this.mark(); }; this.selB.onchange = () => { this.b = this.selB.value; this.mark(); };
    const pa = el("button", "btn sm", "Pick A on map"), pb = el("button", "btn sm", "Pick B on map");
    pa.onclick = () => { this.pick = "a"; toast("Click the map to place A"); }; pb.onclick = () => { this.pick = "b"; toast("Click the map to place B"); };
    this.inA = el("input"); this.inB = el("input"); this.inA.type = this.inB.type = "number"; this.inA.min = this.inB.min = "0"; this.inA.step = this.inB.step = "0.5";
    this.inA.value = this.ha; this.inB.value = this.hb;
    this.inA.oninput = () => { this.ha = this.toM(+this.inA.value); if (this.result) this.compute(); }; this.inB.oninput = () => { this.hb = this.toM(+this.inB.value); if (this.result) this.compute(); };
    const units = seg([["m", "metres"], ["ft", "feet"]], "m", (u) => { this.ft = u === "ft"; this.inA.value = this.fromM(this.ha).toFixed(1); this.inB.value = this.fromM(this.hb).toFixed(1); this.compute(); });
    this.gain = el("input"); this.gain.type = "number"; this.gain.value = store("losGain") || 3; this.gain.step = "0.5"; this.gain.oninput = () => { store("losGain", this.gain.value); this.compute(); };
    this.go = el("button", "btn primary wide", "Check line of sight"); this.go.onclick = () => this.run();
    const pr = el("div"); pr.style.cssText = "display:flex;gap:6px;margin:-4px 0 12px"; pr.append(pa, pb);
    const hr = el("div", "row2"); hr.append(fld("Antenna A height", this.inA), fld("Antenna B height", this.inB));
    const ur = el("div"); ur.style.cssText = "margin:-4px 0 12px"; ur.append(units);
    left.append(fld("Point A", this.selA), fld("Point B", this.selB), pr, hr, ur, fld("Antenna gain, each end (dBi)", this.gain), this.go);
    this.out = el("div"); this.out.style.marginTop = "14px"; left.append(this.out);
    const mc = card("Path"), mh = el("div"); mh.style.height = "300px";
    mc.append(mh);
    this.m = new SlippyMap(mh, { z: 10, onDraw: (g, m) => this.drawMap(g, m), onClick: (x, y) => this.mapClick(x, y) });
    mh.style.minHeight = "0";
    const ctl = el("div", "mapctl"), both = () => [this.pt(this.a), this.pt(this.b)].filter(Boolean), full = fullBtn(mh);
    for (const [t, n, f] of [["+", "Zoom in", () => { const [w, h] = this.m.size(); this.m.zoomAt(1, w / 2, h / 2); }], ["−", "Zoom out", () => { const [w, h] = this.m.size(); this.m.zoomAt(-1, w / 2, h / 2); }], ["Fit", "Fit both points", () => this.m.fit(both(), 15)]]) {
      const b = el("button", "btn", t); b.type = "button"; b.title = n; b.setAttribute("aria-label", n); if (t === "Fit") b.style.fontSize = "13px"; b.onclick = f; ctl.append(b);
    }
    if (full) ctl.append(full);
    mh.append(ctl);
    const pc = card("Terrain profile", "", el("span", "dim", "earth curvature included (k = 4/3)"));
    this.prof = el("div", "chart"); this.pcv = el("canvas"); this.ptip = el("div", "tip"); this.ptip.style.opacity = 0; this.prof.append(this.pcv, this.ptip); pc.append(this.prof);
    const lg = el("div", "legend");
    for (const [c, n] of [["--amber", "Terrain"], ["--cyan", "Line of sight"], ["--violet", "Fresnel zone (60% kept clear)"], ["--red", "Blocking"]]) { const s = el("span"), i = el("i"); i.style.background = css(c); s.append(i, n); lg.append(s); }
    pc.append(lg);
    this.pcv.addEventListener("pointermove", (e) => { const r = this.pcv.getBoundingClientRect(); this.hx = e.clientX - r.left; this.drawProfile(); });
    this.pcv.addEventListener("pointerleave", () => { this.hx = null; this.drawProfile(); });
    charts.add({ draw: () => this.drawProfile() });
    right.style.cssText = "display:flex;flex-direction:column;gap:14px;min-width:0";
    right.append(mc, pc);
    wrap.append(left, right); v.append(wrap);
  },
  toM(v) { return this.ft ? v * 0.3048 : v; }, fromM(v) { return this.ft ? v / 0.3048 : v; },
  render() {
    if (this.preset) { if (this.preset.b) { this.b = this.preset.b; if (!myPos()) this.a = ""; } this.preset = null; this.result = null; }
    const pts = this.points();
    if (!this.a && pts[0]) this.a = pts[0].id;
    if (!this.b) { const r = pts.find((p) => p.id !== this.a && p.type === 2) || pts.find((p) => p.id !== this.a); if (r) this.b = r.id; }
    for (const [sel, cur] of [[this.selA, this.a], [this.selB, this.b]]) {
      if (sel.matches(":focus")) continue;
      sel.replaceChildren(); for (const p of pts) { const o = el("option", "", p.name); o.value = p.id; sel.append(o); } sel.value = cur;
    }
    if (!this.placed) { this.placed = true; this.mark(); }
    if (this.result && !this.drawn) this.drawProfile();
  },
  pt(id) { return this.points().find((p) => p.id === id); },
  mark() { const A = this.pt(this.a), B = this.pt(this.b); this.result = null; this.out.replaceChildren(); this.drawProfile(); if (A && B) this.m.fit([A, B], 15); else if (A) this.m.view(A.lat, A.lon, 11); else this.m.render(); },
  mapClick(x, y) {
    if (!this.pick) return;
    const p = this.m.ll(x, y), id = "pt_" + this.pick;
    this.custom[this.pick] = { id, name: "Map point " + this.pick.toUpperCase() + " (" + p.lat.toFixed(4) + ", " + p.lon.toFixed(4) + ")", lat: p.lat, lon: p.lon };
    this[this.pick] = id; this.pick = ""; this.render(); this.selA.value = this.a; this.selB.value = this.b; this.mark();
  },
  drawMap(g, m) {
    const A = this.pt(this.a), B = this.pt(this.b);
    if (!A || !B) return;
    const [ax, ay] = m.xy(A.lat, A.lon), [bx, by] = m.xy(B.lat, B.lon);
    const r = this.result, col = r ? css(r.verdict.c) : css("--cyan");
    g.strokeStyle = col; g.lineWidth = 3; g.setLineDash(r ? [] : [6, 6]); g.beginPath(); g.moveTo(ax, ay); g.lineTo(bx, by); g.stroke(); g.setLineDash([]);
    if (r) for (const s of r.samples) if (s.ratio < 0) { const [x, y] = m.xy(s.lat, s.lon); g.fillStyle = css("--red"); g.beginPath(); g.arc(x, y, 3, 0, 7); g.fill(); }
    for (const [x, y, t] of [[ax, ay, "A"], [bx, by, "B"]]) { g.fillStyle = css("--bg"); g.beginPath(); g.arc(x, y, 11, 0, 7); g.fill(); g.strokeStyle = col; g.lineWidth = 2.5; g.stroke(); g.fillStyle = css("--text"); g.font = "700 12px system-ui"; g.textAlign = "center"; g.textBaseline = "middle"; g.fillText(t, x, y + 0.5); }
    g.textAlign = "start";
  },
  async run() {
    const A = this.pt(this.a), B = this.pt(this.b);
    if (!A || !B || A.id === B.id) { toast("Pick two different points"); return; }
    this.go.disabled = true; this.go.textContent = "Getting the terrain...";
    const N = 160, lats = [], lons = [];
    for (let i = 0; i < N; i++) { const f = i / (N - 1); lats.push(A.lat + (B.lat - A.lat) * f); lons.push(A.lon + (B.lon - A.lon) * f); }
    let elev = null, demo = false;
    try {
      elev = [];
      for (let o = 0; o < N; o += 80) {
        const q = `https://api.open-meteo.com/v1/elevation?latitude=${lats.slice(o, o + 80).map((v) => v.toFixed(5)).join(",")}&longitude=${lons.slice(o, o + 80).map((v) => v.toFixed(5)).join(",")}`;
        const r = await fetch(q, { referrerPolicy: "no-referrer" }); if (!r.ok) throw new Error(r.status);
        elev.push(...(await r.json()).elevation);
      }
      if (elev.length !== N) throw new Error("short");
    } catch (e) {
      if (!DEMO) { this.go.disabled = false; this.go.textContent = "Check line of sight"; toast("Couldn't get the terrain (" + e.message + "). The page needs internet for this."); return; }
      elev = DEMO.terrain(N); demo = true;
    }
    this.go.disabled = false; this.go.textContent = "Check line of sight";
    this.raw = { A, B, lats, lons, elev, demo };
    this.compute();
  },
  compute() {
    if (!this.raw) return;
    const { A, B, lats, lons, elev, demo } = this.raw, N = elev.length;
    const D = distKm(A, B) * 1000, f = ((S.snap.radio || {}).freq || 910.525) * 1e6, lam = 299792458 / f, k = 4 / 3, Re = 6371000;
    const hA = elev[0] + this.ha, hB = elev[N - 1] + this.hb;
    let worst = Infinity, wi = 0;
    const samples = elev.map((g, i) => {
      const d1 = (D * i) / (N - 1), d2 = D - d1, bulge = (d1 * d2) / (2 * k * Re), ground = g + bulge;
      const los = hA + ((hB - hA) * d1) / D, F1 = Math.sqrt((lam * d1 * d2) / Math.max(D, 1));
      const clear = los - ground, ratio = F1 > 0.01 ? clear / F1 : clear >= 0 ? 9 : -9;
      if (i > 0 && i < N - 1 && ratio < worst) { worst = ratio; wi = i; }
      return { d: d1, g, ground, los, F1, clear, ratio, lat: lats[i], lon: lons[i] };
    });
    if (!isFinite(worst)) worst = 9;
    // knife-edge loss at the worst point (ITU-R P.526 approximation)
    const v = -worst * Math.SQRT2, J = v > -0.78 ? 6.9 + 20 * Math.log10(Math.sqrt((v - 0.1) ** 2 + 1) + v - 0.1) : 0;
    const fspl = 20 * Math.log10(D / 1000) + 20 * Math.log10(f / 1e6) + 32.44;
    const r = S.snap.radio || {}, sens = { 7: -124, 8: -127, 9: -130, 10: -133, 11: -135.5, 12: -137 }[r.sf || 8] + 10 * Math.log10((r.bw || 62.5) / 125);
    const gain = +this.gain.value || 0, rx = (r.tx || 22) + 2 * gain - fspl - Math.max(0, J), margin = rx - sens;
    const verdict = worst >= 0.6 ? { c: "--green", t: "Clear line of sight", s: "The Fresnel zone is at least 60% clear the whole way.", i: "✓" }
      : worst >= 0 ? { c: "--amber", t: "Partly blocked", s: "You can see it, but terrain is in the Fresnel zone: expect a few dB of loss.", i: "!" }
      : { c: "--red", t: "Blocked by terrain", s: "The ground rises above the straight line. A relay or taller masts would help.", i: "✕" };
    this.result = { samples, D, worst, wi, J: Math.max(0, J), fspl, rx, sens, margin, verdict, demo };
    this.out.replaceChildren();
    const vd = el("div", "verdict"); vd.style.setProperty("--c", css(verdict.c));
    const tx = el("div"); tx.append(el("b", "", verdict.t), el("div", "muted", verdict.s)); tx.lastChild.style.fontSize = "12.5px";
    vd.append(el("div", "ic", verdict.i), tx);
    const kp = el("div", "kpis"), K = (k, v, s) => { const e = el("div", "kpi"); e.append(el("div", "k", k), el("div", "v", v), el("div", "s", s || "")); kp.append(e); };
    K("Distance", km(D / 1000), Math.round(bearing(A, B)) + "° " + compass(bearing(A, B)));
    const wpt = samples[wi], U = (m) => (this.ft ? Math.round(m / 0.3048) + " ft" : Math.round(m) + " m");
    if (worst < 0) K("Blocked by", U(-wpt.clear), "of ground above the line, " + km(wpt.d / 1000) + " from A");
    else K("Clearance", Math.round(Math.min(worst, 9.99) * 100) + "%", "of the first Fresnel zone kept clear");
    K("Path loss", Math.round(fspl + this.result.J) + " dB", this.result.J > 0.5 ? Math.round(this.result.J) + " dB from terrain" : "free space");
    K("Link margin", (margin > 0 ? "+" : "") + Math.round(margin) + " dB", "signal " + Math.round(rx) + " dBm at SF" + (r.sf || 8));
    kp.style.gridTemplateColumns = "repeat(2,1fr)";
    this.out.append(vd, kp);
    if (demo) this.out.append(Object.assign(el("div", "hint", "Demo terrain: the preview can't reach the elevation service, so this profile is made up."), {}));
    this.drawProfile(); this.m.render();
  },
  drawProfile() {
    const c = this.pcv; if (!c) return;
    const [g, w, h] = fitCanvas(c, 260); g.clearRect(0, 0, w, h);
    const r = this.result;
    if (!r) { g.fillStyle = css("--dim"); g.textAlign = "center"; g.font = "13px system-ui"; g.fillText("Pick two points and press Check line of sight", w / 2, h / 2); return; }
    this.drawn = true;
    const L = 46, R = 12, T = 12, B = 24, pw = w - L - R, ph = h - T - B, s = r.samples;
    let lo = Infinity, hi = -Infinity;
    for (const x of s) { lo = Math.min(lo, x.g, x.ground); hi = Math.max(hi, x.ground, x.los + x.F1); }
    const pad = (hi - lo) * 0.08 + 5; lo -= pad; hi += pad;
    const step = niceStep(hi - lo, 4); lo = Math.floor(lo / step) * step; hi = Math.ceil(hi / step) * step;
    const X = (d) => L + (d / r.D) * pw, Y = (v) => T + ph - ((v - lo) / (hi - lo)) * ph, U = (m) => (this.ft ? Math.round(m / 0.3048) + " ft" : Math.round(m) + " m");
    g.font = "11px system-ui"; g.fillStyle = css("--dim"); g.strokeStyle = css("--quiet"); g.textAlign = "right"; g.textBaseline = "middle";
    for (let v = lo; v <= hi + 1; v += step) { const y = Math.round(Y(v)) + 0.5; g.beginPath(); g.moveTo(L, y); g.lineTo(w - R, y); g.stroke(); g.fillText(U(v), L - 6, y); }
    g.textAlign = "center"; g.textBaseline = "alphabetic";
    for (let i = 0; i <= 5; i++) g.fillText(km((r.D * i) / 5000), clamp(X((r.D * i) / 5), L + 14, w - R - 14), h - 6);
    // Fresnel zone
    g.beginPath(); s.forEach((x, i) => { const px = X(x.d), py = Y(x.los + x.F1); i ? g.lineTo(px, py) : g.moveTo(px, py); });
    for (let i = s.length - 1; i >= 0; i--) g.lineTo(X(s[i].d), Y(s[i].los - s[i].F1));
    g.closePath(); g.fillStyle = css("--violet") + "26"; g.fill();
    g.setLineDash([4, 4]); g.strokeStyle = css("--violet"); g.lineWidth = 1; g.beginPath(); s.forEach((x, i) => { const px = X(x.d), py = Y(x.los - 0.6 * x.F1); i ? g.lineTo(px, py) : g.moveTo(px, py); }); g.stroke(); g.setLineDash([]);
    // terrain (with the earth's bulge)
    g.beginPath(); g.moveTo(X(0), Y(lo)); s.forEach((x) => g.lineTo(X(x.d), Y(x.ground))); g.lineTo(X(r.D), Y(lo)); g.closePath();
    const gr = g.createLinearGradient(0, T, 0, T + ph); gr.addColorStop(0, css("--amber") + "cc"); gr.addColorStop(1, css("--amber") + "22");
    g.fillStyle = gr; g.fill(); g.strokeStyle = css("--amber"); g.lineWidth = 1.5; g.beginPath(); s.forEach((x, i) => (i ? g.lineTo(X(x.d), Y(x.ground)) : g.moveTo(X(x.d), Y(x.ground)))); g.stroke();
    // blocked stretches
    g.strokeStyle = css("--red"); g.lineWidth = 3;
    for (let i = 1; i < s.length; i++) if (s[i].ratio < 0 && s[i - 1].ratio < 0) { g.beginPath(); g.moveTo(X(s[i - 1].d), Y(s[i - 1].ground)); g.lineTo(X(s[i].d), Y(s[i].ground)); g.stroke(); }
    // masts and the line of sight
    const mast = (i, top) => { g.strokeStyle = css("--text"); g.lineWidth = 2; g.beginPath(); g.moveTo(X(s[i].d), Y(s[i].ground)); g.lineTo(X(s[i].d), Y(top)); g.stroke(); };
    mast(0, s[0].los); mast(s.length - 1, s[s.length - 1].los);
    g.strokeStyle = css(r.verdict.c); g.lineWidth = 2.5; g.beginPath(); g.moveTo(X(0), Y(s[0].los)); g.lineTo(X(r.D), Y(s[s.length - 1].los)); g.stroke();
    for (const [i, t] of [[0, "A"], [s.length - 1, "B"]]) { const x = X(s[i].d), y = Y(s[i].los); g.fillStyle = css(r.verdict.c); g.beginPath(); g.arc(x, y, 5, 0, 7); g.fill(); g.fillStyle = css("--text"); g.font = "700 12px system-ui"; g.textAlign = i ? "right" : "left"; g.fillText(t, x + (i ? -9 : 9), y - 8); }
    // worst point
    const wp = s[r.wi]; g.fillStyle = css(r.worst < 0 ? "--red" : r.worst < 0.6 ? "--amber" : "--green"); g.beginPath(); g.arc(X(wp.d), Y(wp.ground), 4.5, 0, 7); g.fill();
    // hover read-out
    this.ptip.style.opacity = 0;
    if (this.hx === null || this.hx === undefined || this.hx < L || this.hx > w - R) return;
    const i = clamp(Math.round(((this.hx - L) / pw) * (s.length - 1)), 0, s.length - 1), x = s[i], px = X(x.d);
    g.strokeStyle = css("--line2"); g.setLineDash([3, 3]); g.lineWidth = 1; g.beginPath(); g.moveTo(px, T); g.lineTo(px, T + ph); g.stroke(); g.setLineDash([]);
    g.fillStyle = css("--text"); g.beginPath(); g.arc(px, Y(x.ground), 4, 0, 7); g.fill();
    this.ptip.replaceChildren(el("b", "", km(x.d / 1000) + " from A"));
    for (const [c, n, v] of [["--amber", "Ground", U(x.g)], ["--cyan", "Line of sight", U(x.los)], ["--violet", "Clearance", U(x.clear)], [x.ratio < 0 ? "--red" : x.ratio < 0.6 ? "--amber" : "--green", "Fresnel clear", Math.round(clamp(x.ratio, -9, 9) * 100) + "%"]]) {
      const row = el("div", "row"), sw = el("i", "sw"); sw.style.background = css(c); row.append(sw, el("span", "", n), el("span", "", v)); this.ptip.append(row);
    }
    const tw = this.ptip.offsetWidth || 150;
    this.ptip.style.left = (px + 14 + tw > w ? px - tw - 14 : px + 14) + "px"; this.ptip.style.top = "10px"; this.ptip.style.opacity = 1;
  },
};

V.nodes = {
  sort: "last", dir: -1, q: "", type: -1,
  build() {
    const v = $("v-nodes"), c = card("Nodes");
    const tb = el("div", "toolbar"), q = el("input", "search"); q.placeholder = "Search by name or key"; q.oninput = () => { this.q = q.value.toLowerCase(); this.render(); };
    tb.append(q, seg([["-1", "All"], ["2", "Repeaters"], ["1", "Companions"], ["3", "Rooms"], ["4", "Sensors"]], "-1", (t) => { this.type = +t; this.render(); }));
    this.count = el("span", "dim"); tb.append(el("span", "grow"), this.count);
    const sc = el("div", "scroll"); sc.style.maxHeight = "calc(100vh - 250px)";
    const t = el("table", "tbl"), th = el("thead"), hr = el("tr");
    this.heads = [];
    for (const [k, n, cls] of [["name", "Name", ""], ["type", "Type", ""], ["hops", "Route", "hide-s"], ["dist", "Distance", ""], ["last", "Heard", ""], ["key", "Key", "hide-s"]]) {
      const h = el("th", cls, n); h.onclick = () => { if (this.sort === k) this.dir = -this.dir; else { this.sort = k; this.dir = k === "name" || k === "dist" || k === "key" || k === "type" ? 1 : -1; } this.render(); };
      h.dataset.k = k; this.heads.push(h); hr.append(h);
    }
    th.append(hr); this.tb = el("tbody"); t.append(th, this.tb); sc.append(t); c.append(tb, sc); v.append(c);
  },
  render() {
    const p = myPos(), q = this.q, now = nowS();
    let list = [...S.nodes.values()].filter((n) => (n.contact || n.advert) && (this.type < 0 || n.type === this.type) && (!q || (n.name || "").toLowerCase().includes(q) || n.key.includes(q)));
    for (const n of list) n.dist = p && n.lat !== undefined && (n.lat || n.lon) ? distKm(p, n) : null;
    list.sort((a, b) => { const x = a[this.sort], y = b[this.sort]; if (x === null || x === undefined) return 1; if (y === null || y === undefined) return -1; return (x > y ? 1 : x < y ? -1 : 0) * this.dir; });
    this.heads.forEach((h) => { h.classList.toggle("sorted", h.dataset.k === this.sort); h.classList.toggle("up", this.dir > 0); });
    this.count.textContent = list.length + " nodes";
    this.tb.replaceChildren();
    for (const n of list.slice(0, 400)) {
      const tr = el("tr"), who = el("div", "who"); who.append(avatar(n.key, n.name), el("b", "", n.name || "(no name)")); if (n.fav) who.append(el("span", "", "★"));
      if (n.unverified) { const u = el("span", "tag", "unverified"); u.title = "Only heard from the internet feed: its advert's signature wasn't checked"; who.append(u); }
      const td1 = el("td"); td1.append(who);
      if (n.contact && (n.type === 2 || n.type === 3 || n.type === 4)) {
        const mb = el("button", "btn sm", n.type === 3 ? "Log in" : "Manage"); mb.type = "button"; mb.style.marginLeft = "8px";
        mb.onclick = (e) => { e.stopPropagation(); V.manage.open(n.key); };
        who.append(mb);
      }
      const pill = el("span", "pill", NT[n.type] || "Node"); pill.style.setProperty("--c", css(NT_COLOR[n.type] || "--muted"));
      const td2 = el("td"); td2.append(pill);
      tr.append(td1, td2, el("td", "hide-s muted", n.hops === undefined || n.hops === null ? "-" : n.hops < 0 ? "flood" : n.hops === 0 ? "direct" : n.hops + " hops"),
        el("td", "", n.dist === null ? "-" : km(n.dist)), el("td", n.last && now - n.last < 3600 ? "" : "muted", ago(n.last, now)), el("td", "hide-s mono", n.key.toUpperCase()));
      if (!n.last || now - n.last > 86400 * 3) tr.style.opacity = 0.6;
      tr.onclick = () => { if (n.lat !== undefined && (n.lat || n.lon)) { UI.go("map"); V.map.m.view(n.lat, n.lon, 13); V.map.sel = n; V.map.click(...V.map.m.xy(n.lat, n.lon)); } else toast("No position for " + (n.name || "this node")); };
      this.tb.append(tr);
    }
    if (!list.length) { const tr = el("tr"), td = el("td", "empty", "No nodes yet"); td.colSpan = 6; tr.append(td); this.tb.append(tr); }
  },
};

// managing a repeater, room server or sensor this node has in its contacts (MeshCore's remote admin), over the radio.
// Everything it sends back is shown with textContent. The password is sent once to the node and not kept here.
V.manage = {
  rs: null, key: "", filter: "", tab: "status", vals: {}, drafts: {}, q: [], pend: null, timer: 0, sig: "",
  wasRead: false, noAns: new Set(), silent: 0, why: "", // reading its settings: started since login, which got no answer, how many in a row, this radio's own reason
  manageable() { return [...S.nodes.values()].filter((n) => n.contact && (n.type === 2 || n.type === 3 || n.type === 4) && (!this.filter || (this.filter === "room" ? n.type === 3 : n.type !== 3))).sort((a, b) => (a.name || "").localeCompare(b.name || "")); },
  open(key, filter) {
    this.filter = key ? "" : filter || ""; if (key) this.key = key;
    UI.go("manage");
    if (this.sel) { this.fill(); if (this.key) this.sel.value = this.key; }
    this.pw && this.pw.focus();
  },
  build() {
    const v = $("v-manage"), c = card("Manage a repeater or room", "", el("span", "dim hide-s", "Over the radio, as the MeshCore apps do: answers can take a few seconds"));
    const f = el("form"); f.style.cssText = "display:flex;flex-wrap:wrap;gap:8px;align-items:center";
    this.sel = el("select"); this.sel.style.minWidth = "200px"; this.sel.onchange = () => { this.key = this.sel.value; this.render(); };
    this.pw = el("input"); this.pw.type = "password"; this.pw.autocomplete = "off"; this.pw.maxLength = 15; this.pw.placeholder = "password";
    this.pw.style.cssText = "background:var(--card2);border:1px solid var(--line);border-radius:10px;color:var(--text);padding:8px 10px;font:inherit;width:170px";
    this.go = el("button", "btn primary", "Log in"); this.go.type = "submit";
    f.onsubmit = (e) => { e.preventDefault(); this.login(); };
    f.append(this.sel, this.pw, this.go);
    this.note = el("p", "muted"); this.note.style.cssText = "margin:10px 0 0;font-size:12.5px";
    c.append(f, this.note);
    this.panel = el("div"); this.panel.style.marginTop = "14px"; c.append(this.panel);
    v.append(c);
    this.fill();
    this.timer = setInterval(() => this.poll(), 1200);
  },
  fill() {
    const list = this.manageable(), sig = this.filter + list.map((n) => n.key + n.name).join();
    if (sig === this.sig) return; this.sig = sig;
    this.sel.replaceChildren();
    if (!list.length) { const o = el("option", "", this.filter === "room" ? "No room servers in the contacts" : "No repeaters or rooms in the contacts"); o.value = ""; this.sel.append(o); }
    for (const n of list) { const o = el("option", "", (n.name || n.key.toUpperCase()) + "  ·  " + (NT[n.type] || "Node")); o.value = n.key; this.sel.append(o); }
    if (this.key && list.some((n) => n.key === this.key)) this.sel.value = this.key; else this.key = this.sel.value;
  },
  async login() {
    if (DEMO) return toast("Not in the demo");
    if (!/^[0-9a-f]{12}$/.test(this.key)) return toast("Pick a node first");
    this.go.disabled = true;
    const r = await API.remote("login", this.key, { pw: this.pw.value });
    this.pw.value = ""; this.go.disabled = false; this.vals = {}; this.drafts = {}; this.q = []; this.pend = null; this.wasRead = false; this.noAns.clear(); this.silent = 0;
    if (!r.ok) return toast(r.error);
    this.note.textContent = "Logging in... (up to " + Math.ceil((r.wait || 10000) / 1000) + " s)";
    this.poll();
  },
  async act(a, extra) {
    const r = await API.remote(a, this.rs.k, extra);
    if (!r.ok) toast(r.error); else this.poll();
    return r.ok ? "" : r.error; // why it wasn't sent
  },
  // one command at a time; its answer is the line after it in the console
  cmd(text, done) { const i = this.q.findIndex((c) => c.get); this.q.splice(i < 0 ? this.q.length : i, 0, { text, done }); this.pump(); }, // ahead of the settings still to read
  // ask for every setting, one at a time; one that gets lost is asked again after the rest;
  // three in a row without an answer and it stops, to keep the air clear
  readSets() {
    this.wasRead = true; this.noAns.clear(); this.silent = 0; this.why = "";
    this.q = this.q.filter((c) => !c.get);
    const ask = (st, again) => this.q.push({ text: st.c || "get " + st.k, get: true, done: (a, why) => {
      if (a === null) {
        this.vals[st.k] = ""; this.noAns.add(st.k); this.why = why || "";
        if (++this.silent >= 3) this.q = this.q.filter((c) => !c.get); else if (!again) ask(st, true);
      } else { this.silent = 0; this.noAns.delete(st.k); this.vals[st.k] = /^> /.test(a) ? (st.t === 1 ? a.slice(2).split(" ")[0] : a.slice(2)) : "\u0001"; } // a number's note goes: "> 0 (continuous)" is 0
      this.psig = ""; this.render();
    } });
    for (const st of this.rs.sets) ask(st);
    this.pump();
  },
  async pump() {
    if (this.pend || !this.q.length || !this.rs || this.rs.busy || this.rs.state !== "in") return;
    const c = this.q.shift(); this.pend = { c, from: this.rs.ls };
    const why = await this.act("cmd", { x: c.text });
    if (why) { this.pend = null; c.done && c.done(null, why); this.pump(); }
  },
  async poll() {
    if (DEMO || UI.view !== "manage" || document.hidden) return;
    let rs; try { rs = await API.remoteState(); } catch (e) { return; }
    this.rs = rs;
    if (this.pend && !rs.busy && rs.ls >= this.pend.from + 2) { // its "> command" line, then the answer
      const p = this.pend, a = rs.log[rs.log.length - 1]; this.pend = null; p.c.done && p.c.done(/^! /.test(a || "") ? null : a);
    } else if (this.pend && !rs.busy && rs.ls >= this.pend.from + 1 && /^! /.test(rs.log[rs.log.length - 1] || "")) {
      const p = this.pend; this.pend = null; p.c.done && p.c.done(null);
    }
    this.pump();
    this.render();
  },
  render() {
    if (!this.sel) return;
    this.fill();
    const rs = this.rs, on = rs && rs.on && rs.k === this.key;
    this.note.textContent = !on ? "Pick a node and log in with its admin password, or its guest password (status only). Leave it blank to use the password kept on this radio." :
      rs.state === "wait" ? "Logging in..." : rs.state === "login" ? (rs.note || "Not logged in." ) + (rs.kept ? " (This radio keeps a password for it: leave the box blank.)" : "") :
      "Logged in to " + rs.name + " as " + ["guest", "read-only", "read-write", "admin"][rs.perms & 3] + (rs.hops >= 0 ? ", " + (rs.hops ? rs.hops + " hops" : "direct") : ", flood route") + ".";
    const sig = on ? JSON.stringify([rs.state, rs.asking, rs.busy, rs.ls, rs.st, rs.neigh, rs.acl, rs.telem, this.tab, this.vals]) : "off";
    if (sig === this.psig) return;
    const p = this.panel, at = p.contains(document.activeElement) ? document.activeElement : null, atKey = at && at.dataset.k; // the setting being edited
    if (atKey && at.tagName === "SELECT" && on && rs.state === "in" && this.q.some((c) => c.get)) return; // answers are coming in: don't shut its open list
    const caret = atKey && at.tagName === "INPUT" ? [at.selectionStart, at.selectionEnd] : null;
    this.psig = sig; p.replaceChildren();
    if (!on || rs.state !== "in") return;
    const tabs = [["status", "Status"], ["heard", "Heard"], ["access", "Access"], ["settings", "Settings"], ["console", "Console"]];
    if (rs.type === "room") tabs.splice(1, 0, ["chat", "Posts"]);
    p.append(seg(tabs, this.tab, (t) => { if (t === "chat") { UI.chan = "r:" + rs.k; UI.go("messages"); return; } this.tab = t; this.psig = ""; this.render(); }));
    const box = el("div"); box.style.marginTop = "12px"; p.append(box);
    const btn = (t, f, cls) => { const b = el("button", "btn sm " + (cls || ""), t); b.type = "button"; b.onclick = f; return b; };
    const bar = (...b) => { const d = el("div"); d.style.cssText = "display:flex;flex-wrap:wrap;gap:6px;margin:0 0 10px"; d.append(...b); return d; };
    const wait = (what) => rs.asking === what ? el("p", "dim", "Asking...") : null;
    const table = (heads, rows) => {
      const t = el("table", "tbl"), th = el("thead"), hr = el("tr"); heads.forEach((h) => hr.append(el("th", "", h))); th.append(hr);
      const tb = el("tbody"); rows.forEach((r) => { const tr = el("tr"); r.forEach((x) => tr.append(el("td", "", x))); tb.append(tr); }); t.append(th, tb); return t;
    };
    const name = (x) => x.n || x.k.toUpperCase();
    if (this.tab === "status") {
      box.append(bar(btn("Refresh", () => this.act("status")), btn("Telemetry", () => this.act("telem")),
        btn("Flood advert", () => this.cmd("advert")), btn("Local advert", () => this.cmd("advert.zerohop")),
        btn("Sync its clock", () => this.cmd("clock sync")), btn("Reset counters", () => this.cmd("clear stats")),
        btn("Restart", () => { if (confirm("Restart " + rs.name + "? It is off the air for a few seconds.")) this.cmd("reboot"); }, "warn")));
      const w = wait("status"); if (w) box.append(w);
      const s = rs.st;
      if (s) {
        const dur = (x) => x >= 86400 ? Math.floor(x / 86400) + " d " + Math.floor(x % 86400 / 3600) + " h" : x >= 3600 ? Math.floor(x / 3600) + " h " + Math.floor(x % 3600 / 60) + " m" : Math.floor(x / 60) + " m";
        const rows = [["Battery", (s.batt / 1000).toFixed(2) + " V"], ["Up", dur(s.up)], ["Noise floor", s.noise + " dBm"], ["Last packet", s.rssi + " dBm, SNR " + s.snr.toFixed(1) + " dB"],
          ["Packets", s.rx + " heard, " + s.tx + " sent"], ["Airtime", dur(s.air) + " sending" + (s.rxair !== undefined ? ", " + dur(s.rxair) + " receiving" : "")],
          ["Floods", s.rf + " heard, " + s.sf + " sent, " + s.df + " duplicates"], ["Direct", s.rd + " heard, " + s.sd + " sent, " + s.dd + " duplicates"],
          ["Queue", s.txq + " waiting"]];
        if (s.rxerr !== undefined) rows.push(["Receive errors", String(s.rxerr)]);
        if (s.err) rows.push(["Error flags", "0x" + s.err.toString(16)]);
        box.append(table(["", ""], rows));
      } else if (!w) box.append(el("p", "dim", "No status yet: Refresh."));
      if (rs.telem && rs.telem.length) { box.append(el("h4", "", "Telemetry")); rs.telem.forEach((l) => box.append(el("div", "", l))); }
    } else if (this.tab === "heard") {
      box.append(bar(btn("Refresh", () => this.act("neigh"))));
      const w = wait("neigh"); if (w) box.append(w);
      box.append(el("p", "dim", "Only repeaters it hears itself, with no hops, since it last restarted."));
      if (rs.neigh) box.append(el("p", "dim", rs.nTotal + " heard directly" + (rs.neigh.length < rs.nTotal ? " (strongest " + rs.neigh.length + " shown)" : "")),
        table(["Node", "Heard", "SNR"], rs.neigh.map((n) => [name(n), ago(nowS() - n.ago), n.snr.toFixed(1) + " dB"])));
      else if (!w) box.append(el("p", "dim", "Refresh to ask it which nodes it hears directly."));
    } else if (this.tab === "access") {
      box.append(bar(btn("Refresh", () => this.act("acl"))));
      const w = wait("acl"); if (w) box.append(w);
      if (rs.acl) {
        const t = table(["Who", "Can", ""], []), tb = t.querySelector("tbody");
        for (const a of rs.acl) {
          const tr = el("tr"), td = el("td");
          if ((rs.perms & 3) === 3) td.append(btn("Remove", () => { if (confirm("Take " + name(a) + " off its access list?")) this.cmd("setperm " + a.k + " 0", () => this.act("acl")); }));
          tr.append(el("td", "", name(a)), el("td", "", ["guest", "read-only", "read-write", "admin"][a.p & 3]), td); tb.append(tr);
        }
        box.append(t);
      } else if (!w) box.append(el("p", "dim", "Refresh to read who can log in to it (admin only)."));
    } else if (this.tab === "settings") {
      if ((rs.perms & 3) !== 3) { box.append(el("p", "dim", "Its settings need the admin password: log in again with it.")); return; }
      if (!this.wasRead && rs.hops >= 0) this.readSets(); // by itself, as the radio's screen does; with no route yet every question would flood the mesh, so that waits for the button
      const left = this.q.filter((c) => c.get).length + (this.pend && this.pend.c.get ? 1 : 0);
      box.append(bar(btn("Read all", () => { this.readSets(); this.psig = ""; this.render(); }), el("span", "dim", left ? "Reading: " + left + " to go" :
        this.silent >= 3 ? (this.why ? "This radio didn't send it: " + this.why + "." : "It stopped answering.") + " Press Read all to try again." : this.noAns.size ? this.noAns.size + " got no answer. Press Read all to try again." :
        this.wasRead ? "" : "Press Read all to ask for them over the radio.")));
      for (const st of rs.sets) {
        if (st.g) box.append(el("h4", "", st.g));
        const v = this.vals[st.k], row = el("div", "field");
        row.append(el("label", "", st.l));
        let inp;
        if (st.t === 2) { inp = el("select"); for (const o of ["", "on", "off"]) { const e = el("option", "", o || "-"); e.value = o; inp.append(e); } }
        else if (st.t === 3) { inp = el("select"); const os = st.o.split("\n"), vs = (st.v || st.o).split("\n"); inp.append(Object.assign(el("option", "", "-"), { value: "" })); os.forEach((o, i) => { const e = el("option", "", o); e.value = vs[i]; inp.append(e); }); }
        else { inp = el("input"); inp.maxLength = 100; if (st.t === 1) inp.inputMode = "decimal"; }
        inp.dataset.k = st.k;
        inp.value = this.drafts[st.k] !== undefined ? this.drafts[st.k] : v && v !== "\u0001" ? v : "";
        inp.oninput = inp.onchange = () => { this.drafts[st.k] = inp.value; };
        if (v === "\u0001") { inp.disabled = true; inp.title = "Its firmware doesn't have this setting"; }
        const save = btn("Save", () => {
          const val = inp.value.trim(); if (!val) return toast("Nothing to save");
          if (/[\u0000-\u001f]/.test(val)) return toast("One line of text only");
          this.cmd((st.c || "set " + st.k) + " " + val, (a, why) => { toast(st.l + ": " + (a || why || "no answer")); if (a && !/^(\?\?|err|unknown)/i.test(a)) { this.vals[st.k] = val; delete this.drafts[st.k]; } this.psig = ""; this.render(); });
        });
        const line = el("div"); line.style.cssText = "display:flex;gap:6px"; inp.style.flex = "1"; line.append(inp, save);
        row.append(line); if (st.h) row.append(el("div", "dim", st.h)); if (this.noAns.has(st.k)) row.append(el("div", "dim", "No answer")); box.append(row);
        if (atKey === st.k) { inp.focus({ preventScroll: true }); if (caret) inp.setSelectionRange(caret[0], caret[1]); }
      }
    } else if (this.tab === "console") {
      const log = el("pre"); log.style.cssText = "background:var(--card2);border-radius:10px;padding:10px;max-height:340px;overflow:auto;white-space:pre-wrap;margin:0 0 8px";
      log.textContent = (rs.log || []).join("\n") || "Its command line: type a command, e.g. ver, clock, neighbors, get radio.";
      const f = el("form"), inp = el("input"); inp.maxLength = 150; inp.autocomplete = "off"; inp.placeholder = "command";
      inp.value = this.drafts["\u0000con"] || ""; inp.oninput = () => { this.drafts["\u0000con"] = inp.value; };
      inp.style.cssText = "flex:1;min-width:0;background:var(--card2);border:1px solid var(--line);border-radius:10px;color:var(--text);padding:8px 10px;font:inherit";
      f.style.cssText = "display:flex;gap:6px"; f.append(inp, Object.assign(el("button", "btn primary", "Send"), { type: "submit" }));
      f.onsubmit = (e) => { e.preventDefault(); const t = inp.value.trim(); if (t) { this.cmd(t); inp.value = ""; delete this.drafts["\u0000con"]; } };
      box.append(log, f, bar(...["ver", "clock", "neighbors", "get radio", "get tx", "gps", "gps fix", "board"].map((q) => btn(q, () => this.cmd(q)))));
      setTimeout(() => { log.scrollTop = log.scrollHeight; inp.focus(); }, 0);
    }
  },
};

// ---- "Check for updates": where each board's published builds are (the board id is the node's own HXBOARD tag, so a
// node only ever sees builds for itself). Each folder has a latest.json (tools/latest_json.py). Everything read here is
// checked: the file name's shape, the size, the SHA-256 of what downloads; and the node then checks the image again
// (its board tag, the image itself) and asks on its own screen or button before it installs anything.
const Updates = {
  RAW: "https://raw.githubusercontent.com/Languskhan/hoptics-mc/",
  BOARDS: { // board id: [stable branch, testing branch, folder, the json's name]
    v4: ["builds", "builds-test", "hoptics-mc-heltec-v4-expansion-kit-companion/hoptics-mc-heltec-v4-expansion-kit-companion/", "latest.json"],
    v4r8: ["builds", "builds-test", "hoptics-mc-heltec-v4-r8-expansion-kit-v2-companion/hoptics-mc-heltec-v4-r8-expansion-kit-v2-companion/", "latest.json"],
    tdeck: ["builds", "builds-test", "hoptics-mc-lilygo-t-deck-plus-companion/hoptics-mc-lilygo-t-deck-plus-companion/", "latest.json"],
    m9: ["builds", "builds-test", "hoptics-mc-elecrow-thinknode-m9-companion/hoptics-mc-elecrow-thinknode-m9-companion/", "latest.json"],
    v4bare: ["heltec-builds", "heltec-test", "v4/", "companion-ble.latest.json"],
    v4r8bare: ["heltec-builds", "heltec-test", "v4r8/", "companion-ble.latest.json"],
    rc32: ["rc32-builds", "rc32-beta", "Hoptics_RC32_companion/", "latest.json"],
    stationg2: ["g2-builds", "g2-beta", "Hoptics_G2_companion/", "latest.json"],
  },
  where(bid, chan) { const b = this.BOARDS[bid]; if (!b) throw new Error("no published builds for this board yet"); return this.RAW + (chan === "test" ? b[1] : b[0]) + "/" + b[2]; },
  async check(n, chan) {
    const dir = this.where(n.bid, chan), r = await fetch(dir + this.BOARDS[n.bid][3], { cache: "no-store", credentials: "omit", referrerPolicy: "no-referrer" });
    if (!r.ok) throw new Error(r.status === 404 ? "nothing published on that channel yet" : "GitHub answered " + r.status);
    const j = await r.json(), hex = /^[0-9a-f]{64}$/;
    if (!j || typeof j.file !== "string" || !/^[A-Za-z0-9._-]{1,120}\.update\.bin$/.test(j.file) || !hex.test(j.sha256) || !hex.test(j.app) ||
        !(j.size > 100000 && j.size <= 6553600) || typeof j.version !== "string" || !/^[0-9A-Za-z.+-]{1,32}$/.test(j.version) || isNaN(Date.parse(j.built)) ||
        (j.build !== undefined && !(Number.isSafeInteger(j.build) && j.build >= 0)))
      throw new Error("the published description isn't valid");
    // the version and build stamp decide (core.js updateVerdict), so a rebuild of the same firmware isn't offered again
    return { dir, file: j.file, sha256: j.sha256, size: j.size, version: j.version, built: j.built, verdict: updateVerdict(j, n) };
  },
  async fetch(u, say) {
    say("Downloading " + u.version + "...");
    const r = await fetch(u.dir + u.file, { cache: "no-store", credentials: "omit", referrerPolicy: "no-referrer" });
    if (!r.ok) throw new Error("download failed (" + r.status + ")");
    const b = new Uint8Array(await r.arrayBuffer());
    if (b.length !== u.size) throw new Error("the download is the wrong size");
    say("Checking it...");
    await new Promise((ok) => setTimeout(ok, 30)); // let the message show before the hashing
    const h = SHA.sha256(b), hx = Array.from(h, (x) => x.toString(16).padStart(2, "0")).join("");
    if (hx !== u.sha256) throw new Error("the checksum doesn't match: not sending it");
    return new Blob([b], { type: "application/octet-stream" });
  },
};

// LoRa presets: the same list as the node's own screen (PRESETS in hoptics/ui/hx_ui.cpp; keep the two in step)
const PRESETS = [
  ["USA / Canada (recommended)", 910.525, 62.5, 7, 5], ["USA: Southern California", 927.875, 62.5, 7, 5],
  ["USA: Sacramento / Foothills (SMF)", 909.875, 62.5, 9, 5], ["USA: Florida / Gulf Coast (CR 8)", 910.525, 62.5, 7, 8],
  ["USA: Philadelphia (500 kHz)", 919.5, 500, 10, 5], ["USA off-grid 918.000 (companions repeat)", 918, 62.5, 7, 5],
  ["EU / UK narrow", 869.618, 62.5, 8, 8], ["Australia", 915.8, 250, 10, 5], ["New Zealand (narrow)", 917.375, 62.5, 7, 5]];
// Station G2: the setting is what the radio chip feeds the power amplifier, not what leaves the antenna socket. The
// outputs are B&Q's own measurements for settings 6 to 19 (wiki.bqvoy.com/en/meshtastic/station-g2, "Summary for Lora
// Power Amplifier Conduction Test"); the node itself refuses anything over 19.
const G2 = {
  MAX: 19, US: [26, 27, 28, 29, 30, 31, 32, 33, 34, 34.5, 35, 35.5, 36, 36.5], EU: [27, 28, 29, 30, 31, 32, 33, 34, 34.5, 35, 35.5, 36, 36.5, 37],
  eu: (freq) => freq > 0 && freq < 880,
  out(tx, freq) { return Number.isInteger(tx) && tx >= 6 && tx <= 19 ? (this.eu(freq) ? this.EU : this.US)[tx - 6] : null; },
  free(freq) { return this.eu(freq) ? 6 : 10; }, // the setting B&Q list for licence-free use: 27 dBm on EU868, 30 dBm (1 W) on US915
  clean(freq) { return this.eu(freq) ? 15 : 16; }, // B&Q's recommended most: the amplifier's 1 dB compression point
  watts(d) { const w = Math.pow(10, (d - 30) / 10); return w >= 1 ? (Math.round(w * 100) / 100) + " W" : Math.round(w * 1000) + " mW"; },
  says(tx, freq) {
    const d = this.out(tx, freq);
    if (d === null) return tx > 19 ? "19 is the most this amplifier can be driven with." : "B&Q publish no measured output below 6.";
    let t = "Setting " + tx + " = about " + d + " dBm (" + this.watts(d) + ") at the antenna socket (\u00b12 dB).";
    if (tx === this.free(freq)) t += " This is the licence-free limit for this band.";
    else if (tx > this.free(freq)) t += " Above the licence-free limit: only where your licence and local rules allow it (amateur rules generally don't allow encrypted traffic, which MeshCore's is). It can also make up for a long coax run.";
    if (tx > this.clean(freq)) t += " Past the amplifier's clean range (B&Q recommend " + this.clean(freq) + " at most here): little more range, more heat.";
    return t;
  },
  NEEDS: "Station G2: this number is what the radio feeds the amplifier, not the output. The amplifier only works from a 15 V USB-C PD charger (20 W or more, with a C-to-C cable) or 9-19 V DC; on an ordinary 5 V USB port it is off and only the red LED is lit (red, green and blue lit = powered). Sending at setting 17 draws about 0.85 A at 14 V. Never send without the antenna on.",
};
const BWS = [7.8, 10.4, 15.6, 20.8, 31.25, 41.7, 62.5, 125, 250, 500];
const utf8Len = (t) => new TextEncoder().encode(t).length;
// the node's own settings, so a board with no screen can be set up here (POST /api/settings)
const NodeSet = {
  build() {
    const c = card("Node settings", "c12", el("span", "dim", "name, radio and path hash size"));
    const f = (label, inp, hint) => { const r = el("div", "field"); r.append(el("label", "", label), inp); if (hint) r.append(el("div", "dim", hint)); return r; };
    const sel = (opts) => { const s = el("select"); for (const [v, t] of opts) { const o = el("option", "", t); o.value = String(v); s.append(o); } return s; };
    const num = (step) => { const i = el("input"); i.type = "number"; i.step = step; i.inputMode = "decimal"; return i; };
    this.name = el("input"); this.name.maxLength = 31; this.name.autocomplete = "off";
    this.preset = sel([["", "Custom"]].concat(PRESETS.map((p, i) => [i, p[0]])));
    this.freq = num("0.001"); this.bw = sel(BWS.map((b) => [b, b + " kHz"]));
    this.sf = sel([5, 6, 7, 8, 9, 10, 11, 12].map((x) => [x, "SF" + x])); this.cr = sel([5, 6, 7, 8].map((x) => [x, "4/" + x]));
    this.tx = num("1"); this.tx.min = -9; this.tx.max = 30; this.txSays = el("div", "dim"); this.txNeeds = el("div", "dim");
    this.hash = sel([[0, "1 byte"], [1, "2 bytes"], [2, "3 bytes"]]);
    this.preset.onchange = () => { const p = PRESETS[+this.preset.value]; if (p) { this.freq.value = p[1]; this.bw.value = String(p[2]); this.sf.value = String(p[3]); this.cr.value = String(p[4]); } this.dirty = true; };
    for (const i of [this.name, this.freq, this.bw, this.sf, this.cr, this.tx, this.hash]) i.oninput = i.onchange = () => { this.dirty = true; if (i !== this.name) this.matchPreset(); this.txHint(); };
    const grid = el("div"); grid.style.cssText = "display:grid;grid-template-columns:repeat(auto-fill,minmax(180px,1fr));gap:4px 14px";
    this.hashRow = f("Path hash size", this.hash, "Use what your mesh uses (SMF: 2 bytes). Older MeshCore radios only read 1-byte paths.");
    grid.append(f("Node name", this.name, "Up to 31 characters. Send an advert afterwards so others see it."), f("Preset", this.preset), f("Frequency (MHz)", this.freq),
      f("Bandwidth", this.bw), f("Spreading factor", this.sf), f("Coding rate", this.cr), this.txRow = f("Transmit power (dBm)", this.tx), this.hashRow);
    this.txRow.append(this.txSays, this.txNeeds);
    const save = el("button", "btn sm primary", "Save"), undo = el("button", "btn sm", "Undo changes");
    this.msg = el("p", "muted"); this.msg.style.cssText = "margin:8px 0 0;font-size:12.5px";
    const row = el("div"); row.style.cssText = "display:flex;gap:8px;flex-wrap:wrap;align-items:center;margin-top:10px"; row.append(save, undo, el("span", "grow"));
    for (const [flood, label, tip] of [[false, "Zero-hop advert", "Only nodes in direct range hear it"], [true, "Flood advert", "Repeaters carry it across the mesh (at most one a minute)"]]) {
      const b = el("button", "btn sm", label); b.title = tip;
      b.onclick = async () => { if (DEMO) { toast("Not in the demo"); return; } b.disabled = true; const a = await API.advert(flood); b.disabled = false; toast(a.ok ? label + " sent" : a.error); };
      row.append(b);
    }
    let armed = false;
    undo.onclick = () => { this.dirty = false; armed = false; save.textContent = "Save"; this.fill(); this.msg.textContent = ""; };
    save.onclick = async () => {
      const r = this.read(); if (r.error) { this.msg.textContent = r.error; return; }
      if (!Object.keys(r.body).length) { this.msg.textContent = "Nothing has changed."; return; }
      if (r.body.radio && !armed) { armed = true; save.textContent = "Tap again to change the radio"; this.msg.textContent = "The radio changes at once. Settings that don't match your mesh cut this node off from it (this page keeps working over Wi-Fi)."; return; }
      armed = false; save.textContent = "Save";
      if (DEMO) { toast("Not in the demo"); return; }
      save.disabled = true; const a = await API.settings(r.body); save.disabled = false;
      if (a.ok) { this.dirty = false; this.msg.textContent = "Saved."; toast("Settings saved"); Poll.tick(); }
      else this.msg.textContent = "Not saved: " + a.error;
    };
    c.append(grid, row, this.msg);
    return c;
  },
  matchPreset() { const i = PRESETS.findIndex((p) => Math.abs(p[1] - +this.freq.value) < 0.0005 && p[2] === +this.bw.value && p[3] === +this.sf.value && p[4] === +this.cr.value); this.preset.value = i < 0 ? "" : String(i); },
  g2() { return me().bid === "stationg2"; },
  txHint() { // the Station G2's amplifier: what a setting comes out as, and what it needs
    const g = this.g2();
    this.tx.max = g ? G2.MAX : 30; this.txSays.hidden = this.txNeeds.hidden = !g;
    if (!g) return;
    this.txSays.textContent = this.tx.value === "" ? "" : G2.says(+this.tx.value, +this.freq.value); this.txNeeds.textContent = G2.NEEDS;
  },
  fill() { // from the node, unless the owner is part way through a change
    this.txHint();
    if (this.dirty || !S.snap) return;
    const n = S.snap.node || {}, r = S.snap.radio || {};
    this.name.value = n.name || ""; this.freq.value = r.freq ? r.freq.toFixed(3) : ""; if (r.bw) this.bw.value = String(r.bw);
    if (r.sf) this.sf.value = String(r.sf); if (r.cr) this.cr.value = String(r.cr); this.tx.value = r.tx !== undefined ? r.tx : "";
    this.hashRow.style.display = r.hash >= 0 ? "" : "none"; if (r.hash >= 0) this.hash.value = String(r.hash);
    this.matchPreset(); this.txHint();
  },
  read() { // only what differs from the node, checked the way the node checks it
    const n = S.snap.node || {}, r = S.snap.radio || {}, body = {};
    const name = this.name.value.trim();
    if (name !== (n.name || "")) {
      if (!name) return { error: "Give the node a name." };
      if (utf8Len(name) > 31 || /[\u0000-\u001f]/.test(name)) return { error: "The name is too long (31 bytes at most)." };
      body.name = name;
    }
    const freq = +this.freq.value, bw = +this.bw.value, sf = +this.sf.value, cr = +this.cr.value, tx = +this.tx.value;
    if (!(freq >= 150 && freq <= 2500)) return { error: "Enter a frequency in MHz, such as 909.875." };
    if (!Number.isInteger(tx) || tx < -9 || tx > 30) return { error: "Transmit power is a whole number of dBm, -9 to 30." };
    if (this.g2()) {
      if (tx > G2.MAX) return { error: "19 is the most the Station G2's amplifier can be driven with." };
      if (tx !== r.tx && tx > G2.free(freq) && !confirm(G2.says(tx, freq) + "\n\nSet it?")) return { error: "Transmit power not changed." };
    }
    if (Math.abs(freq - r.freq) > 0.0005 || bw !== r.bw || sf !== r.sf || cr !== r.cr || tx !== r.tx) body.radio = { freq: Math.round(freq * 1000) / 1000, bw, sf, cr, tx };
    const h = +this.hash.value; if (r.hash >= 0 && h !== r.hash) body.hash = h;
    return { body };
  },
};

V.device = {
  build() {
    const v = $("v-device"), grid = el("div", "grid");
    const id = card("This node", "c4"); this.id = id.appendChild(el("div", "kvlist"));
    // a bare Heltec's GNSS connector: the attached module's switch (off until it is turned on here)
    this.gps = id.appendChild(el("div")); this.gps.style.marginTop = "10px"; this.gps.hidden = true;
    this.gpsBtn = el("button", "btn sm"); this.gpsMsg = el("p", "dim"); this.gpsMsg.style.margin = "6px 0 0"; this.gps.append(this.gpsBtn, this.gpsMsg);
    this.gpsBtn.onclick = async () => {
      if (DEMO) { toast("Not in the demo"); return; }
      const on = !(me().gps || {}).on;
      this.gpsBtn.disabled = true; const a = await API.settings({ gps: on }); this.gpsBtn.disabled = false;
      toast(a.ok ? "GPS module turned " + (on ? "on" : "off") : a.error); Poll.tick();
    };
    // a battery that reads wrong: calibrated on a full cell
    this.batt = id.appendChild(el("div")); this.batt.style.marginTop = "10px"; this.batt.hidden = true;
    const calibrate = (full) => async (e) => {
      if (DEMO) { toast("Not in the demo"); return; }
      const b = e.currentTarget; b.disabled = true; const a = await API.settings({ battFull: full }); b.disabled = false;
      toast(a.ok ? (full ? "Battery reading set to full" : "Back to the board's own reading") : a.error); Poll.tick();
    };
    const fullBtn = el("button", "btn sm", "The battery is full now"); fullBtn.onclick = calibrate(true);
    this.battUndo = el("button", "btn sm", "Undo"); this.battUndo.style.marginLeft = "8px"; this.battUndo.onclick = calibrate(false);
    this.battMsg = el("p", "dim"); this.battMsg.style.margin = "6px 0 0"; this.batt.append(fullBtn, this.battUndo, this.battMsg);
    const radio = card("Radio", "c4"); this.radio = radio.appendChild(el("div", "kvlist"));
    const sys = card("System", "c4"); this.sys = sys.appendChild(el("div"));
    const bat = card("Battery, 24 h", "c6"); this.bat = new Chart(bat.appendChild(el("div")), { height: 190, type: "area", unit: " V", yFmt: (v) => v.toFixed(2) });
    const mem = card("Free memory, 24 h", "c6"); this.mem = new Chart(mem.appendChild(el("div")), { height: 190, type: "line", unit: " KB" });
    const load = card("Screen load, 24 h", "c6", el("span", "dim", "share of the main loop")); this.load = new Chart(load.appendChild(el("div")), { height: 190, type: "area", unit: "%", yMin: 0 });
    const net = card("Internet feed", "c6"); this.net = net.appendChild(el("div"));
    const sw = el("div"); sw.style.cssText = "display:flex;gap:8px;flex-wrap:wrap;margin-top:12px";
    this.feedBtn = el("button", "btn sm"); this.feedBtn.onclick = () => { store("feed", Feed.want() ? "0" : "1"); if (Feed.want()) Feed.start(S.snap.feed && S.snap.feed.url); else Feed.stop(); this.render(); UI.chips(); };
    const logBtn = el("button", "btn sm", "Download the device log"); logBtn.onclick = async () => {
      try { const t = await API.log(); const a = el("a"); a.href = URL.createObjectURL(new Blob([t], { type: "text/plain" })); a.download = "hoptics-mc-log-" + new Date().toISOString().slice(0, 16).replace(/[:T]/g, "-") + ".txt"; a.click(); toast("Log downloaded" + (me().sd ? " (a copy is on the card too)" : "") + ". It holds no messages, names or positions."); } catch (e) { toast("Couldn't get the log: " + e.message); }
    };
    // where a log goes: the Hoptics Discord's #bug-reports (a link the owner follows; nothing is sent from the page)
    const dc = el("a", "btn sm", "Report a problem on Discord"); dc.href = "https://discord.gg/sPsYFkdVFq"; dc.target = "_blank"; dc.rel = "noopener noreferrer";
    dc.title = "Download the log first, then post it with what happened in #bug-reports";
    // the node's own connection to the feed (as on a kit's More > Connect > Live feed): brings channel messages the radio
    // didn't hear into its chats (not the phone app). The only way to turn it on for a board with no menus
    this.nodeFeedBtn = el("button", "btn sm"); this.nodeFeedBtn.onclick = async () => {
      const on = !(S.snap.feed && S.snap.feed.device);
      this.nodeFeedBtn.disabled = true; const a = await API.settings({ feed: on }); this.nodeFeedBtn.disabled = false;
      toast(a && a.ok ? (on ? "The node's own feed is on: it connects once its Wi-Fi is up" : "The node's own feed is off") : "Couldn't change it: " + ((a && a.error) || "try again"));
    };
    sw.append(this.feedBtn, this.nodeFeedBtn, logBtn, dc); net.append(sw);
    // which CoreScope server: none until the owner sets it. Outside this.net, which is redrawn while someone types
    const sr = el("div"); sr.style.cssText = "display:flex;gap:8px;flex-wrap:wrap;align-items:center;margin-top:12px";
    this.srv = el("input", "search"); this.srv.maxLength = 95; this.srv.placeholder = "Your region's CoreScope address"; this.srv.setAttribute("aria-label", "CoreScope server"); this.srv.autocapitalize = "off"; this.srv.spellcheck = false; this.srv.style.flex = "1 1 220px";
    this.srv.oninput = () => { this.srvDirty = true; };
    const smf = el("button", "btn sm", "Use SacMesh (Sacramento Valley)"); smf.onclick = () => { this.srv.value = "scope.sacmesh.org"; this.srvDirty = true; };
    const ss = el("button", "btn sm primary", "Save server"); ss.onclick = async () => {
      const u = this.srv.value.trim();
      if (/[^\x21-\x7e]|["\\]/.test(u)) { toast("That address can't be used"); return; }
      if (DEMO) { toast("Not in the demo"); return; }
      ss.disabled = true; const a = await API.settings({ feedServer: u }); ss.disabled = false;
      if (!a.ok) { toast("Not saved: " + a.error); return; }
      // the page may only talk to the server named in the policy it was loaded with, so it loads again
      this.srvDirty = false; toast(u ? "Server saved" : "Server removed"); setTimeout(() => location.reload(), 900);
    };
    sr.append(this.srv, smf, ss); net.append(sr);
    // a server can cover many regions: only the observers in these ones. Kept on the node, for its feed and this page's
    const rr = el("div"); rr.style.cssText = sr.style.cssText;
    this.reg = el("input", "search"); this.reg.maxLength = 31; this.reg.placeholder = "Every region (or SMF, or SMF,RNO)"; this.reg.setAttribute("aria-label", "Only these regions"); this.reg.autocapitalize = "characters"; this.reg.spellcheck = false; this.reg.style.flex = "1 1 220px";
    this.reg.oninput = () => { this.regDirty = true; };
    const rs = el("button", "btn sm primary", "Save region"); rs.onclick = async () => {
      const r = this.reg.value.toUpperCase().split(/[ ,]+/).filter(Boolean);
      if (r.length > 8 || r.some((c) => !/^[A-Z0-9]{3}$/.test(c))) { toast("Regions are 3-letter codes, like SMF or SMF,RNO"); return; }
      if (DEMO) { toast("Not in the demo"); return; }
      rs.disabled = true; const a = await API.settings({ feedRegion: r.join(",") }); rs.disabled = false;
      if (!a.ok) { toast("Not saved: " + a.error); return; }
      // loaded again, so what other regions already sent leaves the page
      this.regDirty = false; toast(r.length ? "Only " + r.join(", ") + " from now on" : "Every region"); setTimeout(() => location.reload(), 900);
    };
    rr.append(this.reg, rs); net.append(rr);
    const fw = card("Firmware update", "c6", el("span", "dim", "over Wi-Fi, on trial"));
    this.fwInfo = fw.appendChild(el("div", "kvlist"));
    const note = el("p", "muted", "Choose the file ending in .update.bin for this board. The node checks it, then asks on its own screen before installing, so someone has to be at the node to tap Install (on a bare Heltec board: to click its button twice). It then restarts into the update and keeps it after a healthy minute; if it doesn't start properly, the node goes back to the build it has now by itself.");
    note.style.cssText = "margin:10px 0;font-size:12.5px";
    const row = el("div"); row.style.cssText = "display:flex;gap:8px;flex-wrap:wrap;align-items:center";
    const pick = el("input"); pick.type = "file"; pick.accept = ".bin"; pick.style.cssText = "flex:1;min-width:0;font-size:12.5px;color:var(--muted)";
    const go = el("button", "btn sm", "Install"); go.disabled = true;
    const bar = el("div", "meter"), bi = el("i"); bar.append(bi); bar.style.cssText = "display:none;margin-top:10px"; bi.style.setProperty("--c", css("--cyan"));
    this.fwMsg = el("p", "muted"); this.fwMsg.style.cssText = "margin:8px 0 0;font-size:12.5px";
    let armed = false;
    pick.onchange = () => {
      const f = pick.files[0]; armed = false; go.textContent = "Install";
      go.disabled = !f || /factory|full|merged|launcher/i.test(f.name);
      this.fwMsg.textContent = !f ? "" : go.disabled ? "That is the full image for a USB install. Choose the .update.bin." : f.name + ", " + (f.size / 1048576).toFixed(2) + " MB";
    };
    go.onclick = async () => {
      const f = pick.files[0]; if (!f) return;
      if (DEMO) { toast("Not in the demo"); return; }
      if (!armed) { armed = true; go.textContent = "Tap again to install"; return; } // no pop-up confirm: a second tap
      armed = false; go.disabled = pick.disabled = true; go.textContent = "Sending...";
      await sendFw(f);
      go.textContent = "Install"; pick.disabled = false; go.disabled = false;
    };
    // an image to the node (a chosen file, or a build fetched by "Check for updates"): the node checks it again
    const sendFw = async (blob) => {
      bar.style.display = ""; Poll.hold = Date.now() + 600000;
      const r = await API.update(blob, (p) => { bi.style.width = Math.round(p * 100) + "%"; this.fwMsg.textContent = "Sending " + Math.round(p * 100) + "%"; });
      if (r.ok && r.confirm) { this.fwMsg.textContent = "Checked. Tap Install on the node's screen (a bare Heltec board: click its button twice) within two minutes; the node then restarts into it and this page reconnects by itself."; Poll.hold = 0; this.fwAsked = Date.now(); this.fwSlot = me().slot || ""; toast("Confirm the update on the node"); }
      else if (r.ok) { this.fwMsg.textContent = "Checked and installed. The node is restarting into it; this page reconnects by itself."; Poll.hold = Date.now() + 12000; toast("Update installed, restarting"); }
      else { Poll.hold = 0; bar.style.display = "none"; this.fwMsg.textContent = "Not installed: " + r.error; }
      return r.ok;
    };
    // "Check for updates": this board's newest published build, straight from GitHub
    const chk = el("div"); chk.style.cssText = "display:flex;gap:8px;flex-wrap:wrap;align-items:center;margin:0 0 10px";
    const chan = el("select"); for (const [v, t] of [["stable", "Beta builds"], ["test", "Testing builds"]]) { const o = el("option", "", t); o.value = v; chan.append(o); }
    chan.value = store("updchan") === "test" ? "test" : "stable"; chan.onchange = () => store("updchan", chan.value);
    const look = el("button", "btn sm primary", "Check for updates");
    const updMsg = el("span", "muted"); updMsg.style.fontSize = "12.5px";
    look.onclick = async () => {
      if (DEMO) { toast("Not in the demo"); return; }
      look.disabled = true; updMsg.textContent = "Checking...";
      try {
        const u = await Updates.check(me(), chan.value), which = chan.value === "test" ? "testing" : "beta";
        if (u.verdict === "same") { updMsg.textContent = "Up to date: this node runs the newest " + which + " build (" + u.version + ")."; return; }
        updMsg.textContent = "";
        // only a newer build is offered as an update; an older or unreadable one stays a deliberate choice
        const inst = el("button", "btn sm" + (u.verdict === "newer" ? " primary" : ""), (u.verdict === "newer" ? "Install " : "Install anyway: ") + u.version);
        const what = u.verdict === "newer" ? "Update available: " + u.version + ", built " + new Date(u.built).toLocaleDateString() + " "
          : u.verdict === "older" ? "Up to date: this node runs a newer build (" + (me().ver || "?") + ") than the " + which + " channel (" + u.version + "). "
          : "The " + which + " channel has " + u.version + " (this node's version can't be compared). ";
        updMsg.append(what, inst);
        inst.onclick = async () => {
          inst.disabled = true;
          try { const blob = await Updates.fetch(u, (t) => (this.fwMsg.textContent = t)); updMsg.textContent = ""; await sendFw(blob); }
          catch (e) { this.fwMsg.textContent = "Not installed: " + e.message; inst.disabled = false; }
        };
      } catch (e) { updMsg.textContent = "Couldn't check: " + e.message; }
      finally { look.disabled = false; }
    };
    chk.append(chan, look, updMsg);
    const fwLauncher = el("p", "muted", "Hoptics was installed with Launcher, so it is updated from there: restart the node, open Launcher and install the newest Hoptics file ending in .launcher.bin. Your settings, channels and contacts are kept.");
    fwLauncher.style.cssText = "margin:10px 0 0;font-size:12.5px";
    this.fwHow = (launcher) => { fwLauncher.style.display = launcher ? "" : "none"; for (const x of [chk, note, row]) x.style.display = launcher ? "none" : x === note ? "" : "flex"; };
    this.fwHow(false);
    row.append(pick, go); fw.append(chk, note, row, fwLauncher, bar, this.fwMsg);
    const tl = card("Offline map tiles", "c6", el("span", "dim", "for the node's own map"));
    this.tlInfo = tl.appendChild(el("div", "kvlist"));
    const tnote = el("p", "muted", "Add a folder of tiles laid out as zoom/x/y.png (for example from Mobile Atlas Creator) and the node's map shows them without internet; with a microSD card in they go on the card. A card can also carry a ready-made map pack, read as it is: maps/<style>/zoom/x/y.png or map/zoom/x/y.png (Meshtastic), or tiles/zoom/x/y.png (MeshCore). Use a tile source that allows keeping tiles offline: OpenStreetMap's own servers don't allow bulk downloads.");
    tnote.style.cssText = "margin:10px 0;font-size:12.5px";
    const trow = el("div"); trow.style.cssText = "display:flex;gap:8px;flex-wrap:wrap;align-items:center";
    const dir = el("input"); dir.type = "file"; dir.webkitdirectory = true; dir.multiple = true; dir.style.cssText = "flex:1;min-width:0;font-size:12.5px;color:var(--muted)";
    const send = el("button", "btn sm", "Send"); send.disabled = true;
    const clear = el("button", "btn sm", "Clear saved tiles");
    const tbar = el("div", "meter"), tbi = el("i"); tbar.append(tbi); tbar.style.cssText = "display:none;margin-top:10px"; tbi.style.setProperty("--c", css("--green"));
    this.tlMsg = el("p", "muted"); this.tlMsg.style.cssText = "margin:8px 0 0;font-size:12.5px";
    let pack = [], clearArmed = false;
    dir.onchange = () => {
      pack = [];
      for (const f of dir.files) { const m = (f.webkitRelativePath || f.name).match(/(\d{1,2})\/(\d+)\/(\d+)\.png$/i); if (m && +m[1] <= 19) pack.push({ z: +m[1], x: +m[2], y: +m[3], f }); }
      pack.sort((a, b) => a.z - b.z); // the overview first: a pack cut short still shows something everywhere
      const kb = Math.round(pack.reduce((t, p) => t + p.f.size + 64, 0) / 1024), cap = (S.snap && S.snap.node.tilesCapKB) || 2048;
      send.disabled = !pack.length;
      this.tlMsg.textContent = !pack.length ? "No zoom/x/y.png tiles in that folder." : pack.length + " tiles, " + kb + " KB" + (kb > cap ? ": more than the node keeps (" + cap + " KB), so the most zoomed-in ones won't all fit. Choose fewer zoom levels." : "");
    };
    send.onclick = async () => {
      if (DEMO) { toast("Not in the demo"); return; }
      send.disabled = dir.disabled = true; tbar.style.display = ""; let ok = 0, err = "";
      for (let i = 0; i < pack.length; i++) {
        const p = pack[i], r = await API.tile(p.z, p.x, p.y, p.f);
        if (r.ok) ok++; else if (r.full) { err = r.error; break; } else err = r.error;
        tbi.style.width = Math.round(((i + 1) / pack.length) * 100) + "%";
        this.tlMsg.textContent = "Sending " + (i + 1) + " of " + pack.length + (ok < i + 1 ? " (" + (i + 1 - ok) + " not taken)" : "");
      }
      this.tlMsg.textContent = ok + " of " + pack.length + " tiles saved on the node" + (err ? ". Last problem: " + err : ".");
      send.disabled = dir.disabled = false; toast(ok + " map tiles saved");
    };
    clear.onclick = async () => {
      if (!clearArmed) { clearArmed = true; clear.textContent = "Tap again to clear"; setTimeout(() => { clearArmed = false; clear.textContent = "Clear saved tiles"; }, 4000); return; }
      clearArmed = false; clear.textContent = "Clear saved tiles";
      toast(DEMO ? "Not in the demo" : (await API.clearTiles()) ? "Saved tiles cleared" : "Couldn't clear them");
    };
    trow.append(dir, send, clear); tl.append(tnote, trow, tbar, this.tlMsg);
    const bk = card("Backup", "c6", el("span", "dim", "settings, channels and contacts"));
    const bnote = el("p", "muted", "A backup holds the node's name, position and radio settings, its channels, and its contacts. It never holds the node's own private key. Private channels' keys are left out unless you tick the box, so a backup file that gets passed around can't open them. Restoring a backup without keys keeps the keys already on the node. With a card in, each backup is also kept on the card (hoptics/backup).");
    bnote.style.cssText = "margin:10px 0;font-size:12.5px";
    const brow = el("div"); brow.style.cssText = "display:flex;gap:8px;flex-wrap:wrap;align-items:center";
    const make = el("button", "btn sm", "Back up now");
    const keysL = el("label", "muted"), keysB = el("input"); keysB.type = "checkbox"; keysL.style.fontSize = "12.5px";
    keysL.append(keysB, " Include private channel keys (only on a network you trust)");
    this.bkMsg = el("p", "muted"); this.bkMsg.style.cssText = "margin:8px 0 0;font-size:12.5px";
    make.onclick = async () => {
      if (DEMO) { toast("Not in the demo"); return; }
      make.disabled = true;
      const r = await API.backup(keysB.checked);
      make.disabled = false; keysB.checked = false; // asked for each time
      if (r.error) { this.bkMsg.textContent = "No backup: " + r.error; return; }
      const a = el("a"); a.href = URL.createObjectURL(new Blob([JSON.stringify(r.backup, null, 1)], { type: "application/json" }));
      a.download = "hoptics-mc-backup-" + new Date().toISOString().slice(0, 16).replace(/[:T]/g, "-") + ".json"; a.click();
      this.bkMsg.textContent = "Backup downloaded" + (r.file ? " and saved on the card as " + r.file : "") + ": " + (r.backup.contacts || []).length + " contacts, " + (r.backup.channels || []).length + " channels" + (r.noKey ? " (" + r.noKey + " private without their keys)." : ".");
      this.bkList = null; this.render();
    };
    brow.append(make, keysL);
    // restore: a file from this computer, or one of the backups on the card
    const rrow = el("div"); rrow.style.cssText = "display:flex;gap:8px;flex-wrap:wrap;align-items:center;margin-top:12px";
    const from = el("input"); from.type = "file"; from.accept = ".json,application/json"; from.style.cssText = "flex:1;min-width:0;font-size:12.5px;color:var(--muted)";
    this.bkSel = el("select", "search"); this.bkSel.style.display = "none";
    const parts = { contacts: true, channels: true, settings: false }, boxes = el("div"); boxes.style.cssText = "display:flex;gap:14px;flex-wrap:wrap;margin-top:10px;font-size:12.5px";
    for (const [k, t] of [["contacts", "Contacts"], ["channels", "Channels"], ["settings", "Settings (name, position and radio)"]]) {
      const l = el("label", "muted"), b = el("input"); b.type = "checkbox"; b.checked = parts[k]; b.onchange = () => { parts[k] = b.checked; }; l.append(b, " " + t); boxes.append(l);
    }
    const restore = el("button", "btn sm", "Restore"); let rArmed = false;
    restore.onclick = async () => {
      if (DEMO) { toast("Not in the demo"); return; }
      const sel = this.bkSel.value, f = from.files[0];
      if (!f && !sel) { this.bkMsg.textContent = "Choose a backup first."; return; }
      if (!rArmed) { rArmed = true; restore.textContent = "Tap again to restore"; setTimeout(() => { rArmed = false; restore.textContent = "Restore"; }, 4000); return; }
      rArmed = false; restore.textContent = "Restore"; restore.disabled = true;
      let blob = f;
      if (!blob) { const r = await fetch(API.fileUrl(sel), { cache: "no-store" }).catch(() => null); blob = r && r.ok ? await r.blob() : null; }
      const r = blob ? await API.restore(blob, parts) : { error: "Couldn't read that backup from the card" };
      restore.disabled = false;
      if (r.error) { this.bkMsg.textContent = "Not restored: " + r.error; return; }
      const c = r.contacts, ch = r.channels;
      this.bkMsg.textContent = "Restored: " + c.added + " contacts added (" + c.had + " already there" + (c.full ? ", " + c.full + " didn't fit" : "") + "), " +
        ch.added + " channels added (" + ch.had + " already there" + (ch.full ? ", " + ch.full + " didn't fit" : "") + (ch.noKey ? ", " + ch.noKey + " saved without a key, left as they are" : "") + ")" +
        (r.settings ? (r.radio ? ", settings and radio." : ", settings (the radio settings in it weren't valid, so the radio is unchanged).") : ".");
    };
    rrow.append(from, this.bkSel, restore);
    bk.append(bnote, brow, rrow, boxes, this.bkMsg);
    grid.append(NodeSet.build(), id, radio, sys, bat, mem, load, net, fw, tl, bk);
    v.append(grid);
  },
  render() {
    NodeSet.fill();
    const d = S.snap, n = d.node, r = d.radio || {}, h = d.hist || {}, st = d.stats || {};
    const kv = (box, rows) => { box.replaceChildren(); for (const [k, v] of rows) if (v !== undefined && v !== null && v !== "") box.append(el("span", "", k), el("span", "", v)); };
    const up = d.up || 0;
    kv(this.id, [["Name", n.name], ["Board", n.board], ["Firmware", n.fw], ["Key", (n.key || "").toUpperCase()], ["Up for", up > 86400 ? Math.floor(up / 86400) + " d " + Math.floor((up % 86400) / 3600) + " h" : Math.floor(up / 3600) + " h " + Math.floor((up % 3600) / 60) + " min"],
      ["Position", myPos() ? myPos().lat.toFixed(4) + ", " + myPos().lon.toFixed(4) + (n.posSrc ? " (" + n.posSrc + ")" : "") : "not set"],
      ["Place", typeof n.cityInfo === "string" ? n.cityInfo : ""],
      ["GPS", n.gps ? (n.gps.on ? (n.gps.fix ? "fix, " : "searching, ") + n.gps.sats + " satellites" : "off") : "none"], ["Wi-Fi", n.rssi ? n.rssi + " dBm" : ""]]);
    const cal = (n.batt || {}).cal;
    this.batt.hidden = typeof cal !== "number"; this.battUndo.hidden = !cal;
    this.battMsg.textContent = "Stuck below 100% on a full battery? Charge until the charge light says it is done, then press this." + (cal ? " Calibrated by " + (cal / 10).toFixed(1) + "%." : "");
    this.gps.hidden = !n.gps || n.gps.module === undefined;
    if (!this.gps.hidden) {
      this.gpsBtn.style.display = n.gps.module ? "" : "none"; this.gpsBtn.textContent = n.gps.on ? "Turn the GPS module off" : "Turn the GPS module on";
      this.gpsMsg.textContent = n.gps.module ? "It uses noticeably more battery while it is on." : "No GPS module was found when the node started. Attach it to the GNSS connector with the power off, then start the node.";
    }
    kv(this.radio, [["Frequency", r.freq ? r.freq.toFixed(3) + " MHz" : ""], ["Bandwidth", r.bw ? r.bw + " kHz" : ""], ["Spreading factor", r.sf ? "SF" + r.sf : ""], ["Coding rate", r.cr ? "4/" + r.cr : ""], ["Transmit power", r.tx ? r.tx + " dBm" : ""],
      ["Heard", (st.rx || 0) + " (" + (st.flood || 0) + " flood, " + (st.direct || 0) + " direct)"], ["Sent", String(st.tx || 0)], ["Duplicates dropped", String(st.dups || 0)], ["Last signal", st.lastRssi ? st.lastRssi + " dBm / " + st.lastSnr + " dB" : "-"]]);
    this.sys.replaceChildren();
    const meter = (label, used, total, col, txt) => { const w = el("div"); w.style.marginBottom = "12px"; const t = el("div"); t.style.cssText = "display:flex;font-size:13px"; t.append(el("span", "muted", label), el("span", "grow"), el("span", "", txt)); const m = el("div", "meter"), i = el("i"); i.style.width = clamp((used / total) * 100, 0, 100) + "%"; i.style.setProperty("--c", css(col)); m.append(i); w.append(t, m); this.sys.append(w); };
    if (n.heap) meter("Working memory free", n.heap, n.heapTotal || 327680, "--green", Math.round(n.heap / 1024) + " KB");
    if (n.psram) meter("Extra memory (PSRAM) free", n.psram, n.psramTotal || 8388608, "--cyan", (n.psram / 1048576).toFixed(1) + " MB");
    const ld = d.load || {};
    if (ld.loop !== undefined) meter("Main loop speed", Math.min(ld.loop, 10000), 10000, ld.longest > 40 ? "--amber" : "--green", ld.loop + "/s, longest " + ld.longest + " ms");
    meter("Processor", n.cpu || 240, 240, "--violet", (n.cpu || "-") + " MHz" + (n.cpu && n.cpu < 240 ? " (screen off)" : ""));
    const step = h.step || 300, end = h.end || nowS(), xy = (a, f) => (a || []).map((v, i, arr) => [end - (arr.length - 1 - i) * step, v ? f(v) : null]);
    this.bat.set([{ name: "Battery", color: "--amber", data: xy(h.batt, (v) => v / 1000) }]);
    this.mem.set([{ name: "Working memory", color: "--green", data: xy(h.heap, (v) => v) }]);
    this.load.set([{ name: "Screen", color: "--violet", data: xy(h.lvgl, (v) => v) }]);
    this.net.replaceChildren();
    const box = el("div", "kvlist");
    for (const [k, v] of [["Server", (d.feed && d.feed.url) || "none set: enter your region's below"], ["Region", !(d.feed && d.feed.region) ? "all the server has" : d.feed.region + (d.feed.obs ? ": " + d.feed.obs.length / 12 + " observers" : d.feed.device ? ": reading the observer list" : ": turn the feed on on the node, which reads who is in it. Until then nothing is shown")], ["In this browser", !Feed.want() || !(d.feed && d.feed.url) ? "off" : S.feedState === "refused" ? "refused: the server doesn't accept browsers from other sites (turn it on on the node itself below)" : S.feedState], ["Packets this visit", String(S.feedCount)], ["On the node itself", d.feed && d.feed.device ? (d.feed.error ? "on, not connected: " + d.feed.error : "on") : "off (saves the node's processor)"]]) box.append(el("span", "", k), el("span", "", v));
    this.net.append(el("p", "muted", "The page connects your browser to the CoreScope server itself, so the internet feed costs the node nothing. Channel messages are decoded here with the channels the node shares with this page."), box);
    this.net.firstChild.style.cssText = "margin:0 0 10px;font-size:12.5px";
    this.feedBtn.textContent = Feed.want() ? "Turn the internet feed off here" : "Turn the internet feed on here";
    this.nodeFeedBtn.textContent = d.feed && d.feed.device ? "Turn it off on the node" : "Turn it on on the node";
    this.net.append(this.feedBtn.parentNode);
    this.feedBtn.disabled = this.nodeFeedBtn.disabled = !(d.feed && d.feed.url);
    if (!this.srvDirty && document.activeElement !== this.srv) this.srv.value = (d.feed && d.feed.url) || "";
    if (!this.regDirty && document.activeElement !== this.reg) this.reg.value = (d.feed && d.feed.region) || "";
    this.fwHow(n.slot === "Launcher");
    kv(this.fwInfo, [["Running", (n.fw || "-") + (n.built ? ", built " + n.built : "")], ["App slot", n.slot],
      ["State", n.trial === undefined ? "" : n.trial ? "on trial: kept after a healthy minute" : "kept"]]);
    // an upload waiting for a tap on the node: judged only on data fetched after the upload's reply (a render can
    // come from older data), and by the app slot noted at the reply, since an installed build runs from the other
    const fwDone = (t) => { this.fwAsked = 0; this.fwMsg.textContent = t; };
    if (this.fwAsked && this.fwSlot && S.polledAt > this.fwAsked) {
      if (n.update === "declined") fwDone("Not installed: it was turned down on the node's screen, or nobody answered in time.");
      else if (n.update === "failed") fwDone("Not installed: the node couldn't select the update after Install was tapped. Try sending it again.");
      else if (n.update === "restarting") { fwDone("Installed on the node's screen. The node is restarting into it; this page reconnects by itself."); Poll.hold = Date.now() + 12000; }
      else if (!n.update && n.slot && n.slot !== this.fwSlot) fwDone("Installed on the node's screen; the node is running it now.");
      else if (!n.update && n.slot === this.fwSlot) fwDone("Not installed: the node restarted before it was installed, or the new build didn't start and the node went back to this one.");
    }
    kv(this.tlInfo, [[n.tilesCard ? "Saved on the card" : "Saved on the node", n.tiles === undefined ? "" : n.tiles + " tiles, " + fmtSize(n.tilesKB * 1024) + " of " + fmtSize(n.tilesCapKB * 1024)]]);
    // the backups on the card, to restore one without downloading it first
    if (n.sd && !this.bkList && !DEMO) {
      this.bkList = "loading";
      API.files("/hoptics/backup").then((j) => {
        const list = (j.items || []).filter((x) => !x.d && /\.json$/i.test(x.n)).sort((a, b) => b.n.localeCompare(a.n));
        this.bkList = list; this.bkSel.replaceChildren(el("option", "", "(or a backup on the card)"));
        this.bkSel.firstChild.value = "";
        for (const x of list) { const o = el("option", "", x.n); o.value = "/hoptics/backup/" + x.n; this.bkSel.append(o); }
        this.bkSel.style.display = list.length ? "" : "none";
      });
    }
  },
};

// the node's microSD card: a folder at a time; download, upload, new folder, delete (a file, or an empty folder)
V.files = {
  path: "/", loaded: false, seq: 0,
  build() {
    const v = $("v-files"), c = card("Files on the card", "c12", (this.space = el("span", "dim")));
    this.none = el("p", "empty", "There is no microSD card in the node (or it isn't FAT32). Put one in with the node switched off.");
    this.box = el("div");
    const tb = el("div", "toolbar");
    const up = el("button", "btn sm", "Up"); up.onclick = () => this.open(cardPath.up(this.path));
    this.crumb = el("b", "mono");
    const name = el("input", "search"); name.placeholder = "New folder name"; name.maxLength = 120;
    const mk = el("button", "btn sm", "Make folder");
    mk.onclick = async () => {
      const n = name.value.trim();
      if (!cardPath.okName(n)) { toast("A folder name can't have / \\ : * ? \" < > | or end in a dot or a space"); return; }
      const r = await API.fileOp("mkdir", cardPath.join(this.path, n));
      if (r.ok) { name.value = ""; this.open(this.path); } else toast("Not made: " + r.error);
    };
    tb.append(up, this.crumb, el("span", "grow"), name, mk);
    const ub = el("div", "toolbar");
    const pick = el("input"); pick.type = "file"; pick.multiple = true; pick.style.cssText = "flex:1;min-width:0;font-size:12.5px;color:var(--muted)";
    const rl = el("label", "muted"), rep = el("input"); rep.type = "checkbox"; rl.style.fontSize = "12.5px"; rl.append(rep, " Replace files with the same name");
    const send = el("button", "btn sm", "Upload here"); send.disabled = true;
    pick.onchange = () => { send.disabled = !pick.files.length; };
    const bar = el("div", "meter"), bi = el("i"); bar.append(bi); bar.style.display = "none"; bi.style.setProperty("--c", css("--cyan"));
    this.msg = el("p", "muted"); this.msg.style.cssText = "margin:8px 0;font-size:12.5px";
    send.onclick = async () => {
      if (DEMO) { toast("Not in the demo"); return; }
      const files = [...pick.files], dir = this.path; let ok = 0, err = "";
      send.disabled = pick.disabled = true; bar.style.display = ""; Poll.hold = Date.now() + 3600000; // the upload has the node's attention
      for (let i = 0; i < files.length; i++) {
        const f = files[i];
        if (!cardPath.okName(f.name)) { err = f.name + ": a name the card can't hold"; continue; }
        const r = await API.put(cardPath.join(dir, f.name), f, rep.checked, (p) => { bi.style.width = Math.round(p * 100) + "%"; this.msg.textContent = "Sending " + f.name + " (" + (i + 1) + " of " + files.length + "), " + Math.round(p * 100) + "%"; });
        if (r.ok) ok++; else err = f.name + ": " + r.error;
      }
      Poll.hold = 0; bar.style.display = "none"; pick.value = ""; pick.disabled = false;
      this.msg.textContent = ok + " of " + files.length + " uploaded" + (err ? ". Last problem: " + err : ".");
      this.open(this.path);
    };
    ub.append(pick, rl, send);
    const sc = el("div", "scroll"); sc.style.maxHeight = "calc(100vh - 330px)";
    const t = el("table", "tbl"), th = el("thead"), hr = el("tr");
    for (const h of ["Name", "Size", "Changed", ""]) hr.append(el("th", "", h));
    th.append(hr); this.tb = el("tbody"); t.append(th, this.tb); sc.append(t);
    this.box.append(tb, ub, bar, this.msg, sc);
    c.append(this.none, this.box); v.append(c);
  },
  async open(path) {
    const seq = ++this.seq, items = [];
    let j = null;
    for (let from = 0; from < 2000; from = j.next) { // 200 per answer
      j = await API.files(path, from);
      if (seq !== this.seq) return; // another folder was opened meanwhile
      if (j.error) { toast(j.error); if (path !== "/") this.open("/"); return; }
      items.push(...j.items);
      if (!j.more) break;
    }
    this.path = j.path; this.loaded = true; this.crumb.textContent = this.path;
    if (j.more) this.msg.textContent = "Showing the first " + items.length + " entries of this folder.";
    items.sort((a, b) => (b.d - a.d) || a.n.localeCompare(b.n));
    this.tb.replaceChildren();
    for (const it of items) {
      const tr = el("tr"), p = cardPath.join(this.path, it.n), act = el("td");
      const name = el("td", it.d ? "" : "mono", (it.d ? "\u{1F4C1} " : "") + it.n);
      if (it.d) tr.onclick = () => this.open(p);
      else {
        const dl = el("a", "btn sm", "Download"); dl.style.textDecoration = "none"; dl.href = API.fileUrl(p); dl.download = it.n; dl.onclick = (e) => e.stopPropagation(); act.append(dl, " ");
      }
      const del = el("button", "btn sm", "Delete"); let armed = false;
      del.onclick = async (e) => {
        e.stopPropagation();
        if (!armed) { armed = true; del.textContent = "Tap again to delete"; setTimeout(() => { armed = false; del.textContent = "Delete"; }, 4000); return; }
        const r = await API.fileOp("delete", p);
        if (r.ok) this.open(this.path); else toast("Not deleted: " + r.error);
      };
      act.append(del);
      tr.append(name, el("td", "muted", it.d ? "folder" : fmtSize(it.s)), el("td", "muted", it.t), act);
      this.tb.append(tr);
    }
    if (!items.length) { const tr = el("tr"), td = el("td", "empty", "This folder is empty"); td.colSpan = 4; tr.append(td); this.tb.append(tr); }
  },
  render() {
    const sd = me().sd;
    this.none.style.display = sd ? "none" : ""; this.box.style.display = sd ? "" : "none";
    this.space.textContent = sd ? fmtSize(sd.freeKB * 1024) + " free of " + fmtSize(sd.totalKB * 1024) : "";
    if (sd && !this.loaded) { this.loaded = true; this.open(this.path); }
    if (!sd) this.loaded = false;
  },
};

// ------------------------------------------------------------------ sign in, and the loop that keeps the page fresh
// ------------------------------------------------------------------ the site check: "do I need a filter?"
// The node measures (hx_sitecheck.h); this page shows the same report as its screen, the numbers behind it and a longer
// explanation. Every string from the node goes in with textContent.
// The noise-floor bands, the same as the node's (hx_sitecheck.cpp): thermal noise in the channel (-174 dBm/Hz + 10 log10
// of the bandwidth) plus a 6 dB noise figure is the floor; quiet up to 8 dB over it, noisy from 15 dB over it. At
// 62.5 kHz that is -112 and -105 dBm.
// A board with a receive amplifier (the Station G2) reads higher, so the node sends its own floor (radio.floor).
const noiseFloorOf = (bw) => Math.round(-174 + 10 * Math.log10((bw > 1 && bw < 2000 ? bw : 62.5) * 1000)) + 6;
const noiseWord = (nf, bw, floor) => { const f = Number.isFinite(floor) && floor < 0 ? floor : noiseFloorOf(bw); return nf <= f + 8 ? "quiet" : nf < f + 15 ? "some noise" : "noisy"; };
const SITE_TONE = { nofilter: "--green", wideband: "--amber", cavity: "--amber", notch: "--amber", wonthelp: "--red", maybe: "--muted", needdata: "--muted" };
const SITE_HELP = [
  ["What it measures", [
    "The node only listens: nothing is transmitted for the test, and its radio settings are put back when it is done. The check itself takes about two seconds; after it the node keeps watching 860-960 MHz for 24 hours, a few points a minute (about 35 ms off the channel each time).",
    "1. The noise floor over the last day: the node's own reading, the middle value of about one reading a second in each 5 minutes. (MeshCore's own floor number can freeze for a long time after a big jump in the noise, so the check doesn't use it.) It is the level the radio hears when nobody is talking. On MeshCore's 62.5 kHz channel quiet sites read about -115 to -120 dBm, and at -105 dBm or higher a site is noisy and weak signals get lost in it. A wider channel lets in more noise (3 dB for each doubling), so the node moves both lines up to match your bandwidth.",
    "2. An amplifier test, on the Heltec V4.3 and V4-R8, whose receive amplifier can be switched to bypass. The node reads the level with it on and off. A clean amplifier can't make what reaches the antenna sound worse; if it reads clearly more than the physics allows (4 dB or more over), the amplifier is being overloaded, and running with it off is a free fix while you sort out a filter.",
    "3. A gain test, on boards with no amplifier ahead of the radio chip. The radio reads the noise floor in its normal (boosted) receive gain and again with less gain. If it reads lower with less gain, the front end is being overloaded. On boards with an amplifier (Station G2, Heltec V4) this test hardly moves, so it isn't counted there.",
    "4. A scan from 860 to 960 MHz on a 250 kHz grid. Each check reads a quarter of it; the 24-hour watch reads the rest, so bursty signals like pagers get caught. A level counts if it is there now, or was strong on two separate passes. Strong signals just outside the band (cell towers at 869-894 MHz, pagers around 929-932 MHz) are what desense a LoRa receiver. What counts is how strong they are at the radio, not how far they stand above the band: the SX1262's data sheet figures put the start of overload at roughly -45 to -35 dBm, so the node calls -50 dBm or more strong, and adds up a wide carrier's slices because all of it hits the radio at once.",
  ]],
  ["Which filter, and why", [
    "Whole-band filter: a small board that passes all of 902-928 MHz. Fine against strong signals far from the band. Close to the band edges these boards cut only a little.",
    "Cavity filter tuned to your channel: much sharper. It's the answer when strong signals sit right next to the band. It is tuned for one channel, so it has to be retuned if your mesh moves channel.",
    "Notch filter: removes one strong signal and little else. Good for a single pager or a nearby transmitter.",
    "No filter: at a quiet site a filter only costs a little signal (its insertion loss, typically 0.5-2 dB). Leave it off.",
  ]],
  ["When a filter won't help", [
    "A bandpass filter lets through everything inside 902-928 MHz, so noise in the band passes it too. If the noise is in the band, look closer to home: the antenna, the coax and connectors (corroded joints make their own noise), the node's own power supply and USB cables, and other 915 MHz gear nearby.",
    "The periodic AGC reset (on the node's Radio settings) is free to try first. The MeshCore FAQ suggests it for a radio that goes deaf near strong transmitters.",
  ]],
  ["Getting a good answer", [
    "Run it on the radio where it lives, with its own antenna and coax, after it has been switched on for a day so the noise history is full.",
    "To prove a filter works: note the noise floor, which repeaters you hear and their SNR, fit the filter, and compare a day later at the same hours. Measured with the filter on, any clear SNR gain means it helps on receive; its loss on transmit is the price you pay.",
    "Intermodulation: two strong signals outside the band can mix inside the radio and land right on your channel (at 2 x one minus the other). The node checks every pair of strong signals it has seen; a filter that cuts either one ends it.",
    "The rejection figure is what brings the strongest signal down to -60 dBm at the radio, rounded up to a 10 dB tier. The node's level readings are coarse, so treat it as a minimum to look for, not a measurement.",
    "What it can't see: a filter already on the board hides what it has removed; the amplifier's own overload point isn't published, so only the amplifier test speaks to it; and the radio chip's overload figures are published only up to 10 MHz away, while cell and pager bands sit 17-42 MHz away.",
  ]],
  ["Being tested", [
    "This feature is being tested with the community. Its thresholds come from the SX1262 data sheet and published testing (CSRA's MeshCore noise-floor figures, RF Index filter sweeps), and they will be tuned from the test reports people send in: save one with the button above and post it in the Hoptics Discord. It is a guide to act on, not a lab measurement.",
  ]],
];
// ------------------------------------------------------------------ Reach: where your packets go (reach.js, shared with the other dashboards)
V.reach = {
  ui: null,
  build() {
    const TY = ["REQ", "RESP", "TEXT", "ACK", "ADVERT", "GROUP", "GDATA", "ANON", "PATH", "TRACE", "MULTI", "CTRL"];
    this.ui = HxReach.mount($("v-reach"), {
      me: () => { const n = me(), p = myPos(); return { name: n.name, key: n.pub || n.key, lat: p ? p.lat : null, lon: p ? p.lon : null, sf: S.snap && S.snap.radio && S.snap.radio.sf }; },
      nodes: () => [...S.nodes.values()].map((n) => ({ key: n.key, name: n.name, lat: n.lat, lon: n.lon, repeater: n.type === 2 || n.type === 3, heard: !!n.last })),
      packets: () => S.rfLog.map((r) => ({ seq: r.s, at: r.t, tx: !!r.me, type: TY.indexOf(r.ty), flood: r.fl && r.ty !== "TRACE", snr: r.me ? null : r.snr, hash8: r.id.slice(0, 8), r })),
      read: ({ r }) => ({ type: TY.indexOf(r.ty), flood: r.fl && r.ty !== "TRACE", path: r.fl && r.ty !== "TRACE" ? r.p.map((x) => x.toUpperCase()) : [], hash: r.id, cut: r.p.length < r.h }),
      server: () => { const u = (S.snap && S.snap.feed && S.snap.feed.url) || ""; return u.replace(/^\w+:\/\//, "").replace(/\/.*$/, ""); },
      setServer: async (h) => { const r = await API.settings({ feedServer: h }); if (!r.ok) throw new Error("Not saved: " + r.error); S.snap.feed = Object.assign({}, S.snap.feed, { url: h }); },
      ask: (k, a, d) => API.reach(k, a, d),
      advert: async () => { const r = await API.advert(true); if (!r.ok) throw new Error(r.error); },
      trace: (c) => API.trace(c),
    });
  },
  render() {},
};
// ------------------------------------------------------------------ Team: Chasqui, as on the radio's team page
V.team = {
  d: null, timer: 0, busy: false, skip: 0,
  build() {
    const v = $("v-team"), grid = el("div", "grid");
    this.off = card("Chasqui", "c12"); this.offTxt = this.off.appendChild(el("p", "muted"));
    this.you = card("Your status", "c6"); this.head = this.you.appendChild(el("div", "chqhead")); this.sub = this.you.appendChild(el("p", "muted"));
    this.stRow = this.you.appendChild(el("div", "siterow"));
    const ar = this.you.appendChild(el("div", "siterow"));
    const pos = el("button", "btn", "Share position"); pos.onclick = () => this.act("pos");
    this.helpBtn = el("button", "btn danger", "NEED HELP"); this.helpBtn.onclick = () => { if (confirm("Send NEED HELP to everyone on the team" + (this.d && this.d.fix ? ", with this radio's position?" : "? (no GPS fix: without a position)"))) this.act("help", { s: "" }); };
    ar.append(pos, this.helpBtn);
    this.ans = this.you.appendChild(el("div", "chqans"));
    this.rollC = card("Roll call", "c6"); this.rollTxt = this.rollC.appendChild(el("p", ""));
    this.rollBtn = this.rollC.appendChild(el("button", "btn primary", "Answer")); this.rollBtn.onclick = () => this.act("answer");
    this.qc = card("Quick reports", "c6", el("span", "dim", "sent with your position"));
    this.qRow = this.qc.appendChild(el("div", "chqquick"));
    this.set = card("On this radio", "c6");
    const br = this.set.appendChild(el("div", "siterow")); br.append(el("span", "muted", "Position beacon"));
    this.beacon = el("select");
    [["0", "Off"], ["1", "Smart: when you move"], ["2", "Every 5 minutes"], ["3", "Every 10 minutes"], ["4", "Every 15 minutes"]].forEach(([k, t]) => { const o = el("option", "", t); o.value = k; this.beacon.append(o); });
    this.beacon.onchange = () => this.act("beacon", { n: Number(this.beacon.value) }); br.append(this.beacon);
    const chk = (t, op) => { const l = el("label", "siterow"), c = el("input"); c.type = "checkbox"; c.onchange = () => this.act(op, { n: c.checked ? 1 : 0 }); l.append(c, el("span", "", t)); this.set.append(l); return c; };
    this.auto = chk("Answer roll calls for me after a minute", "auto"); this.rep = chk("Repeat NEED HELP until someone answers (every 30 s, 3 times)", "repeat");
    this.set.append(el("p", "muted", "Joining, leaving and the team code stay on the radio's screen (More > Messages > CHASQUI TEAM): the code never comes to this page."));
    this.mates = card("Teammates", "c12"); this.list = this.mates.appendChild(el("div", "chqlist"));
    this.marks = card("Markers and reports", "c12"); this.mlist = this.marks.appendChild(el("div", "chqlist"));
    const mr = this.marks.appendChild(el("div", "siterow"));
    this.mKind = el("select"); CHQ_MK.forEach((t, i) => { const o = el("option", "", t); o.value = String(i); this.mKind.append(o); });
    this.mLabel = el("input"); this.mLabel.maxLength = 24; this.mLabel.placeholder = "Label (optional)"; this.mLabel.autocomplete = "off";
    const mb = el("button", "btn", "Drop at my position"); mb.onclick = () => this.act("mark", { n: Number(this.mKind.value), s: this.mLabel.value });
    const mm = el("button", "btn", "Place on the map"); mm.onclick = () => { UI.go("map"); V.map.startPut(Number(this.mKind.value), this.mLabel.value); };
    mr.append(this.mKind, this.mLabel, mb, mm);
    grid.append(this.off, this.you, this.rollC, this.qc, this.set, this.mates, this.marks); v.append(grid);
    this.watch();
  },
  // the poll the Chasqui tab and the map share: it asks only while one of them is open. The map asks a radio that isn't
  // on a team only now and then, and one that can't be on a team just once
  watch() {
    this.load();
    if (!this.timer) this.timer = setInterval(() => {
      if (document.hidden) return;
      if (UI.view === "team") this.load();
      else if (UI.view === "map" && V.map.show.team && ((this.d && this.d.on) || (!(this.d && !this.d.level) && ++this.skip % 10 === 0))) this.load();
    }, 3000);
  },
  async act(op, extra) {
    if (this.busy) return; this.busy = true;
    const r = await API.chqDo(op, extra).catch(() => ({ ok: false, error: "No answer from the node" }));
    this.busy = false; toast(r.ok ? r.msg : r.error); this.load(); return r.ok;
  },
  async load() { const d = await API.chq().catch(() => null); if (d && typeof d === "object") { this.d = d; this.render(); if (UI.built.has("map")) V.map.setTeam(d); } },
  render() { if (this.d && UI.view === "team") this.draw(); },
  draw() {
    const d = this.d, on = !!d.on, me = Array.isArray(d.pos) ? { lat: d.pos[0], lon: d.pos[1] } : null;
    this.off.hidden = on; for (const c of [this.you, this.rollC, this.qc, this.set, this.mates, this.marks]) c.hidden = !on;
    if (!on) { this.offTxt.textContent = d.level ? "This radio isn't on a team. Join one on its screen: More > Messages > CHASQUI TEAM, with the team name and code from the command post." : "This radio has no Chasqui team page (a board without a screen): use the MeshCore app's private channel, or a Hoptics handheld."; return; }
    const st = (i) => (Array.isArray(d.st) && typeof d.st[i] === "string" && d.st[i]) || "?";
    this.you.querySelector("h3").firstChild.textContent = "Team: " + (d.team || "");
    this.head.textContent = d.my === 3 ? "NEEDS HELP" : st(d.my); this.head.style.color = css(CHQ_COL[d.my] || "--text");
    this.sub.textContent = (d.chan ? "" : "The team's channel is missing on the radio: leave and join again there. ") + (d.fix ? "GPS fix: your position goes with HELP, reports and roll-call answers." : "No GPS fix: HELP goes without a position.") + (d.busy ? " The mesh is busy: the beacon waits longer." : "");
    this.stRow.replaceChildren();
    (d.offered || []).forEach((o, i) => { if (!o) return; const b = el("button", "btn" + (d.my === i ? " primary" : ""), st(i)); b.onclick = () => this.act("status", { n: i }); this.stRow.append(b); });
    this.helpBtn.textContent = d.my === 3 ? "HELP SENT" : "NEED HELP";
    this.ans.replaceChildren();
    if (d.my === 3) { const a = Array.isArray(d.answers) ? d.answers : []; this.ans.append(el("b", "", a.length ? "Help is coming:" : "No answer yet. Set your status when you're safe.")); for (const x of a) this.ans.append(el("div", "", x)); this.ans.style.color = css(a.length ? "--green" : "--red"); }
    const rl = d.roll || {};
    this.rollTxt.textContent = rl.seq ? `#${rl.seq} from ${rl.from || "?"}, ${ago(nowS() - (rl.age || 0))}` + (rl.answered ? " · answered" : " · waiting for your answer") : "No roll call yet.";
    this.rollBtn.hidden = !rl.seq || rl.answered;
    this.qRow.replaceChildren();
    (d.quick || []).forEach((q, i) => { const b = el("button", "btn", Array.isArray(q) ? q[1] : "?"); b.onclick = () => this.act("quick", { n: i }); this.qRow.append(b); });
    if (document.activeElement !== this.beacon) this.beacon.value = String({ 0: 0, 1: 1, 5: 2, 10: 3, 15: 4 }[d.beacon] || 0);
    this.auto.checked = !!d.auto; this.rep.checked = !!d.repeat;
    const where = (p) => { if (!Array.isArray(p)) return "no position"; const t = { lat: p[0], lon: p[1] }; return me ? km(distKm(me, t)) + " " + compass(bearing(me, t)) : p[0].toFixed(5) + ", " + p[1].toFixed(5); };
    this.list.replaceChildren();
    const R = Array.isArray(d.runners) ? d.runners : [];
    if (!R.length) this.list.append(el("p", "muted", "No teammates heard yet. They show here as their messages arrive."));
    for (const u of R) {
      const r = el("div", "chqrow" + (u.help ? " help" : "")), dot = el("i"); dot.style.background = css(CHQ_COL[u.st] || "--muted");
      r.append(dot, el("b", "", u.n || "?"), el("span", "", st(u.st) + (u.ans ? " ✓" : "")), el("span", "muted", ago(nowS() - (u.age || 0)) + (u.hops >= 0 ? " · " + u.hops + " hop" + (u.hops === 1 ? "" : "s") : "")),
        el("span", "muted", where(u.pos) + (u.pos && u.page >= 900 ? ", " + ago(nowS() - u.page) : "")), el("span", "muted", u.note || ""));
      this.list.append(r);
    }
    this.mlist.replaceChildren();
    const M = Array.isArray(d.marks) ? d.marks : [];
    if (!M.length) this.mlist.append(el("p", "muted", "No markers or reports yet."));
    for (const m of M) {
      const r = el("div", "chqrow"), dot = el("i"); dot.style.background = css("--violet"); r.append(dot, el("b", "", CHQ_MK[m.k] || "Note"), el("span", "", m.l || ""), el("span", "muted", m.mine ? "you" : m.o || ""), el("span", "muted", where(m.pos)));
      if (m.mine) { const x = el("button", "btn sm", "Remove"); x.onclick = () => { if (confirm("Remove it from every map on the team?")) this.act("unmark", { s: m.id }); }; r.append(x); }
      this.mlist.append(r);
    }
  },
};

V.site = {
  rep: null, polling: 0,
  build() {
    const v = $("v-site"), grid = el("div", "grid");
    const pill = el("span", "pill", "TESTING"); pill.style.setProperty("--c", css("--amber"));
    const top = card("Site check: do I need a filter?", "c12", pill);
    this.head = top.appendChild(el("div", "sitehead"));
    this.verdict = this.head.appendChild(el("div", "siteverdict"));
    this.sub = this.head.appendChild(el("div", "muted sitesub"));
    const row = el("div", "siterow");
    this.btn = el("button", "btn primary", "Run the check");
    this.btn.onclick = () => this.run();
    this.note = el("span", "muted", "Listens for about 2 seconds, then watches for 24 hours. Nothing is sent.");
    row.append(this.btn, this.note); top.append(row);
    // help test it: the tester saves a report file and posts it; the node sends nothing anywhere
    const tc0 = card("Help test it", "c12");
    tc0.append(el("p", "muted", "The site check is being tested. Every report helps tune it. Run the check (best after the node has been on a day), fill in the boxes below, save the report and post the file in the Hoptics Discord's site check testing channel. If you fit a filter later, save one report before and one a day after, at about the same time of day."));
    tc0.append(el("p", "muted", "The file holds the check's numbers, the noise floor over the day, your board, firmware and radio settings, and what you type here. No node name, keys, position, contacts or messages."));
    const tr = el("div", "siterow");
    this.tSetup = el("input"); this.tSetup.maxLength = 60; this.tSetup.placeholder = "Your setup (e.g. roof mast 20 ft, 5 dBi, LMR-400)"; this.tSetup.autocomplete = "off";
    this.tFilter = el("select");
    for (const [k, t] of [["none", "No filter"], ["wideband", "Whole-band filter"], ["cavity", "Cavity filter"], ["notch", "Notch filter"], ["other", "Other filter"]]) { const o = el("option", "", t); o.value = k; this.tFilter.append(o); }
    this.tModel = el("input"); this.tModel.maxLength = 40; this.tModel.placeholder = "Filter make and model (if any)"; this.tModel.autocomplete = "off";
    const sv = el("button", "btn", "Save test report"); sv.onclick = () => this.saveReport();
    tr.append(this.tSetup, this.tFilter, this.tModel, sv); tc0.append(tr);
    const sc = card("Scan, 860-960 MHz", "c8", el("span", "dim", "level on a 250 kHz grid"));
    this.chart = new Chart(sc.appendChild(el("div")), { height: 230, type: "line", unit: " dBm", xTime: false, xFmt: (x) => Math.round(x) + " MHz", empty: "Run the check to see the scan" });
    const mc = card("Measurements", "c4"); this.meas = mc.appendChild(el("div", "kvlist"));
    const tc = card("What the node says", "c6"); this.text = tc.appendChild(el("div", "sitetext"));
    const fc = card("Measured filters that pass your channel", "c6"); this.filters = fc.appendChild(el("div"));
    const hc = card("How the check works", "c12"); this.help = hc.appendChild(el("div", "sitehelp"));
    for (const [h, ps] of SITE_HELP) {
      const d = el("details"); d.append(el("summary", "", h));
      for (const p of ps) d.append(el("p", "", p));
      this.help.append(d);
    }
    grid.append(top, tc0, sc, mc, tc, fc, hc); v.append(grid);
    this.load();
  },
  saveReport() {
    const r = this.rep;
    if (!r || !r.done) { toast("Run the check first"); return; }
    // plain text only, cut to length: it goes in a file other people will read
    const clip = (x, k) => String(x == null ? "" : x).replace(/[\u0000-\u001f\u007f]/g, " ").slice(0, k);
    const n = me(), rd = (S.snap && S.snap.radio) || {};
    const num = (x) => (Number.isFinite(x) ? x : null);
    const out = {
      format: "hoptics-sitecheck-report", v: 1, saved: new Date().toISOString(),
      fw: clip(n.fw, 64), board: clip(n.board, 64),
      radio: { freq: num(rd.freq), bw: num(rd.bw), sf: num(rd.sf), cr: num(rd.cr), tx: num(rd.tx), floor: num(rd.floor) },
      tester: { setup: clip(this.tSetup.value, 60), filter: clip(this.tFilter.value, 12), filterModel: clip(this.tModel.value, 40) },
      check: r,
    };
    const slug = clip(n.board, 30).replace(/[^A-Za-z0-9]+/g, "-").replace(/^-|-$/g, "") || "node";
    const a = el("a"); a.href = URL.createObjectURL(new Blob([JSON.stringify(out, null, 1)], { type: "application/json" }));
    a.download = "hoptics-sitecheck-" + slug + "-" + new Date().toISOString().slice(0, 16).replace(/[:T]/g, "-") + ".json"; a.click();
    toast("Report saved. Post the file in the Discord's site check testing channel.");
  },
  async load() {
    try { const r = await API.site(); if (r) { this.rep = r; this.show(); } } catch (e) { /* the next look tries again */ }
  },
  async run() {
    if (this.polling) return;
    const r = await API.siteRun();
    if (!r.ok) { toast(r.error); return; }
    const was = this.rep ? this.rep.ver : 0, t0 = Date.now();
    this.btn.disabled = true; this.btn.textContent = "Checking...";
    this.polling = setInterval(async () => { // the node is off the air for ~2 s, then the report is new
      let r2 = null;
      try { r2 = await API.site(); } catch (e) { }
      if ((r2 && r2.ver !== was && !r2.running) || Date.now() - t0 > 20000) {
        clearInterval(this.polling); this.polling = 0; this.btn.disabled = false;
        if (r2) { this.rep = r2; this.show(); }
        if (!r2 || r2.ver === was) { this.btn.textContent = "Run the check"; toast("No answer from the node, try again"); }
      }
    }, 1200);
  },
  show() {
    const r = this.rep;
    if (!r) return;
    this.btn.textContent = r.done ? "Run it again" : "Run the check";
    if (!r.done) {
      this.verdict.textContent = r.running ? "Checking..." : "Not run yet";
      this.verdict.style.color = css("--muted");
      this.sub.textContent = "Best after the node has been on for a day, on its own antenna.";
      return;
    }
    this.verdict.textContent = r.head;
    this.verdict.style.color = css(SITE_TONE[r.verdict] || "--text");
    const when = r.at ? new Date(r.at * 1000).toLocaleString([], { weekday: "short", hour: "2-digit", minute: "2-digit" }) : "";
    this.sub.textContent = "Confidence: " + r.conf + (when ? "  ·  checked " + when : "") + (r.busy ? "  ·  the radio was busy, run it again" : "");
    // the measurements, in words
    const kv = [], n = r.noise, g = r.gain, s = r.scan;
    if (n.median) kv.push(["Noise floor", n.median + " dBm typical, " + n.p95 + " worst"], ["Noise level", n.level + (n.n ? " (" + n.n + " readings)" : "")]);
    const a = r.amp || {}, im = r.im || {};
    if (a.has) kv.push(["Amplifier test", a.off + " (bypass) / " + a.on + " (on) dBm"], ["Means", a.kind === "overload" ? "amplifier overloaded (" + a.over + " dB over)" : "behaves (" + (a.over >= 0 ? "+" : "") + a.over + " dB)"]);
    if (g.has) kv.push(["Gain test", g.boosted + " / " + g.saving + " dBm"], ["Means", g.counts === false ? "not counted on this board" : g.kind === "overload" ? "front end overloaded" : g.kind === "external" ? "noise from outside" : g.kind === "receiver" ? "quiet: the radio's own noise" : "-"]);
    if (im.hit) kv.push(["Intermod", im.f1.toFixed(2) + " + " + im.f2.toFixed(2) + " MHz land on your channel"]);
    if (s.pts && s.pts.length) kv.push(["Watched", s.sweeps ? s.sweeps + " full sweeps" : "one quick look so far"]);
    if (s.pts && s.pts.length) kv.push(["In-band level", s.base + " dBm"], ["Strongest outside", s.dbm ? s.peak.toFixed(0) + " MHz, about " + s.dbm + " dBm" + (s.dbm >= s.strong ? (s.isolated ? " (one signal)" : "") : " (too weak to overload the radio)") : "nothing"]);
    if (r.rejection) kv.push(["Rejection needed", r.rejOver ? "more than 60 dB" : "about " + r.rejection + " dB"]);
    if (r.tune && ["cavity", "notch", "wideband"].includes(r.verdict)) kv.push(["Must pass", r.tune.toFixed(3) + " MHz"], ["Power rating", r.ratingW + " W or more"]);
    this.meas.replaceChildren();
    for (const [k, val] of kv) this.meas.append(el("span", "", k), el("span", "", String(val)));
    this.text.textContent = r.text;
    // the scan, with the in-band level and the "strong" line (an absolute level at the radio) to read it against
    if (s.pts && s.pts.some((y) => y < 0)) {
      const pts = s.pts.map((y, i) => [s.start + i * s.step, y]).filter((p) => p[1] < 0); // 0: not read yet
      const flat = (y) => [[pts[0][0], y], [pts[pts.length - 1][0], y]], strong = Number.isFinite(s.strong) ? s.strong : -50;
      this.chart.set([{ name: "Level", color: "--cyan", data: pts }, { name: "In-band level", color: "--green", data: flat(s.base) }, { name: "Strong (" + strong + " dBm)", color: "--amber", data: flat(strong) }]);
    } else this.chart.set([], { empty: "The scan didn't run (the radio was busy)" });
    this.filters.replaceChildren();
    if (!["cavity", "notch", "wideband"].includes(r.verdict)) this.filters.append(el("p", "muted", "None needed for this result."));
    else if (!r.filters.length) this.filters.append(el("p", "muted", "None of the measured filters pass " + r.tune.toFixed(3) + " MHz with room to spare. Ask a reputable local filter builder for one tuned to it."));
    else for (const f of r.filters) { const d = el("div", "sitefilter"); d.append(el("b", "", f.name), el("span", "muted", "  " + f.lo.toFixed(1) + "-" + f.hi.toFixed(1) + " MHz, " + (f.cavity ? "cavity" : "whole-band board"))); this.filters.append(d); }
  },
  render() { // a check started on the node's own screen shows up here too
    if (this.polling || Date.now() - (this.looked || 0) < 10000) return;
    this.looked = Date.now(); this.load();
  },
};

const Poll = {
  t: 0, fails: 0,
  justIn: 0, // set by a PIN the node accepted: if the first data doesn't follow, the sign-in screen says why
  hold: 0, // until then: an update is going up, or the node is restarting into it
  async tick() {
    clearTimeout(this.t);
    if (Date.now() < this.hold) { this.t = setTimeout(() => this.tick(), 1000); return; }
    try {
      const d = await API.state();
      if (!d) {
        if (this.justIn) loginNote("The node took the PIN, but this browser didn't send its sign-in back. Allow cookies for this address, and open the page by https:// and the node's own name or address.");
        this.justIn = 0; showLogin(); return;
      }
      this.justIn = 0;
      const was = this.fails;
      this.fails = 0;
      if (was > 3) UI.chips();
      const first = !S.snap;
      takeSnapshot(d);
      S.polledAt = Date.now(); // (the Firmware update card waits for data fetched after its upload)
      if (first) showApp();
      Feed.filter(d.feed); // before the feed starts, so nothing slips in unfiltered
      Feed.start(d.feed && d.feed.url); // no server set: stops
      UI.render();
    } catch (e) {
      this.fails++; // a missed answer now and then is normal on Wi-Fi: only a run of them shows (in the header chips)
      if (this.fails === 4) UI.chips();
      // the PIN was right but the node's data isn't coming: say so, with the reason, where the owner is looking
      if (this.justIn && !S.snap && this.fails >= 2) loginNote("Signed in, but the node isn't sending its data yet (" + ((e && e.message) || "no answer") + "). Still trying...");
    }
    this.t = setTimeout(() => this.tick(), document.hidden ? 10000 : 2000);
  },
};
function showApp() {
  $("login").classList.add("hidden"); $("app").classList.remove("hidden"); document.body.classList.add("app");
  UI.go((location.hash || "#overview").slice(1));
}
function showLogin() {
  Feed.stop(); S.snap = null;
  $("app").classList.add("hidden"); $("login").classList.remove("hidden"); document.body.classList.remove("app");
  const first = document.querySelector(".pin input"); if (first) setTimeout(() => first.focus(), 50);
}
// the background and header art (scene.js), in this page's colours
// themes (hoptics/web/themes.js, shared with the Hoptics dashboard): picked per browser. Hoptics keeps day / night;
// the other themes bring their own light or dark, so day mode is put aside while one is on and comes back with Hoptics.
HxTheme.init({ page: "mc" });
const sceneColors = () => HxTheme.scene(() => ({ line: css("--cyan"), acc: css("--cyan"), text: css("--text"), soft: css("--muted"), bg: css("--bg"), glow: document.body.classList.contains("day") ? 0.35 : 1 }));
HxScene.backdrop($("bg"), sceneColors);
HxScene.badge($("mark"), sceneColors);
function loginNote(t) { const e = $("loginErr"); if (e) e.textContent = t; }
function buildLogin() {
  const boxes = [...document.querySelectorAll(".pin input")], err = $("loginErr"), btn = $("loginBtn");
  const pin = () => boxes.map((b) => b.value).join("");
  boxes.forEach((b, i) => {
    b.addEventListener("input", () => { b.value = b.value.replace(/\D/g, "").slice(-1); if (b.value && i < boxes.length - 1) boxes[i + 1].focus(); if (pin().length === boxes.length) submit(); });
    b.addEventListener("keydown", (e) => { if (e.key === "Backspace" && !b.value && i) boxes[i - 1].focus(); if (e.key === "Enter") submit(); });
    b.addEventListener("paste", (e) => { const t = (e.clipboardData.getData("text") || "").replace(/\D/g, ""); if (t) { e.preventDefault(); boxes.forEach((x, k) => (x.value = t[k] || "")); if (t.length >= boxes.length) submit(); } });
  });
  async function submit() {
    if (pin().length !== boxes.length || btn.disabled) return;
    btn.disabled = true; btn.textContent = "Signing in..."; err.textContent = "";
    try {
      const r = await API.login(pin());
      if (r.ok) { boxes.forEach((b) => (b.value = "")); Poll.justIn = 1; Poll.fails = 0; Poll.tick(); }
      else { err.textContent = r.error || "That PIN didn't work"; if (r.wait) err.textContent += " Try again in " + r.wait + " s."; boxes.forEach((b) => (b.value = "")); boxes[0].focus(); }
    } catch (e) { err.textContent = "Couldn't reach the node."; }
    btn.disabled = false; btn.textContent = "Sign in";
  }
  btn.onclick = submit;
}
function buildShell() {
  const nav = $("nav");
  for (const [v, t] of VIEWS) {
    const b = el("button"); b.dataset.v = v; b.append(svgIcon(ICON[v]), el("span", "", t));
    if (v === "messages") { const bd = el("span", "badge hidden", "0"); bd.id = "msgBadge"; b.append(bd); }
    b.onclick = () => UI.go(v); nav.append(b);
  }
  const theme = () => { const day = document.body.classList.contains("day"); $("themeBtn").replaceChildren(svgIcon(day ? "M12 3a9 9 0 1 0 9 9 7 7 0 0 1-9-9z" : "M12 4V2m0 20v-2m8-8h2M2 12h2m13.7-5.7 1.4-1.4M4.9 19.1l1.4-1.4m0-11.4L4.9 4.9m14.2 14.2-1.4-1.4M12 7a5 5 0 1 1 0 10 5 5 0 0 1 0-10z")); };
  const dayFits = () => HxTheme.current === "hoptics" || HxTheme.current === "plain";
  if (store("day") === "1" && dayFits()) document.body.classList.add("day");
  theme(); $("themeBtn").classList.toggle("hidden", !dayFits());
  HxTheme.button($("themePick"));
  document.addEventListener("hxtheme", () => {
    document.body.classList.toggle("day", dayFits() && store("day") === "1"); $("themeBtn").classList.toggle("hidden", !dayFits()); theme();
    charts.forEach((c) => c.draw()); HxScene.recolor(); restyle(); if (S.snap) UI.render();
  });
  $("themeBtn").onclick = () => { document.body.classList.toggle("day"); store("day", document.body.classList.contains("day") ? "1" : "0"); theme(); charts.forEach((c) => c.draw()); HxScene.recolor(); restyle(); UI.render(); };
  $("logoutBtn").onclick = async () => { await API.logout(); showLogin(); };
  window.addEventListener("hashchange", () => { if (S.snap) UI.go(location.hash.slice(1)); });
  document.addEventListener("visibilitychange", () => { if (!document.hidden && S.snap) Poll.tick(); });
}
buildShell(); buildLogin();
if (DEMO && DEMO.autologin) Poll.tick(); else { showLogin(); Poll.tick(); }
