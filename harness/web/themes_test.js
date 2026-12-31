// The web themes: the shared list, nothing fetched, every older or broken saved pick lands on a theme that exists.
"use strict";
const fs = require("fs"), path = require("path");
let fails = 0, n = 0;
const ok = (c, m) => { n++; if (!c) { fails++; console.error("FAIL:", m); } };
const el = () => ({ style: {}, dataset: {}, children: [], classList: { add() {}, remove() {}, toggle() {} }, setAttribute() {}, append(...k) { this.children.push(...k); }, prepend() {}, remove() {}, addEventListener() {} });
let saved = null, writes = 0, fetched = 0;
global.window = global; global.addEventListener = () => {};
global.localStorage = { getItem: () => saved, setItem(k, v) { if (k === "hx.theme") { saved = v; writes++; } } };
global.CustomEvent = class { constructor(t, o) { this.type = t; this.detail = o && o.detail; } };
global.Image = class { set src(u) { fetched++; } };
global.document = { head: el(), body: el(), documentElement: el(), createElement: el, createElementNS: el,
  querySelector: () => null, querySelectorAll: () => [], getElementById: () => null, addEventListener() {}, dispatchEvent() {} };
const src = fs.readFileSync(path.join(__dirname, "../../hoptics/web/themes.js"), "utf8");
(0, eval)(src.replace(/^\s*(const|var|let)\s+HxTheme\s*=/m, "globalThis.HxTheme ="));

// the same names, in the same order, as the devices' screens
const names = fs.readFileSync(path.join(__dirname, "../../hoptics/ui/hx_themes.h"), "utf8").match(/THEME_NAMES\[TH_COUNT\] = \{([^}]*)\}/)[1].match(/"[^"]+"/g).map((s) => s.slice(1, -1));
ok(JSON.stringify(HxTheme.list().map((t) => t.name)) === JSON.stringify(names), "the web list is the devices' list");
ok(new Set(HxTheme.list().map((t) => t.id)).size === names.length, "every id is its own");

const start = (was) => { saved = was; writes = 0; HxTheme.init({ page: "mc" }); return HxTheme.current; };
for (const { id } of HxTheme.list()) { ok(start(id) === id && writes === 0, id + " is kept as it is"); }
const gone = { grid: "hoptics", outrun: "hoptics", hellfire: "hoptics", mesh: "hoptics", geometry: "hoptics", prism: "hoptics", nord: "hoptics", tokyo: "hoptics", catppuccin: "hoptics",
  vintage: "hoptics", topo: "hoptics", sonar: "hoptics", cartoon: "hoptics", winter: "hoptics", day: "epaper", hc: "epaper", night: "nightred", pixel: "8bit" };
for (const [old, now] of Object.entries(gone)) {
  ok(start(old) === now && saved === now, old + " becomes " + now + " and is saved");
  ok(start(saved) === now && writes === 0, old + ": starting again changes nothing");
}
for (const bad of ["", "__proto__", "constructor", "toString", "<img src=x onerror=1>", "x".repeat(9999)]) ok(start(bad) === "hoptics" && saved === "hoptics", "a bad saved pick becomes Hoptics: " + bad.slice(0, 20));
ok(start(null) === "hoptics" && writes === 0, "a new browser gets Hoptics and nothing is written");
global.localStorage.getItem = () => { throw new Error("blocked"); };
HxTheme.init({ page: "m7" }); ok(HxTheme.current === "hoptics", "storage blocked: Hoptics");

ok(HxTheme._cssFor("hoptics") === "", "Hoptics itself adds no CSS");
ok(HxTheme._cssFor("plain") === "body,body.day{--wall:var(--bg,#071016)}#bg,#sky,header canvas.mark,header .hxart,header .m7wrap{display:none}", "Plain only hides the background and the header art");
for (const page of ["mc", "m7", "mt"]) {
  HxTheme.init({ page });
  for (const { id } of HxTheme.list()) {
    HxTheme.set(id);
    const css = HxTheme._cssFor(id);
    ok(!/undefined|NaN|\[object/.test(css), `${page} ${id}: no holes in its CSS`);
    ok([...css.matchAll(/url\(\s*["']?([^"')]*)/g)].every((m) => m[1].startsWith("data:")), `${page} ${id}: only pictures and fonts that are in the file`);
  }
}
ok(fetched === 0 && !/new Image|fetch\(|XMLHttpRequest|languskhan\.github\.io/.test(src), "nothing is fetched");
console.log(fails ? `themes_test: ${fails} of ${n} failed` : `themes_test: ${n} checks passed`);
process.exit(fails ? 1 : 0);
