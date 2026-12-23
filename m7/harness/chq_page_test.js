// The dashboard page's Chasqui lines against hoptics/ui/chq_fmt.h: the page's parser and builders (between the
// "chq pure" markers in m7/web/hoptics.html) run over handwritten and random lines, and every answer must match the C
// header's, which chq_ref.c prints (built here with ASan/UBSan). Run: node m7/harness/chq_page_test.js
"use strict";
const fs = require("fs"), path = require("path"), cp = require("child_process"), vm = require("vm");
const here = __dirname, html = fs.readFileSync(path.join(here, "../web/hoptics.html"), "utf8");
const a = html.indexOf("// ---- chq pure begin"), b = html.indexOf("// ---- chq pure end");
if (a < 0 || b < a) throw new Error("chq pure markers not found in hoptics.html");
const ctx = { TextEncoder, console };
vm.createContext(ctx);
vm.runInContext(html.slice(a, b) + "\nthis.X={CHQ,chqParse,chqClean,chqMakePos,chqMakeStat,chqMakeLabels,chqMakeRoll,chqMakeReroll,chqMakeKnow,chqMakeQlist,chqMakeMark,chqMakeUnmark,chqCodeMake,chqCodeParse,chqLL};", ctx);
const X = ctx.X;
const ref = "/tmp/hx_chq_ref";
cp.execFileSync(process.env.CC || "gcc", ["-O1", "-fsanitize=address,undefined", "-fno-sanitize-recover=all", "-o", ref, path.join(here, "chq_ref.c"), "-lm"], { stdio: "inherit" });
const runC = (lines, mode) => cp.execFileSync(ref, mode ? [mode] : [], { input: lines.join("\n") + "\n", maxBuffer: 1 << 26 }).toString("utf8").split("\n").slice(0, lines.length);

// ---- parsing
const pr = (s) => String(s).replace(/[\\|]/g, (c) => "\\" + c);
function jsRepr(line) {
  const m = X.chqParse(line);
  if (!m) return "X";
  let o = `${m.type}|${m.st}|${m.kind}|${m.has_pos ? 1 : 0}|` + (m.has_pos ? `${m.lat.toFixed(5)}|${m.lon.toFixed(5)}|` : "-|-|");
  o += `${m.seq}|${pr(m.id)}|${pr(m.note)}|`;
  if (m.labels) o += m.labels.map((l) => pr(l) + ";").join("");
  o += `|${pr(m.key)}|${pr(m.names)}|${m.qfirst}|${m.qtotal}|` + m.quick.map(([k, t]) => pr(k) + "=" + pr(t) + ";").join("");
  return o;
}
const hand = [
  "^P 38.67851,-121.22580 OK", "^P 38.67851,-121.22580 HELP", "^P 38.678512,-121.2 OK", "^P 0,0 OK", "^P 0.00001,0 OK", "^P 91,0 OK", "^P 38.6,-181 OK",
  "^P 38.,1 OK", "^P .5,1 OK", "^P 1234,1 OK", "^P 1,2 OK extra", "^P  1,2 OK", "^P 1,2  OK", "^P 1,2,3 OK", "^P -1,-2 S3", "^P 1e3,2 OK", "^P 1,2 ok",
  "^S OK", "^S MOVE going to the ridge", "^S OK  two spaces", "^S HELP", "^S NOPE", "^S OK ", "^S", "^S ", "^S OK \u0001ctl\u007fdel",
  "^S OK " + "x".repeat(60), "^S OK " + "é".repeat(30), "^S OK 🙂🙂🙂 emoji " + "🙂".repeat(15),
  "^H -", "^H - twisted ankle", "^H 38.1,-121.2 at the creek", "^H nowhere", "^H",
  "^R 1", "^R 999", "^R 1000", "^R 0", "^R 007", "^R 5 Mara,Tomas", "^R 5 ,Mara", "^R 5 Mara,,Tomas", "^R 5 Mara,", "^R 5  Mara", "^R 1a",
  "^A 5 OK", "^A 5 OK 38.1,-121.2", "^A 5 OK 38.1,-121.2 x", "^A 5", "^A 5 NO", "^A 5 OK nope", "^A 1000 OK",
  "^M abc RALLY 38.1,-121.2", "^M abc RALLY 38.1,-121.2 Meet here at noon please friends", "^M abc DEL", "^M abc DEL x", "^M ABC DEL", "^M ab RALLY 1,2", "^M abc FOO 1,2", "^M abc HAZ",
  "^T SPOT all quiet", "^T NEED", "^T WELFARE " + "w".repeat(100), "^T FOO x",
  "^Q HERE 38.1,-121.2", "^Q HERE - I'm here", "^Q here -", "^Q TOOLONGKEY -", "^Q WATER 38.1,-121.2 Need water now please hurry up", "^Q HERE", "^Q HERE nowhere",
  "^K ACK Mara", "^K ENRT Tomas Lopez", "^K HEARD", "^K HEARD  ", "^K NOPE Mara", "^K ACK " + "n".repeat(40),
  "^L Fine|Moving|Rally|Done|Water|Fuel|Rest", "^L ||||||", "^L a|b|c|d|e|f", "^L a|b|c|d|e|f|g|h", "^L  a|b|c|d|e|f|g", "^L 12345678901|b|c|d|e|f|g", "^L 1234567890|b|c|d|e|f|g",
  "^L", "^L ", "^L é|b|c|d|e|f|g",
  "^U 1/2 HERE=I'm here|CP=At checkpoint", "^U 2/2 WATER=Need water", "^U 1/1 A=b", "^U 2/1 A=b", "^U 1/9 A=b", "^U 1/2 A=b|C=d|E=f", "^U 1/3 A=b|", "^U 1/3 =b", "^U 1/3 A=",
  "^U 1/3 a=b", "^U 1/3 A=b=c", "^U 1/3 A= b", "^U 1/3 A=" + "x".repeat(19), "^U 1/3 A=" + "x".repeat(18), "^U 1/8 ", "^U 1/8", "^U 1/8 A",
  "hello", "", "^", "^P", "^Z thing", "^^ x", " ^S OK", "^S OK " + "y".repeat(160),
];
// random lines: a real line, then letters swapped, dropped or doubled
const rnd = (() => { let s = 12345; return () => ((s = (s * 1103515245 + 12345) >>> 0) / 4294967296); })();
const alpha = "^PSHRAMTQKLU 0123456789.,-|=/ abcxyzOKMOVEHELPDELRALLYHAZWATERMEDCPNOTESPOTACKENRTHEARDé🙂\u0001";
const chars = [...alpha];
const corpus = hand.slice();
for (let i = 0; i < 60000; i++) {
  let s = [...hand[Math.floor(rnd() * hand.length)]];
  const k = 1 + Math.floor(rnd() * 4);
  for (let j = 0; j < k; j++) {
    const at = Math.floor(rnd() * (s.length + 1)), r = rnd();
    if (r < 0.35) s.splice(at, 1);
    else if (r < 0.7) s.splice(at, 0, chars[Math.floor(rnd() * chars.length)]);
    else s.splice(at, 1, chars[Math.floor(rnd() * chars.length)]);
  }
  corpus.push(s.join("").replace(/\n/g, " "));
}
const want = runC(corpus);
let bad = 0, parsed = 0;
corpus.forEach((l, i) => {
  const got = jsRepr(l);
  if (got !== "X") parsed++;
  if (got !== want[i]) { if (bad++ < 12) console.log("MISMATCH", JSON.stringify(l), "\n  js:", got, "\n   c:", want[i]); }
});
console.log(`parse: ${corpus.length} lines, ${parsed} Chasqui, ${bad} mismatches`);

// ---- building
const tab = (...f) => f.join("\t");
const cmds = [], js = [];
const add = (cmd, fn) => { cmds.push(cmd); js.push(fn()); };
add(tab("pos", "38.678512", "-121.225804", "0"), () => X.chqMakePos(38.678512, -121.225804, 0));
add(tab("pos", "-0.000001", "12.300004", "4"), () => X.chqMakePos(-0.000001, 12.300004, 4));
add(tab("stat", "1", "going up"), () => X.chqMakeStat(1, "going up"));
add(tab("stat", "0", "x".repeat(70)), () => X.chqMakeStat(0, "x".repeat(70)));
add(tab("stat", "0", "é".repeat(30)), () => X.chqMakeStat(0, "é".repeat(30)));
add(tab("labels", "Fine", "Moving", "", "Done", "", "", ""), () => X.chqMakeLabels(["Fine", "Moving", "", "Done", "", "", ""]));
add(tab("roll", "42"), () => X.chqMakeRoll(42));
const names = ["Mara", "Tomas", "Ana, K", "", "Kai", ..."abcdefghijklmnop".split("").map((c) => c.repeat(12))];
add(tab("reroll", "7", ...names), () => { const r = X.chqMakeReroll(7, names); return r.done + " " + r.line; });
add(tab("reroll", "7"), () => { const r = X.chqMakeReroll(7, []); return r.done + " " + r.line; });
add(tab("reroll", "7", "a,b"), () => { const r = X.chqMakeReroll(7, ["a,b"]); return r.done + " " + r.line; });
add(tab("know", "0", "Mara"), () => X.chqMakeKnow(0, "Mara"));
add(tab("know", "2", "n".repeat(40)), () => X.chqMakeKnow(2, "n".repeat(40)));
const ql = [["HERE", "I'm here"], ["CP", "At checkpoint"], ["WATER", "Need water"], ["MED", "Need medic"], ["HAZ", "Hazard here"], ["CLEAR", "All clear"], ["LATE", "Running late"], ["RTB", "Heading back"]];
const qlong = ql.map(([k], i) => [k + "XYZ".slice(0, i % 4), "abcdefghijklmnopqr"]);
for (const q of [ql, ql.slice(0, 1), qlong, qlong.slice(0, 5)])
  add(tab("qlist", ...q.map(([k, t]) => k + "=" + t)), () => X.chqMakeQlist(q).join(" || "));
add(tab("mark", "c1z", "4", "38.1", "-121.2", "Water drop by the big oak tree"), () => X.chqMakeMark("c1z", 4, 38.1, -121.2, "Water drop by the big oak tree"));
add(tab("unmark", "c1z"), () => X.chqMakeUnmark("c1z"));
for (let i = 0; i < 300; i++) {
  const k = new Uint8Array(16).map(() => Math.floor(rnd() * 256));
  const h = Buffer.from(k).toString("hex");
  add(tab("code", h), () => X.chqCodeMake(k));
  const code = X.chqCodeMake(k), mangled = i % 3 === 0 ? code.toLowerCase().replace(/0/g, "o") : i % 3 === 1 ? code.slice(0, -1) + "Z" : code.replace(/-/g, " ");
  add(tab("codep", mangled), () => { const r = X.chqCodeParse(mangled); return r ? Buffer.from(r).toString("hex") : "X"; });
}
add(tab("codep", "0".repeat(26)), () => { const r = X.chqCodeParse("0".repeat(26)); return r ? Buffer.from(r).toString("hex") : "X"; });
add(tab("codep", "Z".repeat(26)), () => { const r = X.chqCodeParse("Z".repeat(26)); return r ? Buffer.from(r).toString("hex") : "X"; });
const wantB = runC(cmds, "build");
let badB = 0;
cmds.forEach((c, i) => { if (js[i] !== wantB[i]) { if (badB++ < 12) console.log("BUILD MISMATCH", JSON.stringify(c), "\n  js:", js[i], "\n   c:", wantB[i]); } });
// every line the page builds must read back as Chasqui
let back = 0;
for (const l of js) for (const part of String(l).replace(/^\d+ /, "").split(" || ")) if (part.startsWith("^") && !X.chqParse(part)) { if (back++ < 5) console.log("DOESN'T PARSE BACK", part); }
console.log(`build: ${cmds.length} lines, ${badB} mismatches, ${back} that don't parse back`);
if (bad || badB || back) process.exit(1);
console.log("ok");
