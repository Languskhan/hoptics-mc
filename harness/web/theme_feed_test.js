// HxTheme.feed: the M7 page hands the theme this node's name and the last packet's SNR. Both are outside input.
// Checks that hostile names only ever reach the drawing as the letters A-Z and that a bad SNR is ignored.
"use strict";
const fs = require("fs"), path = require("path");
let fails = 0, n = 0;
const ok = (c, m) => { n++; if (!c) { fails++; console.error("FAIL:", m); } };
const el = () => ({ style: {}, dataset: {}, children: [], classList: { add() {}, remove() {}, toggle() {} }, setAttribute() {}, append(...k) { this.children.push(...k); }, prepend() {}, remove() {}, addEventListener() {} });
global.window = global; global.addEventListener = () => {}; global.removeEventListener = () => {};
global.matchMedia = () => ({ matches: true, addEventListener() {} });
global.localStorage = { getItem: () => "mesh", setItem() {} };
global.CustomEvent = class { constructor(t, o) { this.type = t; this.detail = o && o.detail; } };
global.getComputedStyle = () => ({ position: "relative" });
global.requestAnimationFrame = () => 0; global.cancelAnimationFrame = () => {};
global.document = { head: el(), body: el(), documentElement: el(), hidden: false, createElement: el, createElementNS: el,
  querySelector: () => null, querySelectorAll: () => [], getElementById: () => null, addEventListener() {}, dispatchEvent() {} };
const src = fs.readFileSync(path.join(__dirname, "../../hoptics/web/themes.js"), "utf8");
(0, eval)(src.replace(/^\s*(const|var|let)\s+HxTheme\s*=/m, "globalThis.HxTheme ="));
HxTheme.init({ page: "m7" });
const sigilText = () => { // the letters drawn in the mesh theme's sigil: every <text> in every SVG of the CSS
  const css = HxTheme._cssFor("mesh"), out = [];
  for (const m of css.matchAll(/data:image\/svg\+xml,([^")]+)/g)) { const s = decodeURIComponent(m[1]); if (s.includes("r='87'") || s.includes("r='76'")) out.push(s); }
  return out.join("");
};
const hostile = ['<svg onload=alert(1)>', "'\")};body{x:url(//evil)}", "\u0000￿" + "Z".repeat(5000), "a</text><script>x()</script>", "🔥 Bluffs OV 🔥"];
for (const h of hostile) {
  HxTheme.feed({ name: h, snr: 3 });
  const s = sigilText();
  ok(!/<script|onload|evil|url\(/i.test(s), "name markup leaked into the sigil: " + JSON.stringify(h.slice(0, 40)));
  ok(!/[^A-Z]<\/text>/.test(s.replace(/<text[^>]*>([A-Z])<\/text>/g, "")), "sigil text is not just A-Z for " + JSON.stringify(h.slice(0, 40)));
}
HxTheme.feed({ name: "", snr: 0 }); ok(sigilText().length > 0, "empty name still draws the sigil (falls back to Hail the Mesh)");
for (const bad of [NaN, Infinity, -Infinity, "9", null, undefined, {}, 1e308]) HxTheme.feed({ name: "x", snr: bad }); // must not throw
HxTheme.feed(null); HxTheme.feed("x"); HxTheme.feed(42);
ok(true, "bad feeds did not throw");
// "No background": only the page's background and the header art go; it is saved like any theme and fetches nothing
let saved = null, fetched = 0;
global.localStorage.setItem = (k, v) => { if (k === "hx.theme") saved = v; };
global.Image = class { set src(u) { fetched++; } };
HxTheme.set("plain");
ok(HxTheme.current === "plain" && saved === "plain", "No background is picked and saved like the other themes");
ok(HxTheme._cssFor("plain") === "body,body.day{--wall:var(--bg,#071016)}#bg,#sky,header canvas.mark,header .hxart,header .m7wrap{display:none}", "No background only hides the background and the header art");
ok(HxTheme._cssFor("hoptics") === "", "Hoptics itself adds no CSS");
ok(fetched === 0, "No background fetches no artwork");
console.log(fails ? `theme_feed_test: ${fails} of ${n} failed` : `theme_feed_test: ${n} checks passed`);
process.exit(fails ? 1 : 0);
