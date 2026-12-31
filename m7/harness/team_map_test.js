// The Chasqui team on the dashboard's Live map: the pins (between the "team pins" markers in m7/web/hoptics.html), then
// the layer on a stand-in Leaflet. Names, labels and what the browser saved are all outside input.
// Run: node m7/harness/team_map_test.js
"use strict";
const fs = require("fs"), path = require("path"), vm = require("vm");
const html = fs.readFileSync(path.join(__dirname, "../web/hoptics.html"), "utf8").replace(/\r\n/g, "\n");
let n = 0;
const ok = (c, m) => { n++; if (!c) { console.error("FAIL: " + m); process.exit(1); } };
const cut = (a, b) => { const i = html.indexOf(a), j = html.indexOf(b, i); ok(i >= 0 && j > i, "found " + a.slice(0, 30)); return html.slice(i, j); };
const layerSrc = cut("const tmTip=", "function tmDrawMap()");
class El { constructor(t) { this.tag = t; this.kids = []; this.text = ""; this.hidden = true; this.checked = true; } append(...k) { this.kids.push(...k); } set textContent(t) { this.text = String(t); } get textContent() { return this.text + this.kids.map((k) => k.textContent).join("|"); } set innerHTML(x) { throw new Error("innerHTML"); } }
const els = {}, group = [];
class Mk { constructor(at, o) { ok(at.every(Number.isFinite), "a real place"); this.at = at; this.o = o; } bindTooltip(e, o) { ok(e instanceof El, "a node, not HTML"); this.tip = e.textContent; this.tipO = o; return this; } bindPopup(e) { ok(e instanceof El, "a node, not HTML"); this.pop = e.textContent; return this; } addTo(l) { group.push(this); return this; } isPopupOpen() { return !!this.open; } getPopup() { return (this.p = this.p || { options: {} }); } openPopup() { this.open = true; } }
const ctx = { console, TextEncoder, TM: null, S: { viewer: false }, mapReady: true, map: {}, TM_STC: ["#0", "#1", "#2", "#3", "#4", "#5", "#6", "#7"], $: (i) => (els[i] = els[i] || new El(i)), tmNow: () => 10000, document: { createElement: (t) => new El(t) },
  L: { circleMarker: (a, o) => new Mk(a, o), layerGroup: () => ({ addTo() { return this; }, eachLayer: (f) => group.forEach(f), clearLayers: () => { group.length = 0; } }) } };
vm.createContext(ctx);
vm.runInContext(cut("function ago(sec)", "\n") + "\n" + cut("// ---- chq pure begin", "// ---- chq pure end") + "\n" + layerSrc + "\nthis.X={tmPins,drawTeamLayer};", ctx);
const { tmPins, drawTeamLayer } = ctx.X, P = { lat: 38.6, lon: -121.3 }, lbl = ["", "", "", "", "", "", ""], evil = "<img src=x onerror=alert(1)>";
const T = (run, marks) => ({ lbl, run, marks: marks || [] }), runner = (o) => Object.assign({ st: 0, help: false, note: "", tpos: 9000, seen: 9500, hops: 2 }, P, o);

ok(tmPins(null, 1).length === 0 && tmPins(T({}), 1).length === 0, "no team, nobody on it");
for (const p of [{ lat: null, lon: null }, { lat: "38", lon: "-121" }, { lat: NaN }, { lat: 91 }, { lon: -181 }, { lat: 0, lon: 0 }, { lat: Infinity }, { lat: undefined }, { lat: {} }])
  ok(tmPins(T({ A: runner(p) }, [Object.assign({ owner: "A", id: "abc", kind: 0, label: "", t: 1 }, P, p)]), 10000).length === 0, "no pin at " + JSON.stringify(p));
ok(tmPins(T({ A: null, B: 5, C: "x", D: [] }, [null, 1, "x", []]), 1).length === 0, "saved rubbish is skipped");
let L = tmPins(T({ Sam: runner({ st: 3, help: true, hops: 0 }), Kai: runner({ st: 1 }) }, [Object.assign({ owner: "Base", id: "a1z", kind: 2, label: "Oak", t: 9990 }, P)]), 10000);
ok(L.length === 3 && L[0].mark && L[1].rows[0] === "Kai" && L[2].help, "markers first, who needs help on top");
ok(L[0].rows.join() === "WATER: Oak,Placed by Base,Age: under a minute ago", "a marker's card " + L[0].rows);
ok(L[1].rows.join() === "Kai,Status: MOVE,Heard: 8 min ago,Position: 17 min ago,Hops: 2" && L[1].old && L[1].col === "#1", "a runner's card " + L[1].rows);
ok(L[2].rows[1] === "Status: NEEDS HELP" && L[2].rows[4] === "Hops: direct", "who needs help");
for (const st of [-1, 8, 1.5, "0", "constructor", null]) ok(tmPins(T({ A: runner({ st }) }), 10000)[0].col === "#9aa7b4", "status " + st);
for (const kind of [-1, 6, "length", null]) ok(tmPins(T({}, [Object.assign({ owner: "A", id: "a", kind, label: "", t: 1 }, P)]), 10000)[0].rows[0] === "NOTE", "marker kind " + kind);
for (const v of [null, "x", -1, NaN, {}]) ok(tmPins(T({ A: runner({ tpos: v, seen: v, hops: v }) }), 10000)[0].rows.join().includes("Heard: -"), "odd numbers " + JSON.stringify(v));

// ---- the layer
const draw = (t, viewer) => { ctx.TM = t; ctx.S.viewer = !!viewer; drawTeamLayer(); };
draw(null); ok(group.length === 0 && els.showteaml.hidden, "no team: nothing drawn, no box");
const run = { [evil]: runner({ note: evil }), Sam: runner({ st: 3, help: true }) }, marks = [Object.assign({ owner: evil, id: "a1z", kind: 1, label: evil.slice(0, 24), t: 5 }, P)];
draw(T(run, marks)); ok(group.length === 4 && !els.showteaml.hidden, "marker, runner, ring and runner: " + group.length);
ok(group.some((m) => m.tip && m.tip.startsWith(evil)) && group.some((m) => m.pop && m.pop.includes("Note: " + evil)), "hostile text shown as text");
ok(group.some((m) => m.o.radius === 14 && m.o.color === "#ff5b5b" && !m.o.fill) && group.filter((m) => m.tipO && m.tipO.permanent).length === 1, "a red ring and a lasting label for who needs help");
const first = group[0]; draw(T(run, marks)); ok(group[0] === first, "not drawn again when nothing changed");
group.find((m) => m.tip && m.tip.startsWith("Sam")).open = true; run.Sam = runner({ st: 3, help: true, hops: 5 }); draw(T(run, marks));
ok(group.some((m) => m.open && m.pop.includes("Hops: 5") && m.p.options.autoPan === false), "an open card follows, and the map stays put");
els.showteam.checked = false; draw(T(run, marks)); ok(group.length === 0, "box unticked: nothing"); els.showteam.checked = true;
draw(T(run, marks)); ok(group.length === 4, "and back"); draw(T(run, marks), true); ok(group.length === 0 && els.showteaml.hidden, "a viewer never sees the team");
ok(!/innerHTML|outerHTML|insertAdjacentHTML/.test(layerSrc), "no HTML is built here");
console.log("team_map_test: " + n + " checks passed");
