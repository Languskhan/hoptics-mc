// The page's own feed connection keeps to the region set on the node (Feed.filter / allows in hoptics/web/app.js)
const fs = require("fs"), path = require("path");
const src = fs.readFileSync(path.join(__dirname, "../../hoptics/web/app.js"), "utf8");
let n = 0;
const ok = (c, m) => { n++; if (!c) { console.error("FAIL: " + m); process.exit(1); } };
const from = src.indexOf("const Feed = {"), to = src.indexOf("\n};\n", from) + 4;
ok(from > 0 && to > from, "found Feed in app.js");
const got = [], S = { observers: new Map(), feedCount: 0, chKeys: [] };
const Feed = new Function("S", "UI", "DEMO", "store", "decodePacket", "unhex", "upsertNode", "addPacket", "nowS", "decryptGroup", "addMsg", src.slice(from, to) + "; return Feed;")(
  S, { soon() {}, chips() {} }, null, () => null, () => ({ id: "x" }), (x) => x, () => {}, (p, s, e) => { got.push(e.obs); return { obs: new Set([e.obs]) }; }, () => 0, () => null, () => {});
const A = "7F3A9C112233" + "0".repeat(52), B = "010203040506" + "0".repeat(52);
const say = (id, name) => Feed.onMsg({ type: "packet", data: { raw_hex: "150112", observer_id: id, observer_name: name } });
const count = () => got.splice(0).join();
Feed.filter({ url: "x" }); say(A, "a"); say(B, "b"); ok(count() === "a,b", "no region: everything");
Feed.filter({ region: "SMF", obs: "" }); say(A, "a"); ok(count() === "", "region set, list not read yet: nothing");
Feed.filter({ region: "SMF", obs: "7f3a9c112233" }); say(A, "a"); say(B, "b"); say("", "none"); say(undefined, "none"); ok(count() === "a", "only the region's observers");
ok(S.observers.size === 2 && S.feedCount === 3, "the others leave no trace");
Feed.filter({ region: "SMF,SFO", obs: "7f3a9c112233010203040506" }); say(A, "a"); say(B, "b"); ok(count() === "a,b", "two regions");
Feed.filter(undefined); say(B, "b"); ok(count() === "b", "cleared: everything again");
console.log("region_test: " + n + " checks passed");
