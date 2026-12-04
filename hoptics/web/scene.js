/* Hoptics-MC web dashboard: background and header art, chat links and pictures. MIT licence. */
// ---- Hoptics scene: the background and header art, as on the Hoptics site's front page. A wireframe of hills with
// radios on the high ground passing packets along, hop by hop. All made-up; nothing is fetched. It draws at most
// 30 times a second, stops while the tab is hidden, and holds still for people who ask for reduced motion.
const HxScene = (() => {
  "use strict";
  const still = matchMedia("(prefers-reduced-motion: reduce)");
  const jobs = new Set();
  let raf = 0, last = 0;
  const tick = (now) => {
    raf = 0;
    if (document.hidden || still.matches || !jobs.size) return;
    if (now - last >= 33) { last = now; for (const j of jobs) if (!j.paused) j.frame(now); }
    raf = requestAnimationFrame(tick);
  };
  const run = () => { if (!raf && !document.hidden && !still.matches && jobs.size) raf = requestAnimationFrame(tick); };
  const redrawAll = () => { for (const j of jobs) j.frame(performance.now()); };
  document.addEventListener("visibilitychange", run);
  still.addEventListener("change", () => { redrawAll(); run(); });
  let rz = 0;
  addEventListener("resize", () => { clearTimeout(rz); rz = setTimeout(() => { for (const j of jobs) j.resize(); redrawAll(); }, 150); });

  // seeded random, so the hills are the same on every visit
  const seeded = (s) => () => ((s = (s * 16807) % 2147483647) - 1) / 2147483646;
  const height = (x, z) => {
    const r1 = Math.exp(-((x - .35) ** 2) / .05 - ((z - .55) ** 2) / .08);
    const r2 = .8 * Math.exp(-((x + .5) ** 2) / .07 - ((z - .72) ** 2) / .05);
    const r3 = .6 * Math.exp(-((x - 1.0) ** 2) / .04 - ((z - .3) ** 2) / .05);
    const r4 = .5 * Math.exp(-((x + 1.05) ** 2) / .05 - ((z - .35) ** 2) / .06);
    const n = .08 * Math.sin(x * 9 + z * 4) * Math.cos(z * 11 - x * 3) + .05 * Math.sin(x * 23 + z * 17);
    return Math.max(0, r1 + r2 + r3 + r4 + n + .1);
  };
  const fit = (cv, w, h) => {
    const dpr = Math.min(1.5, devicePixelRatio || 1);
    cv.width = Math.max(1, Math.round(w * dpr)); cv.height = Math.max(1, Math.round(h * dpr));
    return dpr;
  };
  const bez = (a, m, b, k) => (1 - k) ** 2 * a + 2 * (1 - k) * k * m + k * k * b;
  const ease = (u) => 1 - (1 - u) ** 3;

  // the page background: colors() returns { line, acc, text, soft, glow (0..1) } from the page's own theme
  function backdrop(cv, colors) {
    const ctx = cv.getContext("2d"), rnd = seeded(11);
    const nodes = [], near = [];
    const add = (x, z, rpt) => nodes.push({ x, z, h: height(x, z), rpt });
    for (let i = 0; i < 14; i++) { // repeaters: the highest of a few random spots, so they sit on the ridges
      let best = null;
      for (let k = 0; k < 40; k++) {
        const x = -1.15 + rnd() * 2.3, z = .1 + rnd() * .82;
        if (nodes.some((n) => Math.hypot(n.x - x, (n.z - z) * 1.6) < .3)) continue;
        const h = height(x, z);
        if (!best || h > best.h) best = { x, z, h };
      }
      if (best) add(best.x, best.z, true);
    }
    for (let i = 0, tries = 0; i < 16 && tries < 400; tries++) { // chat radios in the low ground
      const x = -1.2 + rnd() * 2.4, z = .05 + rnd() * .9;
      if (nodes.some((n) => Math.hypot(n.x - x, (n.z - z) * 1.6) < .18)) continue;
      add(x, z, false); i++;
    }
    nodes.forEach(() => near.push([]));
    nodes.forEach((a, i) => nodes.forEach((b, j) => {
      if (j <= i) return;
      const d = Math.hypot(a.x - b.x, (a.z - b.z) * 1.6), reach = .32 + .22 * Math.min(a.h, b.h) + (a.rpt && b.rpt ? .14 : 0);
      if (d < reach) { near[i].push(j); near[j].push(i); }
    }));
    nodes.forEach((n, i) => { // every radio hears at least one other
      if (near[i].length) return;
      let b = -1, bd = 9;
      nodes.forEach((m, j) => { const d = Math.hypot(n.x - m.x, n.z - m.z); if (j !== i && d < bd) { bd = d; b = j; } });
      near[i].push(b); near[b].push(i);
    });

    let W = 0, H = 0, dpr = 1, col = {}, hills = null;
    const proj = (x, z, h) => {
      const p = 1 / (1 + z * 2.3), y0 = H * .14, s = Math.max(W, H * 1.2) * .5;
      return [W * .5 + x * s * p, y0 + (H * 1.04 - y0) * p - h * H * .2 * p, p];
    };
    function drawHills() {
      hills = document.createElement("canvas"); fit(hills, W, H);
      const t = hills.getContext("2d"); t.scale(dpr, dpr); t.strokeStyle = col.line;
      const COLS = 84, ROWS = 40, X = 2.9, g = .4 + .6 * col.glow;
      for (let r = ROWS; r >= 0; r--) {
        const z = r / ROWS;
        t.globalAlpha = (.06 + .42 * (1 - z)) * g; t.lineWidth = .6 + (1 - z) * .6;
        t.beginPath();
        for (let c = 0; c <= COLS; c++) { const x = -X / 2 + X * c / COLS, [sx, sy] = proj(x, z, height(x, z)); c ? t.lineTo(sx, sy) : t.moveTo(sx, sy); }
        t.stroke();
      }
      t.globalAlpha = .06 * g;
      for (let c = 0; c <= COLS; c += 2) {
        const x = -X / 2 + X * c / COLS;
        t.beginPath();
        for (let r = 0; r <= ROWS; r++) { const z = r / ROWS, [sx, sy] = proj(x, z, height(x, z)); r ? t.lineTo(sx, sy) : t.moveTo(sx, sy); }
        t.stroke();
      }
    }
    function resize() {
      W = cv.clientWidth || innerWidth; H = cv.clientHeight || innerHeight;
      dpr = fit(cv, W, H); col = colors(); drawHills();
      nodes.forEach((n) => { [n.sx, n.sy, n.p] = proj(n.x, n.z, n.h + .02); });
    }

    // a packet starts at one radio and spreads three hops; a new one every couple of seconds
    const HOP = 700, waves = [];
    let next = 0, from = 0;
    function wave(now) {
      from = (from + 7) % nodes.length;
      const at = new Map([[from, { t: 0, by: -1, hop: 0 }]]), q = [from];
      while (q.length) {
        const i = q.shift(), me = at.get(i);
        if (me.hop >= 3 || (me.hop && !nodes[i].rpt && me.hop > 1)) continue;
        for (const j of near[i]) if (!at.has(j)) { at.set(j, { t: me.t + HOP + ((j * 97) % 23) * 11, by: i, hop: me.hop + 1 }); q.push(j); }
      }
      waves.push({ at, t0: now, end: Math.max(...[...at.values()].map((v) => v.t)) + 1200 });
    }
    function frame(now) {
      if (!W) resize();
      const quiet = still.matches;
      if (quiet) { waves.length = 0; wave(0); now = 1500; waves[0].t0 = 0; } // one packet, caught mid-way
      else if (now >= next) { wave(now); next = now + 2300; }
      while (waves.length && now - waves[0].t0 > waves[0].end) waves.shift();
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0); ctx.clearRect(0, 0, W, H); ctx.drawImage(hills, 0, 0, W, H);
      ctx.lineWidth = 1; ctx.strokeStyle = col.soft;
      nodes.forEach((a, i) => near[i].forEach((j) => {
        if (j < i) return; const b = nodes[j];
        ctx.globalAlpha = .14 * Math.min(a.p, b.p) + .04; ctx.beginPath(); ctx.moveTo(a.sx, a.sy); ctx.lineTo(b.sx, b.sy); ctx.stroke();
      }));
      const lit = new Map();
      for (const w of waves) {
        const t = now - w.t0, fade = Math.min(1, (w.end - t) / 900);
        for (const [j, v] of w.at) {
          if (t >= v.t) lit.set(j, Math.min(lit.get(j) ?? 1e9, t - v.t));
          if (v.by < 0) continue;
          const a = nodes[v.by], b = nodes[j], t0 = w.at.get(v.by).t, u = Math.min(1, Math.max(0, (t - t0) / (v.t - t0)));
          if (u <= 0) continue;
          const mx = (a.sx + b.sx) / 2, my = Math.min(a.sy, b.sy) - 28 * Math.min(a.p, b.p) - 6, e = ease(u), n = Math.ceil(16 * e);
          ctx.strokeStyle = col.acc; ctx.lineWidth = 1.4; ctx.globalAlpha = .6 * fade;
          ctx.beginPath(); ctx.moveTo(a.sx, a.sy);
          for (let s = 1; s <= n; s++) { const k = Math.min(e, s / 16); ctx.lineTo(bez(a.sx, mx, b.sx, k), bez(a.sy, my, b.sy, k)); }
          ctx.stroke();
          if (u < 1) {
            ctx.globalAlpha = fade; ctx.fillStyle = col.text; ctx.shadowColor = col.acc; ctx.shadowBlur = 12 * col.glow;
            ctx.beginPath(); ctx.arc(bez(a.sx, mx, b.sx, e), bez(a.sy, my, b.sy, e), 2.6, 0, 7); ctx.fill(); ctx.shadowBlur = 0;
          }
        }
      }
      nodes.forEach((n, i) => {
        const age = lit.has(i) ? lit.get(i) : -1, on = age >= 0 && age < 2400, r = (n.rpt ? 4.6 : 3) * (.5 + .6 * n.p);
        if (age >= 0 && age < 1100) {
          ctx.strokeStyle = col.acc; ctx.globalAlpha = (1 - age / 1100) * .8; ctx.lineWidth = 1.3;
          ctx.beginPath(); ctx.arc(n.sx, n.sy, r + age / 1100 * 26 * n.p + 2, 0, 7); ctx.stroke();
        }
        ctx.globalAlpha = on ? .95 : .55; ctx.fillStyle = on ? col.acc : col.soft;
        ctx.shadowColor = col.acc; ctx.shadowBlur = on ? 12 * col.glow : 0;
        ctx.beginPath();
        if (n.rpt) { ctx.moveTo(n.sx, n.sy - r * 1.3); ctx.lineTo(n.sx + r, n.sy); ctx.lineTo(n.sx, n.sy + r * 1.3); ctx.lineTo(n.sx - r, n.sy); ctx.closePath(); }
        else ctx.arc(n.sx, n.sy, r, 0, 7);
        ctx.fill(); ctx.shadowBlur = 0;
      });
      ctx.globalAlpha = 1;
    }
    return { frame, resize };
  }

  // the header mark: a ridge line with four radios, a packet hopping along it and back
  function badge(cv, colors) {
    const ctx = cv.getContext("2d");
    let W = 0, H = 0, dpr = 1, col = {};
    const ridge = [[0, .78], [.12, .52], [.24, .66], [.38, .3], [.52, .58], [.64, .44], [.78, .2], [.9, .5], [1, .7]];
    const radios = [1, 3, 5, 6].map((i) => ridge[i]), LEG = 620, PAUSE = 500;
    const y = (x) => { for (let i = 1; i < ridge.length; i++) if (x <= ridge[i][0]) { const [x0, y0] = ridge[i - 1], [x1, y1] = ridge[i]; return y0 + (y1 - y0) * (x - x0) / (x1 - x0); } return ridge[ridge.length - 1][1]; };
    function resize() { W = cv.clientWidth || 96; H = cv.clientHeight || 28; dpr = fit(cv, W, H); col = colors(); }
    function frame(now) {
      if (!W) resize();
      if (still.matches) now = LEG * 1.5;
      const P = (radios.length - 1) * 2, cyc = P * LEG + PAUSE, t = now % cyc, leg = Math.min(P - 1, Math.floor(t / LEG)), u = Math.min(1, (t - leg * LEG) / LEG);
      const fwd = leg < radios.length - 1, a = fwd ? leg : P - leg, b = fwd ? a + 1 : a - 1;
      const X = (v) => 3 + v * (W - 6), Y = (v) => 3 + v * (H - 8);
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0); ctx.clearRect(0, 0, W, H);
      ctx.strokeStyle = col.line; ctx.lineWidth = 1;
      for (let k = 0; k < 3; k++) { // three contour lines, the nearest brightest
        ctx.globalAlpha = .25 + k * .25; ctx.beginPath();
        for (let i = 0; i <= 40; i++) { const x = i / 40, yy = Y(Math.min(1, y(x) + (2 - k) * .16)); i ? ctx.lineTo(X(x), yy) : ctx.moveTo(X(x), yy); }
        ctx.stroke();
      }
      const A = radios[a], B = radios[b], ax = X(A[0]), ay = Y(A[1]) - 2, bx = X(B[0]), by = Y(B[1]) - 2, mx = (ax + bx) / 2, my = Math.min(ay, by) - H * .28;
      const e = ease(Math.min(1, u * 1.15));
      ctx.globalAlpha = .7; ctx.strokeStyle = col.acc; ctx.lineWidth = 1.2; ctx.beginPath(); ctx.moveTo(ax, ay);
      for (let s = 1; s <= 12; s++) { const k = Math.min(e, s / 12); ctx.lineTo(bez(ax, mx, bx, k), bez(ay, my, by, k)); }
      ctx.stroke();
      radios.forEach(([rx, ry], i) => {
        const cx = X(rx), cy = Y(ry) - 2, hit = i === b && e >= 1;
        if (hit) { const g = (u - 1 / 1.15) * 1.15 / (1 - 1 / 1.15); ctx.globalAlpha = Math.max(0, .8 - g * .8); ctx.beginPath(); ctx.arc(cx, cy, 3 + g * 7, 0, 7); ctx.stroke(); }
        ctx.globalAlpha = 1; ctx.fillStyle = i === a || hit ? col.acc : col.soft; ctx.shadowColor = col.acc; ctx.shadowBlur = i === a || hit ? 8 * col.glow : 0;
        ctx.beginPath(); ctx.arc(cx, cy, 2.3, 0, 7); ctx.fill(); ctx.shadowBlur = 0;
      });
      if (e < 1 && t < P * LEG) { ctx.fillStyle = col.text; ctx.shadowColor = col.acc; ctx.shadowBlur = 8 * col.glow; ctx.beginPath(); ctx.arc(bez(ax, mx, bx, e), bez(ay, my, by, e), 2, 0, 7); ctx.fill(); ctx.shadowBlur = 0; }
      ctx.globalAlpha = 1;
    }
    return { frame, resize };
  }

  const start = (job) => { jobs.add(job); job.resize(); job.frame(performance.now()); run(); return job; };
  return {
    backdrop: (cv, colors) => cv && cv.getContext ? start(backdrop(cv, colors)) : null,
    badge: (cv, colors) => cv && cv.getContext ? start(badge(cv, colors)) : null,
    recolor() { for (const j of jobs) j.resize(); redrawAll(); }, // after a day / night switch
    pause(on) { for (const j of jobs) j.paused = !!on; }, // e.g. while a map fills the screen
  };
})();

// ---- links and pictures in a chat message, built from DOM nodes and textContent only (never HTML).
// A link opens in a new tab with no referrer. A link to a picture (GIF, PNG, JPEG or WebP over https, or a GIPHY page)
// also shows the picture under the message; at most three per message.
const HxRich = (() => {
  "use strict";
  const FIND = /\bhttps?:\/\/[^\s<>"'`]+/gi, PIC = /\.(gif|png|jpe?g|webp)$/i;
  const trim = (s) => { // punctuation that ends the sentence, not the link
    while (/[.,;:!?'"*>\]}]$/.test(s) || (s.endsWith(")") && (s.match(/\(/g) || []).length < (s.match(/\)/g) || []).length)) s = s.slice(0, -1);
    return s;
  };
  const parse = (s) => {
    let u; try { u = new URL(s); } catch (e) { return null; }
    if (u.protocol !== "https:" && u.protocol !== "http:") return null;
    if (u.username || u.password) return null; // name@host links hide where they really go
    return u;
  };
  const picture = (u) => {
    if (u.protocol !== "https:") return ""; // the page itself is https: a plain-http picture would be blocked anyway
    if (PIC.test(u.pathname)) return u.href;
    const h = u.hostname.toLowerCase(), m = u.pathname.match(/^\/gifs\/(?:[^/]*-)?([A-Za-z0-9]{5,40})\/?$/);
    if ((h === "giphy.com" || h === "www.giphy.com") && m) return "https://media.giphy.com/media/" + m[1] + "/giphy.gif";
    return "";
  };
  const link = (href, text) => {
    const a = document.createElement("a");
    a.href = href; a.textContent = text; a.target = "_blank"; a.rel = "noopener noreferrer nofollow"; a.referrerPolicy = "no-referrer";
    return a;
  };
  // text -> a fragment of text, links and (after them) pictures
  function render(text) {
    const f = document.createDocumentFragment(), pics = [];
    const s = String(text ?? "");
    let at = 0;
    for (const m of s.matchAll(FIND)) {
      const raw = trim(m[0]), u = parse(raw);
      if (!u) continue;
      if (m.index > at) f.append(document.createTextNode(s.slice(at, m.index)));
      f.append(link(u.href, raw));
      at = m.index + raw.length;
      const p = picture(u);
      if (p && pics.length < 3 && !pics.some((x) => x.src === p)) pics.push({ src: p, href: u.href, host: u.hostname });
    }
    if (at < s.length) f.append(document.createTextNode(s.slice(at)));
    if (pics.length) {
      const box = document.createElement("div"); box.className = "hxpics";
      for (const p of pics) {
        const a = link(p.href, ""), im = document.createElement("img");
        im.alt = "Picture from " + p.host; im.loading = "lazy"; im.decoding = "async"; im.referrerPolicy = "no-referrer";
        im.addEventListener("error", () => a.remove());
        im.src = p.src; a.append(im); a.className = "hxpic"; box.append(a);
      }
      f.append(box);
    }
    return f;
  }
  return { render, picture: (s) => { const u = parse(s); return u ? picture(u) : ""; } };
})();
