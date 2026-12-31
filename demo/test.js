// Runs the browser demo's modules in Node and saves a few screens as PNG (demo/shots/), checking they start, draw
// and take touches and keys without trapping. node demo/test.js   (after demo/build.sh). MIT licence.
"use strict";
const fs = require("fs");
const path = require("path");
const zlib = require("zlib");

function png(file, w, h, rgb565) {
  const raw = Buffer.alloc((w * 3 + 1) * h);
  for (let y = 0; y < h; y++)
    for (let x = 0; x < w; x++) {
      const c = rgb565[y * w + x], o = y * (w * 3 + 1) + 1 + x * 3;
      raw[o] = ((c >> 11) & 31) * 255 / 31; raw[o + 1] = ((c >> 5) & 63) * 255 / 63; raw[o + 2] = (c & 31) * 255 / 31;
    }
  const crcT = [...Array(256)].map((_, n) => { let c = n; for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1; return c >>> 0; });
  const crc = (b) => { let c = ~0; for (const x of b) c = crcT[(c ^ x) & 255] ^ (c >>> 8); return (~c) >>> 0; };
  const chunk = (t, d) => { const l = Buffer.alloc(4); l.writeUInt32BE(d.length); const td = Buffer.concat([Buffer.from(t), d]); const c = Buffer.alloc(4); c.writeUInt32BE(crc(td)); return Buffer.concat([l, td, c]); };
  const ih = Buffer.alloc(13); ih.writeUInt32BE(w, 0); ih.writeUInt32BE(h, 4); ih[8] = 8; ih[9] = 2;
  fs.writeFileSync(file, Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk("IHDR", ih), chunk("IDAT", zlib.deflateSync(raw)), chunk("IEND", Buffer.alloc(0))]));
}

async function run(mod, board, w, h, tag) {
  let mem;
  const wasi = {
    fd_write: (fd, iov, n, out) => { const v = new DataView(mem.buffer); let t = 0; for (let i = 0; i < n; i++) t += v.getUint32(iov + i * 8 + 4, true); v.setUint32(out, t, true); return 0; },
    fd_close: () => 0, fd_seek: () => 70, environ_sizes_get: (c, b) => { const v = new DataView(mem.buffer); v.setUint32(c, 0, true); v.setUint32(b, 0, true); return 0; }, environ_get: () => 0, fd_prestat_get: () => 8, proc_exit: (c) => { throw new Error(`exit ${c}`); },
    clock_time_get: (id, prec, out) => { new DataView(mem.buffer).setBigUint64(out, BigInt(Date.now()) * 1000000n, true); return 0; },
  };
  const { instance } = await WebAssembly.instantiate(fs.readFileSync(path.join(__dirname, "out", mod)), { wasi_snapshot_preview1: new Proxy(wasi, { get: (o, k) => o[k] || (() => 52) }), hx: { tile: () => 0 } });
  const e = instance.exports;
  mem = e.memory;
  e._initialize();
  if (!e.hx_init(board, w, h, 7, -8)) throw new Error("init failed");
  let t = 0;
  const run = (ms) => { for (const end = t + ms; t < end;) { t += 16; e.hx_frame(t); } };
  const shot = (n) => png(path.join(__dirname, "shots", `${tag}_${n}.png`), w, h, new Uint16Array(mem.buffer, e.hx_fb(), w * h));
  const tap = (x, y) => { e.hx_touch(x, y, 1); e.hx_touch(x, y, 0); run(400); }; // quicker than a frame, as a fast click can be
  run(800); shot("0_boot");
  run(3000); shot("1_home");
  run(30000); shot("2_home_later");
  // the demo's Chasqui team: its card on Home opens the team page; a roll call and a teammate's NEED HELP come later
  tap(w * 0.6, w > h ? h * 0.48 : h * 0.4); run(800); shot("2b_chasqui_team");
  run(150000); shot("2c_chasqui_later");
  e.hx_key(0x110100 + 0); run(600);
  // every tab by its key, then a few touches
  for (let tab = 1; tab < 6; tab++) { e.hx_key(0x110100 + tab); run(600); shot(`3_tab${tab}`); }
  e.hx_key(0x110100 + 4); run(500);
  tap(w / 2, h / 3); shot("4_tap_chat");
  for (const c of "Hello mesh") e.hx_key(c.codePointAt(0));
  run(300); shot("5_typed");
  e.hx_key(0x110000 + 4); run(4000); shot("6_sent");
  // hostile input: out of range keys and touches must be ignored without a trap
  for (const k of [0, 0xd800, 0x7fffffff, 0xffffffff, 0x110200]) e.hx_key(k);
  e.hx_touch(-5000, 99999, 1); run(50); e.hx_touch(1e9, -1e9, 0); run(50);
  console.log(tag, "ok");
}

(async () => {
  fs.mkdirSync(path.join(__dirname, "shots"), { recursive: true });
  await run("hx-mc-land.wasm", 0, 320, 240, "tdeck");
  await run("hx-mc-land.wasm", 1, 320, 240, "m9");
  await run("hx-mc-port.wasm", 2, 240, 320, "heltec");
})().catch((e) => { console.error(e); process.exit(1); });
