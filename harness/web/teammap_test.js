// The Chasqui team on the web page's Map: what /api/chq answers is strangers' text and numbers. The pins, and the map
// view itself on a stand-in page and canvas (hoptics/web/app.js). Run: node harness/web/teammap_test.js
"use strict";
const fs = require("fs"), path = require("path");
const src = fs.readFileSync(path.join(__dirname, "../../hoptics/web/app.js"), "utf8").replace(/\r\n/g, "\n");
let n = 0;
const ok = (c, m) => { n++; if (!c) { console.error("FAIL: " + m); process.exit(1); } };
const cut = (a, b) => { const i = src.indexOf(a), j = src.indexOf(b, i); ok(i >= 0 && j > i, "found " + a.slice(0, 30)); return src.slice(i, j); };
const pure = cut("// ---- team pins begin", "// ---- team pins end"), mapSrc = cut("V.map = {", "\n};\n") + "\n};", teamSrc = cut("V.team = {", "\n};\n") + "\n};";
const teamPins = new Function(pure + "; return teamPins;")();
const ST = ["OK", "MOVE", "RALLY", "HELP", "OUT", "S1", "S2", "S3"], P = [38.6, -121.3];
const team = (runners, marks) => ({ on: true, level: 2, st: ST, runners, marks });

// ---- off a team, or no team at all
for (const d of [null, undefined, {}, [], { on: false, runners: [{ n: "A", pos: P }] }, { on: 1, runners: [{ n: "A", pos: P }] }, { on: true }, team("x", {}), team([null, 1, "a", []], [null, 0, {}])])
  ok(teamPins(d, 1000).length === 0, "nothing to draw: " + JSON.stringify(d));

// ---- positions
for (const pos of [undefined, null, [], [1], "38,-121", { 0: 1, 1: 2 }, [null, null], ["38", "-121"], [91, 0], [-90.1, 0], [0, 181], [0, 0], [NaN, 1], [Infinity, 1], [[1], 2]])
  ok(teamPins(team([{ n: "A", st: 0, pos }], [{ o: "A", id: "abc", l: "x", k: 0, pos }]), 1000).length === 0, "no pin at " + JSON.stringify(pos));
ok(teamPins(team([{ n: "A", st: 0, pos: [90, -180] }], []), 1000).length === 1, "the edge of the world is on it");

// ---- what a pin says
let L = teamPins(team([{ n: "Sam", st: 3, help: true, age: 5, hops: 0, note: "ankle", pos: P, page: 7 }, { n: "Kai", st: 1, help: false, age: 40, hops: 2, note: "", pos: P, page: 60 }], [{ o: "Base", id: "a1z", l: "Oak", k: 2, age: 30, mine: false, pos: P }]), 1000);
ok(L.map((p) => p.name).join() === "Water: Oak,Kai,Sam", "markers first, the one who needs help last (on top)");
ok(L[0].mark && L[0].by === "Base" && L[0].seen === 970 && L[0].col === "--violet", "a marker");
ok(L[1].sub === "MOVE" && L[1].col === "--cyan" && L[1].hops === 2 && L[1].seen === 960 && L[1].posAt === 940 && !L[1].help, "a teammate");
ok(L[2].sub === "NEEDS HELP" && L[2].help && L[2].col === "--red" && L[2].note === "ankle", "who needs help");
for (const st of [-1, 8, 1.5, "0", "constructor", null, undefined, {}]) { const p = teamPins(team([{ n: "A", st, pos: P }], []), 1000)[0]; ok(p.col === "--muted" && p.sub === "Teammate", "status " + JSON.stringify(st)); }
for (const k of [-1, 6, 1.5, "length", null]) ok(teamPins(team([], [{ o: "A", id: "a", l: "", k, pos: P }]), 1000)[0].name === "Note", "marker kind " + k);
for (const x of [-1, "3", null, NaN]) { const p = teamPins(team([{ n: "A", st: 0, hops: x, age: x, page: x, pos: P }], []), 1000)[0]; ok(p.hops === -1 && p.seen === 0 && p.posAt === 0, "odd numbers " + x); }
const evil = '<img src=x onerror="alert(1)">', turn = "a\u202Eb\u0000c\u2066d\ne";
ok(teamPins(team([{ n: evil, st: 0, pos: P }], []), 1)[0].name === evil, "a hostile name stays text, as it is");
ok(teamPins(team([{ n: turn, st: 0, note: turn, pos: P }], []), 1)[0].name === "a b c d e", "no control characters, nothing that turns the text round");
ok([...teamPins(team([{ n: "🙂".repeat(500), st: 0, pos: P }], []), 1)[0].name].length === 32 && teamPins(team([], [{ o: "x".repeat(999), id: "a", l: "y".repeat(999), k: 5, pos: P }]), 1)[0].name.length === 30, "long text is cut, never through an emoji");
for (const v of [5, null, {}, [], true]) ok(teamPins(team([{ n: v, st: 0, note: v, pos: P }], [{ o: v, id: v, l: v, k: 0, pos: P }]), 1).length === 2, "text that isn't text: " + JSON.stringify(v));
ok(teamPins(team(Array(5000).fill({ n: "A", st: 0, pos: P }), Array(5000).fill({ o: "A", id: "a", l: "", k: 0, pos: P })), 1).length === 128, "at most 64 of each");

// ---- the map view, on a stand-in page: a node that throws if anyone writes HTML to it
class El {
  constructor(tag, cls, text) { this.tag = tag; this.kids = []; this.style = {}; this.text = text || ""; const set = new Set((cls || "").split(" ").filter(Boolean)); this.classList = { add: (c) => set.add(c), remove: (c) => set.delete(c), contains: (c) => set.has(c), toggle: (c, on) => (on ? set.add(c) : set.delete(c)) }; }
  append(...k) { this.kids.push(...k); } replaceChildren(...k) { this.kids = k; }
  set textContent(t) { this.text = String(t); this.kids = []; }
  get textContent() { return this.text + this.kids.map((k) => (typeof k === "string" ? k : k.textContent)).join("|"); }
  set innerHTML(x) { throw new Error("innerHTML"); } set outerHTML(x) { throw new Error("outerHTML"); } insertAdjacentHTML() { throw new Error("insertAdjacentHTML"); }
}
const host = new El("section"), drawn = [], rings = [];
const g = new Proxy({ measureText: (t) => ({ width: t.length * 6 }), fillText: (t, x) => { ok(Number.isFinite(x), "drawn at a real place"); drawn.push(t); }, arc(x, y, r) { this.r = r; }, stroke() { rings.push([this.strokeStyle, this.r]); }, r: 0 }, { get: (o, k) => (k in o ? o[k] : () => {}), set: (o, k, v) => { o[k] = v; return true; } });
const sentDo = []; let doOk = true;
let chq = null, asked = 0, tick = null, built = null;
const UI = { view: "map", built: new Set(["map"]) }, S = { snap: {}, beams: [], nodes: new Map() }, doc = { hidden: false };
class SlippyMap { constructor(h, o) { this.o = o; this.z = 12; built = this; } size() { return [800, 600]; } xy(la, lo) { return [400 + (lo - P[1]) * 1e4, 300 - (la - P[0]) * 1e4]; } render() { drawn.length = rings.length = 0; this.o.onDraw(g, this, 800, 600); } view() {} fit() {} overlay() {} }
const V = new Function("$", "el", "css", "svgIcon", "SlippyMap", "UI", "S", "API", "document", "innerWidth", "nowS", "myPos", "ago", "clamp", "km", "distKm", "bearing", "compass", "performance", "avatar", "NT", "NT_COLOR", "ptColor", "beamPoints", "toast", "setInterval", "requestAnimationFrame", "card", "seg", "fullBtn",
  "const V = {};" + pure + mapSrc + teamSrc + "return V;")(() => host, (t, c, x) => new El(t, c, x), (v) => v, () => new El("svg"), SlippyMap, UI, S, { chq: async () => { asked++; return chq; }, chqDo: async (op, x) => { sentDo.push([op, x]); return doOk ? { ok: true, msg: "Sent" } : { ok: false, error: "Too soon" }; } }, doc, 1000, () => 1000, () => null, (t) => 1000 - t + "s", (v, a, b) => Math.max(a, Math.min(b, v)),
  String, () => 0, () => 0, () => "N", { now: () => 0 }, () => new El("i"), {}, {}, () => "", () => [], () => {}, (f, ms) => { ok(ms === 3000, "the Chasqui poll's own pace"); ok(!tick, "one timer only"); tick = f; return 1; }, () => 0, () => new El("div"), () => new El("div"), () => new El("button"));
const settle = () => new Promise((r) => setImmediate(r));
(async () => {
  chq = { on: false, level: 2 };
  V.map.build(); await settle();
  ok(asked === 1 && drawn.length === 0 && V.map.pins.length === 0 && V.map.teamRow.classList.contains("hidden"), "off a team: nothing drawn, no layer to pick");
  for (let i = 0; i < 20; i++) tick(); await settle();
  ok(asked === 3, "off a team: asks only now and then, " + asked);
  chq = team([{ n: evil, st: 0, help: false, age: 5, hops: 1, note: evil, pos: P }, { n: "Sam", st: 3, help: true, age: 5, hops: 0, note: "", pos: [38.61, -121.3] }, { n: "Lost", st: 0 }], [{ o: evil, id: "a1z", l: evil.slice(0, 24), k: 1, age: 9, pos: [38.59, -121.3] }]);
  await V.team.load();
  ok(!V.map.teamRow.classList.contains("hidden") && V.map.show.team, "on a team: the layer is there, and on");
  ok(drawn.includes(evil) && drawn.includes("Sam NEEDS HELP") && drawn.includes("Hazard: " + evil.slice(0, 24)) && !drawn.join().includes("Lost"), "drawn as canvas text: " + drawn);
  ok(rings.some(([c, r]) => c === "--red" && r === 12), "a red ring round who needs help");
  asked = 0; tick(); await settle(); ok(asked === 1, "on a team: every tick");
  UI.view = "live"; tick(); await settle(); ok(asked === 1, "another tab: not asked"); UI.view = "map";
  doc.hidden = true; tick(); await settle(); ok(asked === 1, "page in the background: not asked"); doc.hidden = false;
  V.map.click(400, 300);
  ok(V.map.cardEl.textContent.includes(evil) && V.map.cardEl.textContent.includes("OK") && V.map.cardEl.textContent.includes("Hops|1") && !V.map.cardEl.classList.contains("hidden"), "a teammate's card: " + V.map.cardEl.textContent);
  chq.runners[0].hops = 3; await V.team.load(); ok(V.map.cardEl.textContent.includes("Hops|3"), "the open card follows");
  chq.runners.shift(); await V.team.load(); ok(V.map.cardEl.classList.contains("hidden") && !V.map.sel, "it closes when the teammate goes");
  V.map.click(400, 400); ok(V.map.cardEl.textContent.includes("Hazard") && V.map.cardEl.textContent.includes("Placed by|" + evil), "a marker's card");
  V.map.show.team = false; V.map.setTeam(chq); ok(!drawn.length && !V.map.sel, "layer off: nothing drawn");
  asked = 0; tick(); await settle(); ok(asked === 0, "layer off: not asked"); V.map.show.team = true;
  // ---- a new marker where the map is clicked
  const put = V.map.putBtn, card = V.map.cardEl, shut = () => card.classList.contains("hidden");
  V.map.setTeam(chq); ok(!put.classList.contains("hidden"), "on a team: markers can be placed");
  put.onclick(); ok(V.map.put && shut(), "waits for a click on the map");
  const [, at, kind, label, row] = card.kids, [send, no] = row.kids;
  await send.onclick(); ok(!sentDo.length, "nothing is sent before a place is picked");
  built.ll = () => ({ lat: 38.612345678, lon: -121.312345678 }); V.map.click(400, 300);
  ok(!shut() && at.textContent === "38.61235, -121.31235" && V.map.sel === V.map.put, "the place that was clicked, not the teammate there: " + at.textContent);
  built.ll = () => ({ lat: -12.5, lon: 190.25 }); V.map.click(10, 10); ok(at.textContent === "-12.50000, -169.75000", "a second click moves it; past the date line it wraps: " + at.textContent);
  kind.value = "2"; label.value = evil; doOk = false; await send.onclick();
  ok(sentDo.length === 1 && V.map.put && !shut() && label.value === evil, "refused by the radio: the card stays, with what was typed");
  doOk = true; await V.team.load(); ok(V.map.put && !shut(), "the poll doesn't close it");
  await send.onclick(); ok(JSON.stringify(sentDo[1]) === JSON.stringify(["mark", { n: 2, s: evil, la: -12.5, lo: -169.75 }]) && !V.map.put && shut(), "sent, and the card closes: " + JSON.stringify(sentDo[1]));
  V.map.startPut(3, "Camp"); ok(card.kids[2].value === "3" && card.kids[3].value === "Camp", "from the Team tab: its kind and label"); card.kids[4].kids[1].onclick(); ok(!V.map.put && shut() && sentDo.length === 2, "Cancel sends nothing");
  V.map.startPut(5, "");
  chq = { on: false, level: 0 }; await V.team.load(); ok(!V.map.put && put.classList.contains("hidden"), "off the team: no placing"); ok(!drawn.length && V.map.teamRow.classList.contains("hidden"), "left the team: gone from the map");
  asked = 0; for (let i = 0; i < 40; i++) tick(); await settle(); ok(asked === 0, "a board that can't be on a team isn't asked again");
  ok(!/innerHTML|outerHTML|insertAdjacentHTML|document\.write/.test(pure + mapSrc + teamSrc), "no HTML is built from anything here");
  console.log("teammap_test: " + n + " checks passed");
})().catch((e) => { console.error("FAIL:", e); process.exit(1); });
