// The command post's lines on the dashboard: what waits, what goes first, and that nothing is shown as done before the
// node has taken it. Also the alarm: whichever line says HELP. Run: node m7/harness/team_send_test.js
"use strict";
const fs = require("fs"), path = require("path"), vm = require("vm");
const html = fs.readFileSync(path.join(__dirname, "../web/hoptics.html"), "utf8").replace(/\r\n/g, "\n");
let n = 0;
const ok = (c, m) => { n++; if (!c) { console.error("FAIL: " + m); process.exit(1); } };
const cut = (a, b) => { const i = html.indexOf(a), j = html.indexOf(b, i); ok(i >= 0 && j > i, "found " + a.slice(0, 30)); return html.slice(i, j); };
const els = {}, el = (i) => (els[i] = els[i] || { value: "", textContent: "" });
let now = 1e12, timers = [], reply = "", sent = [], beeps = 0, hold = null;
class D extends Date { static now() { return now; } }
const ctx = { console, TextEncoder, Date: D, crypto: require("crypto").webcrypto, S: { viewer: false, self: { name: "Post", lat: 38, lon: -121 } }, tab: "", $: el,
  tmNow: () => Math.floor(now / 1000), tmLog() {}, tmSave() {}, tmGreet() {}, tmChan: () => 1, tmLblNamed: () => false, renderTeam() {}, safe() {}, latch() {}, tick() {}, count: () => beeps++,
  setTimeout: (f, ms) => timers.push([now + ms, f]), hxPost: async (u, b) => { if (hold) await hold; if (!reply) sent.push(b.text); return reply; } };
vm.createContext(ctx);
vm.runInContext(cut("// ---- chq pure begin", "// ---- chq pure end") + "\nvar TM=null;const tmBeep=()=>count();\n" + cut("const tmRun=", "\n") + "\n" + cut("function tmRunner(", "// a runner heard for the first time") + "\n" +
  cut("function tmSend(", "function chqDescribe") + "\nconst chqDescribe=l=>l;\n" + cut('// o.first', "function tmSend(") + cut('$("tmhelp").onclick', '$("tmrun").onchange') + cut('$("tmmark").onclick', '$("tmsetup").onclick') + "\nthis.X={tmRun,tmSend,tmFeed,tmMarkPut};", ctx);
const X = ctx.X, team = () => { ctx.TM = { key: "k", lbl: ["", "", "", "", "", "", ""], run: {}, marks: [], seen: [], greet: [], roll: { seq: 0 } }; X.tmRun.q.length = 0; X.tmRun.ack = {}; sent = []; timers = []; reply = ""; };
const flush = async () => { for (let i = 0; i < 20; i++) await null; };
const run = async (s) => { await flush(); for (const end = now + s * 1000; now < end; now += 500) { const due = timers.filter((t) => t[0] <= now); timers = timers.filter((t) => t[0] > now); due.forEach((t) => t[1]()); await flush(); } };
const say = (from, text, live = true) => { now += 1000; X.tmFeed({ ch: 1, from, text, t: now / 1000 }, [0, 0, 0, 0, 1], live); };
const answer = (name) => els.tmhelp.onclick({ target: { closest: () => ({ dataset: { ans: name } }) } });
const unmark = (id) => els.tmmine.onclick({ preventDefault() {}, target: { closest: () => ({ dataset: { unmark: id } }) } });
(async () => {
  for (const l of ["^P 38.6,-121.2 HELP", "^S HELP", "^A 5 HELP", "^H - fell"]) {
    team(); beeps = 0; say("Bo", l); ok(beeps === 1 && ctx.TM.run.Bo.help, "alarm for " + l); say("Bo", "^H - fell"); ok(beeps === 1, "one alarm");
    say("Bo", "^H -"); ok(ctx.TM.run.Bo.note === "fell", "what happened stays"); say("Bo", "^S OK"); say("Bo", "^H -"); ok(beeps === 2 && ctx.TM.run.Bo.note === "", "a new call");
  }
  team(); beeps = 0; say("Bo", "^S HELP", false); ok(!beeps, "no alarm for the catch-up");
  // answering goes first, and shows once the node took it
  team(); say("Bo", "^H - fell"); X.tmRun.last = now; for (let i = 0; i < 5; i++) X.tmSend("line " + i, true); answer("Bo"); answer("Bo");
  ok(X.tmRun.q.length === 6 && X.tmRun.q[0].line === "^K ACK Bo" && !ctx.TM.run.Bo.acked && X.tmRun.ack.Bo, "first, once, not answered yet");
  await run(8); ok(sent[0] === "^K ACK Bo" && ctx.TM.run.Bo.acked && !X.tmRun.ack.Bo, "answered once sent"); await run(60); ok(sent.length === 6, "the rest follow " + sent.length);
  // ... while another line is on its way
  team(); say("Bo", "^H -"); now += 1e5; let go; hold = new Promise((r) => (go = r)); X.tmSend("a"); X.tmSend("b"); answer("Bo"); hold = null; go(); await run(30); ok(sent.join() === "a,^K ACK Bo,b", "in order " + sent);
  // the node refuses: the button comes back
  team(); say("Bo", "^H -"); reply = "busy"; answer("Bo"); await run(60); ok(!ctx.TM.run.Bo.acked && !X.tmRun.ack.Bo && !X.tmRun.q.length, "not sent: can be tapped again");
  // full: lines sent by themselves give way, tapped ones never
  team(); now += 1e5; X.tmRun.last = now; for (let i = 0; i < 12; i++) X.tmSend("t" + i, i === 3); ok(X.tmSend("x") && !X.tmRun.q.some((q) => q.line === "t3"), "an automatic one gives way");
  ok(!X.tmSend("y") && !X.tmSend("z", true) && X.tmRun.q.length === 12 && X.tmRun.q[0].line === "t0", "the rest stay");
  // markers show, and go, only when the node has taken them
  team(); X.tmRun.last = now; Object.assign(el("tmmlat"), { value: "38.6" }); el("tmmlon").value = "-121.2"; el("tmmkind").value = "2"; el("tmmlabel").value = "Spring"; els.tmmark.onclick();
  ok(!ctx.TM.marks.length && X.tmRun.q.length === 1, "waiting"); await run(8); ok(ctx.TM.marks.length === 1 && ctx.TM.marks[0].mine, "placed");
  const id = ctx.TM.marks[0].id; reply = "busy"; unmark(id); unmark(id); ok(X.tmRun.q.length === 1 && ctx.TM.marks.length === 1, "removal waits, once"); await run(60); ok(ctx.TM.marks.length === 1, "not removed: still there");
  reply = ""; unmark(id); await run(8); ok(!ctx.TM.marks.length && sent[1] === "^M " + id + " DEL", "removed");
  // one teammate's markers can't push out this page's, or everyone else's
  X.tmMarkPut("Post", "aaa", 0, 1, 1, "", true); X.tmMarkPut("constructor", "bbb", 0, 1, 1, "", false); for (let i = 0; i < 99; i++) X.tmMarkPut("Bo", "z" + i, 0, 1, 1, "", false);
  ok(ctx.TM.marks.length === 64 && ctx.TM.marks[0].id === "aaa" && ctx.TM.marks[1].id === "bbb" && ctx.TM.marks[2].id === "z37", "the busy one's oldest go");
  console.log("team_send_test: " + n + " checks passed");
})().catch((e) => { console.error(e); process.exit(1); });
