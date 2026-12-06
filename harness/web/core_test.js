// The web page's own crypto and packet decoder (hoptics/web/core.js), checked against Node's crypto.
// Run: node harness/web/core_test.js   (exits non-zero on the first failure)
"use strict";
const fs = require("fs"), path = require("path"), vm = require("vm"), crypto = require("crypto"), assert = require("assert");

// core.js is a browser script: give it the few globals it touches at load time
const ctx = { window: { addEventListener() {} }, document: {}, getComputedStyle: () => ({ getPropertyValue: () => "" }), TextDecoder, TextEncoder, Uint8Array, Uint32Array, DataView, Math, Promise, Map, crypto: crypto.webcrypto };
vm.createContext(ctx);
vm.runInContext(fs.readFileSync(path.join(__dirname, "../../hoptics/web/core.js"), "utf8") + "\n;this.T = { SHA, AES, decodePacket, decryptGroup, channelKeys, hex, unhex, cardPath, fmtSize, mentions, withMention, advertCheck, ADV_DATA_MAX, verCmp, updateVerdict };", ctx);
const { SHA, AES, decodePacket, decryptGroup, channelKeys, hex, unhex, cardPath, fmtSize, mentions, withMention, advertCheck, ADV_DATA_MAX, verCmp, updateVerdict } = ctx.T;
const u8 = (b) => new Uint8Array(b);
const sha = (b) => u8(crypto.createHash("sha256").update(b).digest());
let n = 0;
const ok = (cond, what) => { assert.ok(cond, what); n++; };

// mentions and replies: "@[Name]" as the MeshCore apps write it
ok(mentions("hey @[Bluffs T-Deck] you there?", "Bluffs T-Deck"), "a mention is seen");
ok(!mentions("hey @Bluffs T-Deck", "Bluffs T-Deck") && !mentions("@[Bluffs] hi", "Bluffs T-Deck"), "only the exact @[Name]");
ok(!mentions("@[] hi", "") && !mentions(null, "x") && !mentions("@[x]", undefined), "no name, no text: no mention");
ok(withMention("", "Ann") === "@[Ann] ", "reply to an empty box");
ok(withMention("ok", "Ann") === "@[Ann] ok", "reply keeps what was typed");
ok(withMention("@[Ann] ok", "Ann") === "@[Ann] ok", "a second Reply to the same person adds nothing");
ok(withMention("@[Bob] ok", "Ann") === "@[Ann] ok", "replying to someone else swaps the mention");
ok(withMention(undefined, "Ann") === "@[Ann] ", "nothing typed");
ok(withMention("x", "a]b") === "@[a]b] x", "a name with ] is used as it is");

// SHA-256 and HMAC, every length across the padding edges
for (let len = 0; len < 300; len++) {
  const d = u8(crypto.randomBytes(len));
  ok(hex(SHA.sha256(d)) === hex(sha(d)), "sha256 len " + len);
  const k = u8(crypto.randomBytes((len % 80) + 1));
  ok(hex(SHA.hmac(k, d)) === crypto.createHmac("sha256", k).update(d).digest("hex"), "hmac len " + len);
}

// AES-128-ECB both ways
for (let blocks = 1; blocks <= 8; blocks++) {
  const key = u8(crypto.randomBytes(16)), pt = u8(crypto.randomBytes(16 * blocks));
  const c = crypto.createCipheriv("aes-128-ecb", key, null); c.setAutoPadding(false);
  const ct = u8(Buffer.concat([c.update(pt), c.final()]));
  ok(hex(AES.encryptECB(key, pt)) === hex(ct), "aes encrypt " + blocks);
  ok(hex(AES.decryptECB(key, ct)) === hex(pt), "aes decrypt " + blocks);
}

// channel keys: Public's published PSK, and a #hashtag channel (key = first 16 bytes of SHA-256 of its name)
const pub = "8b3387e9c5cdea6ac9e5edbaa115cd72";
const tag = hex(sha(Buffer.from("#test")).subarray(0, 16));
const chans = channelKeys([{ i: 0, n: "Public", k: pub }, { i: 3, n: "#test", k: tag }, { i: 5, n: "private" }]);
ok(chans.length === 2, "a channel without a key is left out");
ok(chans[0].hash === sha(unhex(pub))[0] && chans[1].hash === sha(unhex(tag))[0], "channel hash byte");

// a channel message made the way MeshCore makes one, then read back
function groupPacket(ch, t, text, route = 1) {
  const body = Buffer.concat([Buffer.alloc(5), Buffer.from(text)]);
  body.writeUInt32LE(t, 0);
  const pt = Buffer.concat([body, Buffer.alloc((16 - (body.length % 16)) % 16)]);
  const c = crypto.createCipheriv("aes-128-ecb", ch.key, null); c.setAutoPadding(false);
  const ct = Buffer.concat([c.update(pt), c.final()]);
  const mac = crypto.createHmac("sha256", ch.secret).update(ct).digest().subarray(0, 2);
  return u8(Buffer.concat([Buffer.from([(5 << 2) | route, 0x00, ch.hash]), mac, ct]));
}
for (const ch of chans) {
  const p = decodePacket(groupPacket(ch, 1764000000, "Alice: hi there, testing 1 2 3"));
  ok(p && p.type === "GROUP" && p.flood && p.path.length === 0, "group header");
  const m = decryptGroup(p, chans);
  ok(m && m.ch === ch.i && m.t === 1764000000 && m.from === "Alice" && m.text === "hi there, testing 1 2 3", "group decrypt on " + ch.name);
}
const wrong = decodePacket(groupPacket(chans[0], 1, "Bob: x"));
wrong.mac = u8([wrong.mac[0] ^ 1, wrong.mac[1]]);
ok(decryptGroup(wrong, chans) === null, "a bad MAC is refused");

// an advert: path of two 1-byte hashes, position and name
const key = crypto.randomBytes(32), app = Buffer.alloc(9);
app[0] = 0x91; // companion, has position, has name
app.writeInt32LE(Math.round(38.6782 * 1e6), 1); app.writeInt32LE(Math.round(-121.1761 * 1e6), 5);
const advPay = Buffer.concat([key, Buffer.alloc(4), crypto.randomBytes(64), app, Buffer.from("Test node")]);
const adv = decodePacket(u8(Buffer.concat([Buffer.from([(4 << 2) | 1, 0x02, 0xaa, 0xbb]), advPay])));
ok(adv.type === "ADVERT" && adv.path.join() === "aa,bb" && adv.hashSize === 1, "advert path");
ok(adv.key === key.toString("hex") && adv.nodeType === 1 && adv.name === "Test node", "advert key, type, name");
ok(Math.abs(adv.lat - 38.6782) < 1e-6 && Math.abs(adv.lon + 121.1761) < 1e-6, "advert position");
ok(adv.id === hex(sha(Buffer.concat([Buffer.from([4]), advPay])).subarray(0, 8)), "packet hash = SHA-256(type + payload)");

// 2-byte path hashes, transport codes (route 0), and TRACE hashing its path_len byte
const two = decodePacket(u8([(2 << 2) | 1, 0x42, 1, 2, 3, 4, 9, 9]));
ok(two.hashSize === 2 && two.path.join() === "0102,0304", "2-byte path hashes");
const tr = decodePacket(u8([(9 << 2) | 0, 0xde, 0xad, 0xbe, 0xef, 0x01, 0x77, 5, 6, 7]));
ok(tr.type === "TRACE" && tr.flood && tr.path.join() === "77", "transport codes are skipped");
ok(tr.id === hex(sha(Buffer.from([9, 0x01, 5, 6, 7])).subarray(0, 8)), "TRACE hash includes path_len");

// broken input never throws
ok(decodePacket(u8([])) === null && decodePacket(u8([0x15])) === null, "too short");
ok(decodePacket(u8([(5 << 2) | 1, 0x05, 1, 2])) === null, "path longer than the packet");
ok(decodePacket(u8([(9 << 2) | 0, 1, 2, 3])) === null, "cut inside the transport codes");
for (let i = 0; i < 2000; i++) decodePacket(u8(crypto.randomBytes(1 + (i % 120))));
n++;

// the Files tab's paths on the card (the node checks them again, harness/parse) and sizes
ok(cardPath.join("/", "maps") === "/maps" && cardPath.join("/maps", "osm") === "/maps/osm", "join a name to a folder");
ok(cardPath.up("/maps/osm") === "/maps" && cardPath.up("/maps") === "/" && cardPath.up("/") === "/", "up a folder");
for (const good of ["notes.txt", "Café map", ".hidden", "a".repeat(255), "é".repeat(127)]) ok(cardPath.okName(good), "a good name: " + good.slice(0, 12));
for (const bad of ["", ".", "..", "a.", "a ", "a/b", "a\\b", "c:", "a*", "a?", 'a"', "a<", "a>", "a|", "a\n", "a\x7f", "a".repeat(256), "é".repeat(128), null, 5])
  ok(!cardPath.okName(bad), "a refused name: " + String(bad).slice(0, 12));
ok(fmtSize(0) === "0 B" && fmtSize(1536) === "1.5 KB" && fmtSize(20480) === "20 KB" && fmtSize(3 * 1048576) === "3.0 MB" && fmtSize(31154688 * 1024) === "29.7 GB", "sizes");

console.log("core.js: " + n + " checks passed");

// advert signatures (#8), against adverts signed by MeshCore's own Ed25519 code exactly as Mesh::createAdvert signs
// them: [key 32][timestamp 4][signature 64][app data]. The first has a 21-byte app data (a position and a name), the
// second fills the 32 bytes MeshCore signs
const ADV1 = "e4030998cfd5ad1723c169f956aa0b9eb8619b5992bd612c2af428ebc79f8df0c0a82d69981a29d1e55f1017a5d4a99b76429a75723192fe991f4d61ee229ce7446b220a9a808164ae51271e5f0aa2d00d4ea627e19158528f761b49cd77e4355a64cd0e91f02d4e024000c7f8486f70746963732054657374";
const ADV2 = "e4030998cfd5ad1723c169f956aa0b9eb8619b5992bd612c2af428ebc79f8df0c1a82d69ab5c877ce54397261f491c51d0e27cec9f2acec2a0876c6532e7a20fdb6a17dc3054d1de27aef0f835eaf57788548a839d36f4086476b33287be03b87058b00991f02d4e024000c7f85477656e74792d74687265652063686172206e616d6521";
const asPacket = (payHex) => unhex("11" + "00" + payHex); // a flood advert, no path
(async () => {
  const a1 = unhex(ADV1), a2 = unhex(ADV2);
  ok(ADV_DATA_MAX === 32, "the page caps app data where MeshCore does (MAX_ADVERT_DATA_SIZE)");
  ok((await advertCheck(a1)) === true, "a genuine advert checks out");
  ok((await advertCheck(a2)) === true, "and one with all 32 bytes of app data");
  const p1 = decodePacket(asPacket(ADV1));
  ok(p1.type === "ADVERT" && p1.name === "Hoptics Test" && Math.abs(p1.lat - 38.678) < 1e-6 && Math.abs(p1.lon + 121.176) < 1e-6, "its name and place decode");
  ok(p1.advTs === 1764600000, "and its timestamp");
  ok((await advertCheck(p1.pay)) === true, "checked from the decoded packet too");
  // anything past the 32 signed bytes isn't covered: it still checks out, but none of it reaches the name
  const longer = unhex(ADV2 + hex(new TextEncoder().encode("EVIL")));
  ok((await advertCheck(longer)) === true, "bytes after the signed 32 don't spoil a genuine signature");
  const pl = decodePacket(asPacket(hex(longer)));
  ok(pl.name === "Twenty-three char name!" && !pl.name.includes("EVIL"), "and never reach the name");
  // a change anywhere it covers breaks it: the name, the place, the timestamp, the key, the signature
  const flip = (b, i) => { const c = b.slice(); c[i] ^= 1; return c; };
  for (const [i, what] of [[110, "the name"], [101, "the place"], [32, "the timestamp"], [0, "the key"], [40, "the signature"], [99, "the signature's last byte"], [100, "the flags"]])
    ok((await advertCheck(flip(a1, i))) === false, "a changed " + what + " fails");
  ok((await advertCheck(a1.slice(0, 100))) === false, "no app data at all: not an advert");
  ok((await advertCheck(null)) === false && (await advertCheck(new Uint8Array(0))) === false, "nothing: not an advert");
  const junkKey = a1.slice(); junkKey.fill(0xff, 0, 32);
  ok((await advertCheck(junkKey)) === false, "a key that isn't a point on the curve fails, not 'can't check'");
  const sigZero = a1.slice(); sigZero.fill(0, 36, 100);
  ok((await advertCheck(sigZero)) === false, "an all-zero signature fails");
  // a genuine signature copied onto made-up content, after the genuine advert was checked: still fails
  ok((await advertCheck(a1)) === true, "the genuine one first");
  const copied = flip(a1, 112);
  ok((await advertCheck(copied)) === false, "the same signature on a changed name isn't taken from the cache");
  // one advert, many observers: checked once
  const twice = a2.slice();
  ok(advertCheck(twice) === advertCheck(twice.slice()), "the same signature is checked once");
  // a browser without Ed25519: "can't check" (null), never "genuine"
  const ctx2 = { window: { addEventListener() {} }, document: {}, getComputedStyle: () => ({ getPropertyValue: () => "" }), TextDecoder, TextEncoder, Uint8Array, Uint32Array, DataView, Math, Promise, Map };
  vm.createContext(ctx2);
  vm.runInContext(fs.readFileSync(path.join(__dirname, "../../hoptics/web/core.js"), "utf8") + "\n;this.A = advertCheck;", ctx2);
  ok((await ctx2.A(a1)) === null, "no crypto.subtle: can't check, so it stays unverified");
  ok((await ctx2.A(flip(a1, 110))) === null, "and a forged one isn't called genuine either");
  // "Check for updates": versions and build stamps (a rebuild of the same firmware is not an update)
  const sg = (x) => (x === null ? null : Math.sign(x));
  ok(sg(verCmp("0.3.1-beta", "0.3.0-beta")) === 1, "patch bump is newer");
  ok(sg(verCmp("0.3.0", "0.3.0-beta")) === 1, "release beats its pre-release");
  ok(sg(verCmp("0.3.0-beta", "0.3.0")) === -1, "pre-release is older than its release");
  ok(sg(verCmp("0.10.0", "0.9.9")) === 1, "numbers, not text");
  ok(sg(verCmp("0.3.0-beta.10", "0.3.0-beta.2")) === 1, "numeric pre-release parts");
  ok(sg(verCmp("0.3.0-beta.2", "0.3.0-beta")) === 1, "longer pre-release is newer");
  ok(verCmp("0.3.0-beta", "0.3.0-beta") === 0, "equal");
  for (const bad of ["", "1", "1.2", "v1.2.3", "1.2.3.4", "1.2.3-", "1.2.3-a b", "9999999.0.0", null, undefined, 3, {}, "1.2.3-" + "x".repeat(30)])
    ok(verCmp(bad, "0.3.0") === null && verCmp("0.3.0", bad) === null, "not a version: " + JSON.stringify(bad));
  const node = { ver: "0.3.0-beta", build: 1764900000, app: "a".repeat(64) };
  ok(updateVerdict({ version: "0.3.0-beta", build: 1764900000, app: "b".repeat(64) }, node) === "same", "rebuild of the same sources: up to date");
  ok(updateVerdict({ version: "0.3.0-beta", app: "b".repeat(64) }, node) === "same", "same version, list without a stamp: up to date");
  ok(updateVerdict({ version: "0.3.0-beta", build: 1764990000, app: "b".repeat(64) }, node) === "newer", "same version, newer sources");
  ok(updateVerdict({ version: "0.3.0-beta", build: 1764800000, app: "b".repeat(64) }, node) === "older", "testing behind: older");
  ok(updateVerdict({ version: "0.3.1-beta", build: 1, app: "b".repeat(64) }, node) === "newer", "version wins over the stamp");
  ok(updateVerdict({ version: "0.2.9-beta", build: 1864900000, app: "b".repeat(64) }, node) === "older", "older version, later stamp");
  ok(updateVerdict({ version: "0.2.9-beta", build: 1, app: "a".repeat(64) }, node) === "same", "the exact image: same");
  ok(updateVerdict({ version: "junk", build: 5, app: "b".repeat(64) }, node) === "unknown", "unreadable version");
  ok(updateVerdict({ version: "0.3.1", app: "b".repeat(64) }, {}) === "unknown", "old node: no version");
  ok(updateVerdict({ version: "0.3.0-beta", build: -5, app: "b".repeat(64) }, node) === "same", "a bad stamp is ignored");
  ok(updateVerdict({ version: "0.3.0-beta", build: 2 ** 60, app: "b".repeat(64) }, node) === "same", "an unsafe stamp is ignored");
  console.log("core_test: " + n + " checks passed");
})().catch((e) => { console.error(e); process.exit(1); });
