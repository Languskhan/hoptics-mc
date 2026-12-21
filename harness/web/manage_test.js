// The Manage tab's Settings page against a pretend repeater: it reads by itself for an admin, says so to a guest,
// stops when nothing answers, and keeps hostile answers as plain text.
"use strict";
const fs = require("fs"), path = require("path");
let fails = 0, n = 0;
const ok = (c, m) => { n++; if (!c) { fails++; console.error("FAIL:", m); } };
class Node {
  constructor(tag, text) { this.tagName = tag.toUpperCase(); this.kids = text ? [text] : []; this.style = {}; this.dataset = {}; this.value = ""; this.selectionStart = this.selectionEnd = 0; }
  append(...k) { this.kids.push(...k); }
  replaceChildren(...k) { if (this.contains(document.activeElement)) document.activeElement = null; this.kids = k; }
  contains(x) { return !!x && (x === this || this.kids.some((k) => k instanceof Node && k.contains(x))); }
  focus() { document.activeElement = this; }
  setSelectionRange(a, b) { this.selectionStart = a; this.selectionEnd = b; }
  all(f) { return this.kids.filter((k) => k instanceof Node).flatMap((k) => [...(f(k) ? [k] : []), ...k.all(f)]); }
  get textContent() { return this.kids.map((k) => k instanceof Node ? k.textContent : k).join(" "); }
  set textContent(t) { this.kids = t ? [t] : []; }
}
const document = { activeElement: null, hidden: false };
const src = fs.readFileSync(path.join(__dirname, "../../hoptics/web/app.js"), "utf8");
const from = src.indexOf("V.manage = {"), to = src.indexOf("\n};\n", from) + 4;
ok(from > 0 && to > from, "found V.manage in app.js");
const SETS = ["name", "lat", "lon", "radio", "tx", "repeat", "af"].map((k) => ({ l: k, k, t: k === "repeat" ? 2 : 0 }));
const tick = () => new Promise((r) => setImmediate(r));

async function run({ perms = 3, hops = 0, answer, steps = 60, each, refuse, sets = SETS }) {
  document.activeElement = null;
  const sent = [], st = { on: true, k: "aabbccddeeff", name: "R", type: "repeater", state: "in", perms, hops, asking: "", busy: false, ls: 0, log: [], sets };
  const add = (l) => { st.ls++; st.log.push(l); };
  const API = {
    async remote(a, k, x) { if (a !== "cmd") return { ok: true }; if (st.busy) return { ok: false, error: "busy" }; if (refuse && refuse(x.x)) { sent.push(x.x); return { ok: false, error: refuse(x.x) }; } sent.push(x.x); add("> " + x.x); st.busy = true; return { ok: true }; },
    async remoteState() { return JSON.parse(JSON.stringify(st)); },
  };
  const V = {}, el = (t, c, x) => new Node(t, x);
  new Function("V", "API", "UI", "S", "DEMO", "document", "el", "seg", "toast", "ago", "nowS", "NT", "card", "$", "confirm", src.slice(from, to))(
    V, API, { view: "manage" }, { nodes: new Map() }, null, document, el, () => new Node("div"), () => {}, String, () => 0, {}, null, null, () => true);
  const m = V.manage; m.sel = new Node("select"); m.note = new Node("p"); m.panel = new Node("div"); m.key = st.k; m.tab = "settings";
  for (let i = 0; i < steps; i++) {
    await m.poll(); await tick();
    if (each) each(m, i, sent);
    if (st.busy) { const a = answer(sent[sent.length - 1], sent.length); st.busy = false; add(a === null ? "! no answer" : a); }
  }
  return { m, sent, text: m.panel.textContent, field: (k) => m.panel.all((x) => x.dataset.k === k)[0] };
}

(async () => {
  let r = await run({ answer: (c) => "> v-" + c.slice(4) });
  ok(r.sent.join() === SETS.map((s) => "get " + s.k).join(), "an admin's settings are read once each, by themselves: " + r.sent);
  ok(r.field("name").value === "v-name" && r.field("af").value === "v-af", "the values land in their own boxes");
  ok(!/to go|No answer/.test(r.text), "nothing left over when all answered");

  { // rows with a command of their own (the repeater's gps ones): asked with it, and a number's note dropped
    const G = [{ l: "Location", k: "gps.advert", t: 3, o: "Not shared\nSaved\nGPS", v: "none\nprefs\nshare", c: "gps advert" },
      { l: "Every", k: "gps.period", t: 1, c: "gps period" }, { l: "Name", k: "name", t: 0 }];
    const g = await run({ sets: G, answer: (c) => ({ "gps advert": "> share", "gps period": "> 0 (continuous)", "get name": "> Ridge (north)" })[c] });
    ok(g.sent.join() === "gps advert,gps period,get name", "asked with their own commands: " + g.sent);
    ok(g.m.vals["gps.period"] === "0" && g.m.vals["gps.advert"] === "share" && g.m.vals["name"] === "Ridge (north)", "a number keeps only the number, text keeps all: " + JSON.stringify(g.m.vals));
    const e = await run({ sets: G, answer: (c) => c === "get name" ? "> x" : "Error, unknown command" });
    ok(e.m.vals["gps.period"] === "\u0001" && e.sent.length === 3, "a node without them says so, and the rest still load");
  }
  r = await run({ perms: 0, answer: () => null });
  ok(r.sent.length === 0 && /admin password/.test(r.text) && !r.field("name"), "a guest is told why, and nothing is sent");

  r = await run({ hops: -1, answer: () => "> x" });
  ok(r.sent.length === 0 && /Press Read all/.test(r.text), "no route yet: it waits for the button");

  r = await run({ answer: () => null });
  ok(r.sent.length === 3 && /stopped answering/.test(r.text), "silence stops it after three: " + r.sent.length);

  r = await run({ answer: (c) => c === "get lat" ? null : "> 1" });
  ok(r.sent.length === SETS.length + 1 && r.sent[r.sent.length - 1] === "get lat" && /1 got no answer/.test(r.text) && r.m.noAns.has("lat"), "one that never answers is asked once more, after the rest: " + r.sent);

  let lost = 0;
  r = await run({ answer: (c) => c === "get lat" && !lost++ ? null : "> 1" });
  ok(r.field("lat").value === "1" && !/No answer|got no answer/.test(r.text), "an answer lost on the air is fetched on the second go");

  r = await run({ answer: () => "> 1", refuse: () => "Couldn't send: the radio is busy" });
  ok(r.sent.length === 3 && /This radio didn't send it: Couldn't send: the radio is busy/.test(r.text) && !/stopped answering/.test(r.text), "when this radio won't send, the page says that and doesn't blame the repeater");

  r = await run({ answer: () => null, steps: 80, each: (m, i) => { if (i === 40) m.readSets(); } });
  ok(r.sent.length === 6, "Read all tries again after it stopped: " + r.sent.length);

  r = await run({ answer: (c) => c === "get tx" ? "??: tx" : c === "get name" ? "> <img src=x onerror=alert(1)>" : "> 1" });
  ok(r.field("tx").disabled === true, "a setting its firmware lacks is greyed out");
  ok(r.field("name").value === "<img src=x onerror=alert(1)>", "markup stays text in the box");

  r = await run({ answer: () => "> 1", each: (m, i) => { if (i === 1) { m.cmd("set name A"); m.cmd("set af 2"); } } });
  const at = r.sent.indexOf("set name A");
  ok(at > 0 && at < 4 && r.sent[at + 1] === "set af 2" && r.sent.length === SETS.length + 2, "a save goes ahead of the reads still waiting, in order: " + r.sent);

  let typed;
  r = await run({ answer: () => "> 1", each: (m, i) => { if (i === 2) { typed = m.panel.all((x) => x.dataset.k === "af")[0]; typed.focus(); typed.value = "2.5"; typed.oninput(); typed.setSelectionRange(1, 2); } } });
  const f = r.field("af");
  ok(f !== typed && document.activeElement === f && f.value === "2.5" && f.selectionStart === 1 && f.selectionEnd === 2, "typing carries on while answers come in");

  let list, kept = true;
  r = await run({ answer: () => "> on", each: (m, i) => { if (i === 2) { list = m.panel.all((x) => x.dataset.k === "repeat")[0]; list.focus(); } if (i === 4) kept = m.panel.contains(list); } });
  ok(kept, "an open list isn't shut while answers come in");
  ok(!/to go/.test(r.text) && r.field("af").value === "on", "and the page catches up afterwards");

  console.log(fails ? `manage_test: ${fails} of ${n} failed` : `manage_test: ${n} checks passed`);
  process.exit(fails ? 1 : 0);
})();
