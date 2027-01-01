// The Reach page's checks on what a server sends, its packet reader and its sums (hoptics/web/reach.js).
'use strict';
const assert = require('assert'), crypto = require('crypto'), path = require('path');
const R = require(path.join(__dirname, '../../hoptics/web/reach.js'));
const sha = (b) => new Uint8Array(crypto.createHash('sha256').update(b).digest()), hex = (s) => Uint8Array.from(s.match(/../g), (x) => parseInt(x, 16));
let n = 0; const ok = (v, m) => { n++; assert.ok(v, m); }, eq = (a, b, m) => { n++; assert.deepStrictEqual(a, b, m); };

// MeshCore's wire format: 2-byte codes, 1-byte codes, transport codes, and a trace
const pay = 'aabbccddeeff00112233', want = (t, extra = '') => crypto.createHash('sha256').update(Buffer.from(hex(t + extra + pay))).digest('hex').slice(0, 16);
let p = R.readPacket(hex('15' + '42' + 'a4107c21' + pay), sha);
eq([p.type, p.flood, p.path, p.hash], [5, true, ['A410', '7C21'], want('05')]);
p = R.readPacket(hex('15' + '02' + 'a47c' + pay), sha); eq([p.path, p.hash], [['A4', '7C'], want('05')], 'the hash does not depend on the path');
p = R.readPacket(hex('10' + '01020304' + '81' + 'a4107c' + pay), sha); eq([p.type, p.flood, p.path], [4, true, ['A4107C']]);
p = R.readPacket(hex('12' + '01' + 'a4' + pay), sha); eq([p.flood, p.path], [false, []], 'a direct packet lists no carriers');
p = R.readPacket(hex('26' + '00' + pay), sha); eq([p.type, p.flood, p.hash], [9, false, want('09', '0000')]);
for (const bad of [null, new Uint8Array(0), hex('15'), hex('1500'), hex('15ff' + pay), hex('1505a4'), hex('10010203'), new Uint8Array(400)]) eq(R.readPacket(bad, sha), null);
for (let i = 0; i < 20000; i++) R.readPacket(new Uint8Array(crypto.randomBytes(i % 60)), sha);

// replies: only well-formed fields survive
eq(R.parsePath('["a4","7C21"]'), ['A4', '7C21']); eq(R.parsePath(null), []); eq(R.parsePath('["<b>"]'), null); eq(R.parsePath('{'), null); eq(R.parsePath(JSON.stringify(Array(65).fill('A4'))), null);
const key = 'ab'.repeat(32), H = '8f31c02a77de41b9';
const rep = R.parseReports({ traces: [{ observer: key, observer_name: 'Hill\u202e\u0000 <img src=x onerror=1>', snr: 4.5, path_json: '["A4"]' }, { observer: 'x', path_json: '[]' }, { observer: key, snr: 'NaN', path_json: '[1.5]' }, null, 7] });
eq(rep.length, 1); eq(rep[0].o, 'ABABABABABAB'); ok(!/[\u0000-\u001f\u202e]/.test(rep[0].n)); ok(rep[0].n.length <= 32);
eq(R.parsePacket({ packets: [{ hash: H.toUpperCase(), payload_type: 4, route_type: 1, first_seen: '2026-12-25T07:00:00Z', decoded_json: JSON.stringify({ pubKey: key, name: 'N', lat: 45, lon: -93 }) }] }, H).origin.lat, 45);
eq(R.parsePacket({ packets: [{ hash: 'other' }] }, H), null); eq(R.parsePacket([], H), null); eq(R.parsePacket({ packets: [{ hash: H, payload_type: 99, route_type: 2 }] }, H).type, -1);
const pl = R.parsePlaces({ resolved: { a4: { confidence: 'unique_prefix', candidates: [{ name: 'A', lat: 45, lon: -93 }] }, '7C': { candidates: [{ name: 'B', lat: 0, lon: 0 }, { name: 'C', lat: 999, lon: 1 }] }, '<x>': { candidates: [] }, '__proto__': 1 } });
eq([...pl.keys()], ['A4', '7C']); ok(pl.get('A4').sure && !pl.get('7C').sure); eq(pl.get('7C').list.map((x) => x.lat), [null, null]);
eq(R.parseLinks({ links: 'x' }), null); eq(R.parseLinks({ links: [{ pubkey: key, name: 'L', we_hear: -1, they_hear: 1e12, lat: 'a' }] }).links[0], { name: 'L', key: 'ABABABABABAB', we: 0, they: 0, lat: null, lon: null });
eq(R.parseLinks({ links: Array(400).fill({ pubkey: key, we_hear: 1, they_hear: 1 }) }).links.length, 60);
eq(R.parseAdverts({ packets: [{ hash: H, decoded_json: JSON.stringify({ pubKey: key }) }, { hash: H, decoded_json: '{}' }, { hash: 'zz', decoded_json: JSON.stringify({ pubKey: key }) }] }, key), [H]);
eq(R.parseObservers({ observers: [{ id: key, lat: 45, lon: -93, iata: 'smf' }, { id: 5 }] }).get('ABABABABABAB'), { lat: 45, lon: -93, region: 'SMF' });
for (const junk of [null, 1, 'x', [], {}, { traces: {} }, { packets: 5 }, { resolved: [] }, { observers: {} }]) { R.parseReports(junk); R.parsePlaces(junk); R.parsePacket(junk, H); R.parseAdverts(junk, key); R.parseLinks(junk); R.parseObservers(junk); n++; }

// the sums: a packet this node sent on, then a test of its own advert
const at = { lat: 45.02, lon: -93.05 }, N = { A410: [45.09, -93.12], '3E7B': [45.14, -92.9], C09D: [44.93, -92.94] }, look = (c) => (N[c] ? { list: [{ name: c, lat: N[c][0], lon: N[c][1] }], sure: true } : { list: [], sure: false });
let f = R.follow({ reports: [{ o: 'O1', n: 'O1', s: 3, p: ['A410', '7C21', '3E7B'] }, { o: 'O2', n: 'O2', s: 1, p: ['C09D'] }], look, seen: () => ({ lat: 45.2, lon: -92.8 }), me: '7C2100', at });
eq([f.via, f.depth, f.mine.code, f.observers.length], [1, 3, '7C21', 2]); ok(f.farKm > 20 && f.farKm < 40);
f = R.follow({ reports: [{ o: 'O1', n: 'O1', s: 3, p: [] }, { o: 'O1', n: 'O1', s: 3, p: ['A410'] }, { o: 'O2', n: 'O2', s: -20, p: ['3E7B'] }], look, seen: () => null, at, origin: { name: 'me', ...at } });
eq(f.direct.length, 3); eq(R.testVerdict(f, { sf: 9 }).title, 'Working well'); eq(R.testVerdict(null, { sf: 9, server: false }).tone, 'bad');
eq(Math.round(R.kmBetween({ lat: 45, lon: -93 }, { lat: 46, lon: -93 })), 111);
// the trace picker: whoever a packet was last heard from, guesses marked, a code nobody fits kept, no repeats
const near = R.lastHops(new Map([['94', 1], ['0B', 5], ['0BD7', 2], ['FF', 1]]), [{ key: '0bd7aa', name: 'A', heard: false }, { key: '94d1', name: 'G', heard: false }, { key: '94ee', name: 'H', heard: true }]);
eq(near.map((x) => [x.key, x.name, !!x.guess]), [['0bd7aa', 'A', false], ['94ee', 'H', true], ['FF', '', false]]);
eq(R.lastHops(new Map(), []), []);
const G3 = [{ key: '94d1f4', name: 'G3' }, { key: '94ee', name: 'H' }], hop = (o) => R.lastHops(new Map(o), G3).map((x) => [x.key, !!x.guess]);
eq(hop([['94', 9], ['94D1', 2], ['94D1F4', 1]]), [['94d1f4', false]]); eq(hop([['94', 9], ['94D1', 1], ['94EE', 2]]), [['94ee', false], ['94d1f4', false]]);
// the kept observer list: the same places come back, junk doesn't
{ const o = R.parseObservers({ observers: [{ id: key, lat: 45, lon: -93, iata: 'smf' }, { id: 'cd'.repeat(32) }] }), l = JSON.parse(JSON.stringify(R.packObservers(o)));
  eq(l.length, 1); eq(R.unpackObservers(l).get('ABABABABABAB'), { lat: 45, lon: -93, region: 'SMF' });
  for (const bad of [null, 'x', {}, [1, null, {}], [['zz', 1, 2, 'SMF']]]) eq(R.unpackObservers(bad).size, 0); eq(R.unpackObservers([[key, 'a', 999, '<b>']]).get('ABABABABABAB'), { lat: null, lon: null, region: '' }); }
// the street map: Mercator's own numbers, tiles that cover the box with no gaps, one fixed host, whole numbers only
ok(Math.abs(R.mercY(0)) < 1e-9); eq(R.mercY(89), R.mercY(85)); ok(Math.abs(R.mercY(45) - 50.4990) < 0.001);
{
  const W = 700, H1 = 440, t = R.tilesFor(W, H1, -121.18, R.mercY(38.65), 700);
  ok(t.length > 4 && t.length < 40); ok(t.every((x) => /^https:\/\/tile\.openstreetmap\.org\/\d+\/\d+\/\d+\.png$/.test(x.src)));
  ok(Math.min(...t.map((x) => x.x)) <= 0 && Math.max(...t.map((x) => x.x + x.w)) >= W && Math.min(...t.map((x) => x.y)) <= 0 && Math.max(...t.map((x) => x.y + x.h)) >= H1);
  eq(t.reduce((a, x) => a + x.w * x.h, 0), (Math.max(...t.map((x) => x.x + x.w)) - Math.min(...t.map((x) => x.x))) * (Math.max(...t.map((x) => x.y + x.h)) - Math.min(...t.map((x) => x.y))));
  // Folsom, zoom 10: the tile every slippy map gives for it
  const z = (256 * 2 ** 10) / 360; ok(R.tilesFor(2, 2, -121.18, R.mercY(38.68), z).some((x) => x.k === '10/167/392'));
  ok(R.tilesFor(700, 440, 179.9, 0, 700).every((x) => { const [, a, b] = x.src.match(/org\/(\d+)\/(\d+)/); return +b < 2 ** +a; }));
  for (const bad of [[0, 440, 0, 0, 1], [700, 440, NaN, 0, 1], [700, 440, 0, 0, 0], [700, 440, 0, 0, Infinity]]) eq(R.tilesFor(...bad), []);
  ok(R.tilesFor(1e5, 1e5, 0, 0, 9e4).length <= 200);
}
console.log(`reach_test: ${n} checks passed`);
