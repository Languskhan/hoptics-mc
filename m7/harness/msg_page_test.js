// The dashboard's message menu: the sums between the "msg pure" markers in m7/web/hoptics.html, with what a browser may
// have saved, names and messages all taken as outside input. Run: node m7/harness/msg_page_test.js
"use strict";
const fs = require("fs"), path = require("path"), vm = require("vm");
const html = fs.readFileSync(path.join(__dirname, "../web/hoptics.html"), "utf8").replace(/\r\n/g, "\n");
const a = html.indexOf("// ---- msg pure begin"), b = html.indexOf("// ---- msg pure end");
if (a < 0 || b < a) throw new Error("msg pure markers not found in hoptics.html");
const ctx = {}; vm.createContext(ctx);
vm.runInContext(html.slice(a, b) + "\nthis.X={blockedParse,isBlocked,deletedParse,onlyOne,msgFacts,cutText};", ctx);
const X = ctx.X; let n = 0, fails = 0;
const ok = (c, m) => { n++; if (!c) { fails++; console.error("FAIL:", m); } };
const same = (g, w, m) => ok(JSON.stringify(g) === JSON.stringify(w), m + ": " + JSON.stringify(g));
const K = "ab".repeat(32), K2 = "cd".repeat(32);

// ---- what the browser saved
for (const bad of [null, "", "{", "null", "1", '"x"', "{}", "[1,null,[],\"x\",{}]", '[{"n":5,"k":7}]', '[{"n":"","k":"zz"}]', '{"length":9}', "[" + "[".repeat(5000)]) same(X.blockedParse(bad), [], "bad blocked list " + String(bad).slice(0, 20));
same(X.blockedParse(JSON.stringify([{ n: "Ann", k: K }, { n: "Ann", k: K }, { n: "Bob", k: K.toUpperCase() }])), [{ n: "Ann", k: K }, { n: "Bob", k: "" }], "keeps good entries once, drops a bad key");
ok(X.blockedParse(JSON.stringify(Array.from({ length: 5000 }, (_, i) => ({ n: "n" + i })))).length === 64, "at most 64 blocked");
ok(X.blockedParse(JSON.stringify([{ n: "x".repeat(9999) }]))[0].n.length === 40, "a long name is cut");
for (const bad of [null, "{", "{}", '[1,null,"zz","' + "a".repeat(17) + '"]']) same(X.deletedParse(bad), [], "bad deleted list");
ok(X.deletedParse(JSON.stringify(Array(999).fill("0123456789abcdef"))).length === 300, "at most 300 deleted");

// ---- who is blocked
const L = [{ n: "Ann", k: K }, { n: "", k: K2 }, { n: "Zed", k: "" }];
ok(X.isBlocked(L, "Ann") && X.isBlocked(L, "", K) && X.isBlocked(L, "Other", K2) && X.isBlocked(L, "Zed", K.replace("a", "0")), "blocked by name or key");
ok(!X.isBlocked(L, "ann") && !X.isBlocked(L, "", "") && !X.isBlocked(L, undefined, undefined) && !X.isBlocked([], "Ann"), "an empty name or key blocks nobody");

// ---- a name only counts when one contact has it
ok(X.onlyOne([{ name: "Ann", p: 1 }, { name: "Bob" }], "Ann").p === 1, "the one contact");
ok(X.onlyOne([{ name: "Ann" }, { name: "Ann" }], "Ann") === null, "two of the same name: nobody");
ok(X.onlyOne([{ name: "" }], "") === null && X.onlyOne([], "Ann") === null, "no name, no contact");

// ---- the details
const get = (m, dm) => Object.fromEntries(X.msgFacts(m, dm));
let f = get({ ch: "Public", text: "hi", hops: 3, snr: 6.25, copies: 2 });
ok(f.Route === "Came through 3 repeaters" && f.Signal === "+6.3 dB SNR (the last hop to this node)" && f.Copies === "Heard 2 times" && f.Length === "2 characters", "a heard message " + JSON.stringify(f));
f = get({ ch: "Public", text: "👋", hops: 0, snr: -3, copies: 1 });
ok(f.Route === "Heard directly, no repeaters" && f.Signal === "-3.0 dB SNR" && !f.Copies && f.Length === "1 character", "a direct one; an emoji is one character");
f = get({ ch: "Public", text: "x", tx: true, copies: 1, far: 1, snr: 2 });
ok(f.Repeats === "Heard 1 repeat, the farthest 1 hop out, best +2.0 dB SNR" && !f.Route, "one of mine");
ok(get({ ch: "Public", text: "x", tx: true, copies: 0, far: 0, snr: null }).Repeats === "None heard yet", "no repeats yet");
ok(!get({ ch: "Public", text: "", hops: 1, snr: NaN }).Signal && !get({ ch: "Public", text: "", hops: 1, snr: null }).Signal, "no signal, no line");
ok(get({ text: "x", out: true, st: 2 }, true).Delivery.startsWith("Delivered") && get({ text: "x", out: true, st: 99 }, true).Delivery === "Sent", "direct: delivery, and a state it doesn't know");
ok(get({ text: "x", hops: 255 }, true).Route === "Sent along a known route" && get({ text: "x", hops: 1 }, true).Route === "Came through 1 repeater", "direct: route");

// ---- the menu itself never builds HTML from a message
const menu = html.slice(html.indexOf("function openMsg("), html.indexOf("renderBlocked();\n", html.indexOf("function openNodeInfo(")));
ok(menu.length > 1000 && !/innerHTML|insertAdjacentHTML|outerHTML/.test(menu), "openMsg and openNodeInfo use textContent only");
console.log(fails ? `msg_page_test: ${fails} of ${n} failed` : `msg_page_test: ${n} checks passed`);
process.exit(fails ? 1 : 0);
