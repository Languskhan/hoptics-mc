/* Hoptics charts: the chart set from Hoptics Scope (stacked and line time charts, week heatmap, flow, honeycomb,
   radar, link-quality scatter, bars, rings) and its per-chart style switcher, shared by the Hoptics-MC companion page
   and the Hoptics dashboard (M7, G2, RC32, Heltec). MIT licence.
   Hand-made SVG, no libraries. Every piece of outside text (node names and the like) goes in with textContent, never
   as HTML. Colours come from the page's theme: pass a CSS variable name ("--cyan") or a tone ("c1", "good"...). */
const HxCharts = (() => {
  "use strict";
  const SVG_NS = "http://www.w3.org/2000/svg";
  const SVG_TAGS = new Set(["svg", "g", "path", "circle", "line", "rect", "text", "defs", "linearGradient", "radialGradient", "stop", "polygon", "tspan", "title"]);
  // h(tag, attrs, ...kids): builds DOM nodes. attrs.text is set as textContent; on* takes a function only.
  function h(tag, attrs, ...kids) {
    const el = SVG_TAGS.has(tag) ? document.createElementNS(SVG_NS, tag) : document.createElement(tag);
    if (attrs) for (const [k, v] of Object.entries(attrs)) {
      if (v == null || v === false) continue;
      if (k === "class") el.setAttribute("class", v);
      else if (k === "text") el.textContent = String(v);
      else if (k.startsWith("on")) { if (typeof v === "function") el.addEventListener(k.slice(2), v); }
      else if (k === "style" && typeof v === "object") Object.assign(el.style, v);
      else el.setAttribute(k, v === true ? "" : String(v));
    }
    for (const kid of kids.flat(Infinity)) { if (kid == null || kid === false) continue; el.append(kid instanceof Node ? kid : document.createTextNode(String(kid))); }
    return el;
  }
  const clear = (el) => { while (el.firstChild) el.removeChild(el.firstChild); return el; };
  const num = (n, d = 0) => (n == null || !isFinite(n) ? "—" : Number(n).toLocaleString(undefined, { maximumFractionDigits: d, minimumFractionDigits: d }));
  const fin = (v) => typeof v === "number" && isFinite(v);
  // a tone or CSS variable -> a colour the SVG can use (presentation attributes can't take var())
  const TONE = { c1: "--cyan", c2: "--green", c3: "--violet", good: "--green", warn: "--amber", bad: "--red", mute: "--hc-ink3" };
  const col = (c) => {
    const v = TONE[c] || c;
    if (typeof v !== "string" || !v.startsWith("--")) return typeof v === "string" ? v : "#888";
    return getComputedStyle(document.body).getPropertyValue(v).trim() || "#888";
  };
  let gid = 0;
  const nid = (p) => p + ++gid;
  function extent(vals, pad = 0.08) {
    const v = vals.filter(fin);
    if (!v.length) return [0, 1];
    let lo = Math.min(...v), hi = Math.max(...v);
    if (lo === hi) { lo -= 1; hi += 1; }
    const p = (hi - lo) * pad;
    return [lo - p, hi + p];
  }
  let miles = null; // a page that lets people pick miles says so with setMiles(() => true or false)
  const kmText = (km) => (km == null ? "—" : miles && miles() ? (km * 0.621371).toFixed(km < 16 ? 1 : 0) + " mi" : km < 10 ? km.toFixed(1) + " km" : Math.round(km) + " km");
  const empty = (text) => h("div", { class: "hc-empty", text });

  // ---- floating tip shared by the charts
  function tipFor(wrap) {
    const tip = h("div", { class: "hc-tip", hidden: true });
    wrap.append(tip);
    return {
      show(ev, title, rows = []) {
        clear(tip);
        tip.append(h("div", { class: "hc-tip-t", text: title }), ...rows.map(([k, v, tone]) =>
          h("div", { class: "hc-tip-r" }, tone ? h("i", { class: "hc-sw", style: { background: col(tone) } }) : null, h("span", { text: k }), h("b", { text: v }))));
        tip.hidden = false;
        const r = wrap.getBoundingClientRect();
        tip.style.left = Math.min(r.width - 190, Math.max(0, ev.clientX - r.left + 14)) + "px";
        tip.style.top = Math.max(0, ev.clientY - r.top + 14) + "px";
      },
      hide() { tip.hidden = true; },
    };
  }
  const hover = (el, tip, title, rows) => { el.addEventListener("pointermove", (e) => tip.show(e, title, rows)); el.addEventListener("pointerleave", () => tip.hide()); };
  const act = (el, fn) => {
    if (typeof fn !== "function") return el;
    el.classList.add("hc-click"); el.setAttribute("tabindex", 0); el.setAttribute("role", "button");
    el.addEventListener("click", fn); el.addEventListener("keydown", (e) => { if (e.key === "Enter" || e.key === " ") { e.preventDefault(); fn(); } });
    return el;
  };
  const legend = (items) => h("div", { class: "hc-lg" }, items.map(([name, c]) => h("span", null, h("i", { class: "hc-sw", style: { background: col(c) } }), name)));

  // ---- time chart with a hover crosshair. series: [{name, color, points: [[unixSec, value]...], fill}]
  // stack: series add up, each area on the one before it, and the tip shows a total.
  function timeChart(series, { height = 220, unit = "", band = null, fmt = (v) => num(v, 1), stack = false, onPick = null } = {}) {
    series = series.map((s) => ({ ...s, c: col(s.color), points: (s.points || []).filter((p) => fin(p[0])) }));
    if (stack) {
      const acc = new Map();
      series = series.map((s) => ({ ...s, points: s.points.map(([t, v]) => { const b = acc.get(t) || 0, top = b + (fin(v) && v > 0 ? v : 0); acc.set(t, top); return [t, top, b, v]; }) }));
    }
    const W = 800, H = height, L = 46, R = 12, T = 14, B = 26;
    const all = series.flatMap((s) => s.points.map((p) => p[1])), ts = series.flatMap((s) => s.points.map((p) => p[0]));
    const wrap = h("div", { class: "hc" });
    if (!ts.length) { wrap.append(empty("No data in this window yet")); return wrap; }
    let [lo, hi] = extent(band ? [...all, band[0], band[1]] : all);
    if (stack) lo = 0;
    const t0 = Math.min(...ts), t1 = Math.max(...ts);
    const X = (t) => L + ((t - t0) / (t1 - t0 || 1)) * (W - L - R), Y = (v) => T + (1 - (v - lo) / (hi - lo)) * (H - T - B);
    const svg = h("svg", { viewBox: `0 0 ${W} ${H}`, class: "hc-svg", role: "img" }), defs = h("defs");
    svg.append(defs);
    for (let i = 0; i <= 4; i++) { const v = lo + ((hi - lo) * i) / 4, y = Y(v); svg.append(h("line", { x1: L, x2: W - R, y1: y, y2: y, class: "hc-grid" }), h("text", { x: L - 8, y: y + 4, class: "hc-axis", "text-anchor": "end", text: fmt(v) })); }
    const span = t1 - t0;
    for (let i = 0; i <= 4; i++) {
      const t = t0 + (span * i) / 4, d = new Date(t * 1000);
      svg.append(h("text", { x: X(t), y: H - 6, class: "hc-axis", "text-anchor": i === 0 ? "start" : i === 4 ? "end" : "middle",
        text: span > 2 * 86400 ? d.toLocaleDateString([], { month: "short", day: "numeric" }) : d.toLocaleTimeString([], { hour: "2-digit", minute: "2-digit" }) }));
    }
    if (band) svg.append(h("rect", { x: L, width: W - L - R, y: Y(band[1]), height: Math.max(1, Y(band[0]) - Y(band[1])), class: "hc-band" }));
    for (const s of series) {
      const pts = s.points.filter((p) => fin(p[1]));
      if (!pts.length) continue;
      const id = nid("hctg");
      defs.append(h("linearGradient", { id, x1: 0, y1: 0, x2: 0, y2: 1 }, h("stop", { offset: 0, "stop-color": s.c, "stop-opacity": s.fill === false ? 0 : 0.28 }), h("stop", { offset: 1, "stop-color": s.c, "stop-opacity": 0 })));
      const d = pts.map((p, i) => `${i ? "L" : "M"}${X(p[0]).toFixed(1)} ${Y(p[1]).toFixed(1)}`).join("");
      if (stack) svg.append(h("path", { d: d + pts.slice().reverse().map((p) => `L${X(p[0]).toFixed(1)} ${Y(p[2]).toFixed(1)}`).join("") + "Z", fill: s.c, "fill-opacity": 0.22 }));
      else if (s.fill !== false) svg.append(h("path", { d: `${d}L${X(pts[pts.length - 1][0])} ${H - B}L${X(pts[0][0])} ${H - B}Z`, fill: `url(#${id})` }));
      svg.append(h("path", { d, fill: "none", stroke: s.c, "stroke-width": 2, "stroke-linejoin": "round", class: "hc-line" }));
    }
    const cross = h("line", { y1: T, y2: H - B, class: "hc-cross", visibility: "hidden" });
    const dots = series.map((s) => h("circle", { r: 4, fill: s.c, class: "hc-hdot", visibility: "hidden" }));
    svg.append(cross, ...dots);
    const tip = h("div", { class: "hc-tip", hidden: true });
    wrap.append(svg, tip);
    let at = null;
    svg.addEventListener("pointermove", (ev) => {
      const r = svg.getBoundingClientRect(), t = t0 + ((((ev.clientX - r.left) / r.width) * W - L) / (W - L - R)) * span;
      clear(tip); at = null;
      tip.append(h("div", { class: "hc-tip-t", text: new Date(t * 1000).toLocaleString([], { month: "short", day: "numeric", hour: "2-digit", minute: "2-digit" }) }));
      let shown = false;
      series.forEach((s, i) => {
        let best = null;
        for (const p of s.points) if (fin(p[1]) && (!best || Math.abs(p[0] - t) < Math.abs(best[0] - t))) best = p;
        if (!best) return;
        shown = true; at = best[0];
        dots[i].setAttribute("cx", X(best[0])); dots[i].setAttribute("cy", Y(best[1])); dots[i].setAttribute("visibility", "visible");
        cross.setAttribute("x1", X(best[0])); cross.setAttribute("x2", X(best[0]));
        tip.append(h("div", { class: "hc-tip-r" }, h("i", { class: "hc-sw", style: { background: s.c } }), h("span", { text: s.name }), h("b", { text: fmt(stack ? best[3] : best[1]) + unit })));
        if (stack && i === series.length - 1) tip.append(h("div", { class: "hc-tip-r hc-tot" }, h("span", { text: "Total" }), h("b", { text: fmt(best[1]) + unit })));
      });
      cross.setAttribute("visibility", shown ? "visible" : "hidden");
      tip.hidden = !shown;
      tip.style.left = Math.min(r.width - 180, Math.max(0, ev.clientX - r.left + 14)) + "px";
    });
    svg.addEventListener("pointerleave", () => { tip.hidden = true; cross.setAttribute("visibility", "hidden"); dots.forEach((d) => d.setAttribute("visibility", "hidden")); });
    if (typeof onPick === "function") { svg.classList.add("hc-click"); svg.addEventListener("click", () => { if (at != null) onPick(at); }); }
    return wrap;
  }

  // ---- horizontal bars. items: [{label, value, tone, onClick}]
  function bars(items, { fmt = (v) => num(v) } = {}) {
    if (!items.length) return empty("Nothing to show yet");
    const max = Math.max(1, ...items.map((i) => i.value || 0));
    return h("div", { class: "hc-bars" }, items.map((it) => act(h("div", { class: "hc-bar-row" },
      h("span", { class: "hc-bar-l", text: it.label }),
      h("span", { class: "hc-bar-track" }, h("span", { class: "hc-bar-fill", style: { width: (((it.value || 0) / max) * 100).toFixed(1) + "%", background: col(it.tone || "c1"), color: col(it.tone || "c1") } })),
      h("span", { class: "hc-bar-v", text: fmt(it.value) })), it.onClick)));
  }

  // ---- ring gauge, 0..1
  function ring(pct, { label = "", sub = "", tone = "c1", size = 112 } = {}) {
    const r = 44, c = 2 * Math.PI * r, p = Math.max(0, Math.min(1, pct || 0));
    return h("div", { class: "hc-ring", style: { width: size + "px" } },
      h("svg", { viewBox: "0 0 100 100" }, h("circle", { cx: 50, cy: 50, r, class: "hc-ring-bg" }),
        h("circle", { cx: 50, cy: 50, r, class: "hc-ring-fg", stroke: col(tone), "stroke-dasharray": `${(c * p).toFixed(1)} ${c.toFixed(1)}`, transform: "rotate(-90 50 50)" })),
      h("div", { class: "hc-ring-c" }, h("b", { text: label }), h("small", { text: sub })));
  }

  // ---- radar scope: nodes [{name, deg, km, tone, big, halo, sub, onClick}] around this node
  function radar(nodes, { size = 380, maxKm, sweep = true } = {}) {
    const placed = nodes.filter((n) => fin(n.deg) && fin(n.km));
    const wrap = h("div", { class: "hc hc-radar-w" });
    if (!placed.length) { wrap.append(empty(nodes.length ? "Needs this node's location and theirs." : "No nodes heard yet")); return wrap; }
    const C = size / 2, Rr = C - 18, far = maxKm || Math.max(5, ...placed.map((n) => n.km));
    const scale = (km) => Math.sqrt(Math.min(1, km / far)) * Rr; // square root spreads the close ones out
    const svg = h("svg", { viewBox: `0 0 ${size} ${size}`, class: "hc-radar", role: "img", "aria-label": "Nodes around this one, by direction and distance" });
    const id = nid("hcrd"), acc = col("--cyan");
    svg.append(h("defs", null,
      h("radialGradient", { id: id + "bg" }, h("stop", { offset: 0, "stop-color": acc, "stop-opacity": 0.14 }), h("stop", { offset: 1, "stop-color": acc, "stop-opacity": 0.02 })),
      h("linearGradient", { id: id + "sw", x1: 0, y1: 0, x2: 1, y2: 0 }, h("stop", { offset: 0, "stop-color": acc, "stop-opacity": 0 }), h("stop", { offset: 1, "stop-color": acc, "stop-opacity": 0.35 }))));
    svg.append(h("circle", { cx: C, cy: C, r: Rr, fill: `url(#${id}bg)`, class: "hc-rd-edge" }));
    [0.25, 0.5, 0.75, 1].forEach((f) => { svg.append(h("circle", { cx: C, cy: C, r: Rr * f, class: "hc-rd-ring" }), h("text", { x: C + 4, y: C - Rr * f + 12, class: "hc-rd-lab", text: kmText(far * f * f) })); });
    for (let a = 0; a < 360; a += 30) { const rad = ((a - 90) * Math.PI) / 180; svg.append(h("line", { x1: C, y1: C, x2: C + Math.cos(rad) * Rr, y2: C + Math.sin(rad) * Rr, class: "hc-rd-spoke" })); }
    ["N", "E", "S", "W"].forEach((l, i) => { const rad = ((i * 90 - 90) * Math.PI) / 180; svg.append(h("text", { x: C + Math.cos(rad) * (Rr + 10), y: C + Math.sin(rad) * (Rr + 10) + 4, class: "hc-rd-card", "text-anchor": "middle", text: l })); });
    if (sweep) svg.append(h("g", { class: "hc-rd-sweep", style: { animationDelay: -(Date.now() % 6000) / 1000 + "s" } },
      h("path", { d: `M${C} ${C}L${C + Rr} ${C}A${Rr} ${Rr} 0 0 0 ${C + Rr * Math.cos(-0.6)} ${C + Rr * Math.sin(-0.6)}Z`, fill: `url(#${id}sw)` })));
    const tip = tipFor(wrap);
    for (const n of placed) {
      const rad = ((n.deg - 90) * Math.PI) / 180, rr = scale(n.km), x = C + Math.cos(rad) * rr, y = C + Math.sin(rad) * rr, c = col(n.tone || "mute");
      const g = h("g", { class: "hc-rd-node", style: { color: c } },n.halo ? h("circle", { cx: x, cy: y, r: 9, class: "hc-rd-halo", stroke: c }) : null, h("circle", { cx: x, cy: y, r: n.big ? 4.5 : 3.2, fill: c, class: "hc-rd-dot" }));
      hover(g, tip, n.name || "?", [["Distance", kmText(n.km)], ["Bearing", Math.round(n.deg) + "°"], ...(n.sub || [])]);
      svg.append(act(g, n.onClick));
    }
    svg.append(h("circle", { cx: C, cy: C, r: 5, class: "hc-rd-me" }), h("circle", { cx: C, cy: C, r: 12, class: "hc-rd-me-ring" }));
    wrap.prepend(svg);
    return wrap;
  }

  // ---- week heatmap: points [[unixSec, value]] averaged into weekday x hour cells (local time), one hue
  function heatmap(points, { fmt = (v) => num(v, 1), unit = "", label = "Average", tone = "c1" } = {}) {
    const sum = Array.from({ length: 7 }, () => new Array(24).fill(0)), cnt = Array.from({ length: 7 }, () => new Array(24).fill(0));
    for (const [t, v] of points) {
      if (!fin(v) || !fin(t)) continue;
      const d = new Date(t * 1000), wd = (d.getDay() + 6) % 7, hr = d.getHours();
      sum[wd][hr] += v; cnt[wd][hr] += 1;
    }
    const avg = sum.map((r, i) => r.map((v, j) => (cnt[i][j] ? v / cnt[i][j] : null))), vals = avg.flat().filter((v) => v != null);
    const wrap = h("div", { class: "hc" });
    if (!vals.length) { wrap.append(empty("Not enough history yet. Check back after a day or two.")); return wrap; }
    const lo = Math.min(...vals), hi = Math.max(...vals), span = hi - lo || 1, c = col(tone);
    const W = 800, L = 44, B = 22, cw = (W - L) / 24, ch = 26, H = ch * 7 + B, days = ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"];
    const svg = h("svg", { viewBox: `0 0 ${W} ${H}`, class: "hc-svg hc-heat", role: "img", "aria-label": label + " by hour and day" }), tip = tipFor(wrap);
    avg.forEach((row, d) => {
      svg.append(h("text", { x: L - 8, y: d * ch + ch / 2 + 4, class: "hc-axis", "text-anchor": "end", text: days[d] }));
      row.forEach((v, hr) => {
        const cell = h("rect", { x: L + hr * cw + 1, y: d * ch + 1, width: cw - 2, height: ch - 2, rx: 4, class: v == null ? "hc-hm-none" : "hc-hm-cell", fill: v == null ? null : c, "fill-opacity": v == null ? null : (0.1 + (0.9 * (v - lo)) / span).toFixed(2) });
        hover(cell, tip, `${days[d]} ${String(hr).padStart(2, "0")}:00`, [[label, v == null ? "No data" : fmt(v) + unit]]);
        svg.append(cell);
      });
    });
    for (let hr = 0; hr < 24; hr += 3) svg.append(h("text", { x: L + hr * cw + cw / 2, y: H - 6, class: "hc-axis", "text-anchor": "middle", text: String(hr).padStart(2, "0") + ":00" }));
    wrap.prepend(svg);
    wrap.append(h("div", { class: "hc-hm-key" }, h("span", { text: fmt(lo) + unit }), h("i", { style: { background: `linear-gradient(90deg,transparent,${c})` } }), h("span", { text: fmt(hi) + unit })));
    return wrap;
  }

  // ---- flow (Sankey): everything -> kept or not -> why not. {total, kept: {label, value}, lost: {label}, reasons: [{label, value, onClick}]}
  function flow({ total, from = "Heard", kept, lost, reasons }) {
    const wrap = h("div", { class: "hc" });
    reasons = reasons.filter((r) => fin(r.value) && r.value > 0).sort((a, b) => b.value - a.value);
    const dropped = reasons.reduce((a, r) => a + r.value, 0), kv = Math.max(0, kept.value || 0);
    total = Math.max(total || 0, kv + dropped);
    if (!total) { wrap.append(empty("No packets in this window yet")); return wrap; }
    const W = 560, H = 320, T = 22, NW = 10, x1 = 70, x2 = 250, x3 = 400, gap2 = 34, gap3 = 8;
    const k = (H - T - 8 - gap2 - Math.max(0, reasons.length - 1) * gap3) / total;
    const svg = h("svg", { viewBox: `0 0 ${W} ${H}`, class: "hc-svg hc-flow", role: "img", "aria-label": "Where packets went" }), tip = tipFor(wrap);
    const pct = (v) => num((v / total) * 100, 1) + "%", cK = col("c1"), cL = col("c3");
    const band = (xa, ya, xb, yb, hh, c, title, rows, fn) => {
      const m = (xa + xb) / 2;
      const p = h("path", { d: `M${xa} ${ya}C${m} ${ya} ${m} ${yb} ${xb} ${yb}L${xb} ${yb + hh}C${m} ${yb + hh} ${m} ${ya + hh} ${xa} ${ya + hh}Z`, class: "hc-sk-link", fill: c });
      hover(p, tip, title, rows); svg.append(act(p, fn));
    };
    const fH = kv * k, dY = T + fH + gap2;
    band(x1 + NW, T, x2, T, fH, cK, kept.label, [["Packets", num(kv)], ["Share", pct(kv)]]);
    band(x1 + NW, T + fH, x2, dY, dropped * k, cL, lost.label, [["Packets", num(dropped)], ["Share", pct(dropped)]]);
    let src = dY, y3 = dY, lastLab = -99;
    const labs = [];
    reasons.forEach((r) => {
      const hh = r.value * k;
      band(x2 + NW, src, x3, y3, hh, cL, r.label, [["Packets", num(r.value)], ["Share of these", num((r.value / Math.max(1, dropped)) * 100, 1) + "%"]], r.onClick);
      svg.append(act(h("rect", { x: x3, y: y3, width: NW, height: Math.max(2, hh), rx: 3, fill: cL }), r.onClick));
      const ly = Math.max(y3 + hh / 2 + 4, lastLab + 16); lastLab = ly;
      labs.push(h("text", { x: x3 + NW + 8, y: ly, class: "hc-sk-lab" }, h("tspan", { text: r.label + " " }), h("tspan", { class: "hc-sk-v", text: num(r.value) })));
      src += hh; y3 += hh + gap3;
    });
    svg.append(h("rect", { x: x1, y: T, width: NW, height: total * k, rx: 3, fill: col("--hc-ink2") }),
      h("rect", { x: x2, y: T, width: NW, height: Math.max(2, fH), rx: 3, fill: cK }),
      h("rect", { x: x2, y: dY, width: NW, height: Math.max(2, dropped * k), rx: 3, fill: cL }),
      h("text", { x: x1 - 10, y: T + (total * k) / 2, class: "hc-sk-lab", "text-anchor": "end", text: from }),
      h("text", { x: x1 - 10, y: T + (total * k) / 2 + 18, class: "hc-sk-v", "text-anchor": "end", text: num(total) }),
      h("text", { x: x2, y: T - 8, class: "hc-sk-lab" }, h("tspan", { text: kept.label + " " }), h("tspan", { class: "hc-sk-v", text: `${num(kv)} · ${pct(kv)}` })),
      h("text", { x: x2, y: dY - 8, class: "hc-sk-lab" }, h("tspan", { text: lost.label + " " }), h("tspan", { class: "hc-sk-v", text: `${num(dropped)} · ${pct(dropped)}` })), ...labs);
    wrap.prepend(svg);
    return wrap;
  }

  // ---- honeycomb: every node as one hex, coloured by its tone. nodes [{name, tone, rows: [[k, v]], onClick}]
  function honeycomb(nodes, { cols = 18, words = { good: "Good link", warn: "Marginal", bad: "Poor", mute: "Stale or no signal" } } = {}) {
    const wrap = h("div", { class: "hc" });
    if (!nodes.length) { wrap.append(empty("No nodes heard yet")); return wrap; }
    cols = Math.max(4, Math.min(cols, nodes.length));
    const r = 20, w = Math.sqrt(3) * r, rows = Math.ceil(nodes.length / cols), W = cols * w + w / 2 + 4, H = r * 2 + (rows - 1) * r * 1.5 + 4;
    const svg = h("svg", { viewBox: `0 0 ${W.toFixed(0)} ${H.toFixed(0)}`, class: "hc-svg hc-honey", role: "img", "aria-label": "Nodes by link quality" }), tip = tipFor(wrap);
    nodes.forEach((n, i) => {
      const row = Math.floor(i / cols), c = i % cols, cx = w / 2 + c * w + (row % 2 ? w / 2 : 0) + 2, cy = r + row * r * 1.5 + 2;
      const pts = [0, 1, 2, 3, 4, 5].map((k) => { const a = (Math.PI / 3) * k - Math.PI / 6; return `${(cx + (r - 1.5) * Math.cos(a)).toFixed(1)},${(cy + (r - 1.5) * Math.sin(a)).toFixed(1)}`; }).join(" ");
      const tone = n.tone || "mute", p = h("polygon", { points: pts, class: "hc-hx", fill: col(tone) });
      hover(p, tip, n.name || "?", [["Link", words[tone] || "", tone], ...(n.rows || [])]);
      svg.append(act(p, n.onClick));
    });
    wrap.prepend(svg);
    wrap.append(legend(Object.entries(words).map(([t, w2]) => [w2, t])));
    return wrap;
  }

  // ---- link quality scatter: SNR against RSSI, quadrants explain it. nodes [{name, snr, rssi, tone, kind, onClick}]
  function linkScatter(nodes, { kinds = [["Repeaters", "c1"], ["Other nodes", "c3"]] } = {}) {
    const wrap = h("div", { class: "hc" }), pts = nodes.filter((n) => fin(n.snr) && fin(n.rssi));
    if (!pts.length) { wrap.append(empty("No signal reports yet")); return wrap; }
    const W = 800, H = 340, L = 46, R = 12, T = 12, B = 40, x0 = -130, x1 = -40, y0 = -20, y1 = 15;
    const X = (v) => L + ((Math.max(x0, Math.min(x1, v)) - x0) / (x1 - x0)) * (W - L - R), Y = (v) => T + (1 - (Math.max(y0, Math.min(y1, v)) - y0) / (y1 - y0)) * (H - T - B);
    const svg = h("svg", { viewBox: `0 0 ${W} ${H}`, class: "hc-svg hc-scat", role: "img", "aria-label": "Link quality: SNR against RSSI" }), tip = tipFor(wrap);
    for (let v = -120; v <= -40; v += 20) svg.append(h("line", { x1: X(v), x2: X(v), y1: T, y2: H - B, class: "hc-grid" }), h("text", { x: X(v), y: H - B + 16, class: "hc-axis", "text-anchor": "middle", text: v }));
    for (let v = -20; v <= 10; v += 10) svg.append(h("line", { x1: L, x2: W - R, y1: Y(v), y2: Y(v), class: "hc-grid" }), h("text", { x: L - 8, y: Y(v) + 4, class: "hc-axis", "text-anchor": "end", text: v }));
    svg.append(h("line", { x1: X(-100), x2: X(-100), y1: T, y2: H - B, class: "hc-quad" }), h("line", { x1: L, x2: W - R, y1: Y(0), y2: Y(0), class: "hc-quad" }),
      h("text", { x: L + 8, y: T + 16, class: "hc-q-lab", text: "Quiet but clean" }), h("text", { x: W - R - 8, y: T + 16, class: "hc-q-lab", "text-anchor": "end", text: "Strong and clean" }),
      h("text", { x: L + 8, y: H - B - 8, class: "hc-q-lab", text: "Weak and noisy" }), h("text", { x: W - R - 8, y: H - B - 8, class: "hc-q-lab", "text-anchor": "end", text: "Loud but noisy" }),
      h("text", { x: L + (W - L - R) / 2, y: H - 4, class: "hc-axis", "text-anchor": "middle", text: "RSSI, dBm" }),
      h("text", { x: 12, y: T + (H - T - B) / 2, class: "hc-axis", "text-anchor": "middle", transform: `rotate(-90 12 ${T + (H - T - B) / 2})`, text: "SNR, dB" }));
    for (const n of pts) {
      const tone = n.tone || "c1", c = h("circle", { cx: X(n.rssi).toFixed(1), cy: Y(n.snr).toFixed(1), r: 6, class: "hc-sc-dot", fill: col(tone) });
      hover(c, tip, n.name || "?", [[n.kind || "", "", tone], ["RSSI", num(n.rssi) + " dBm"], ["SNR", num(n.snr, 1) + " dB"]]);
      svg.append(act(c, n.onClick));
    }
    wrap.prepend(svg);
    wrap.append(legend(kinds));
    return wrap;
  }

  // ---- style switcher: the first style is the default; the pick is kept per chart in this browser.
  // styled(key, [[id, label]...], build(id) -> Node) -> {seg, body, redraw()}
  const KEY = "hx.chartstyles";
  const mem = (() => { try { const o = JSON.parse(localStorage.getItem(KEY) || "{}"); return o && typeof o === "object" && !Array.isArray(o) ? o : {}; } catch (e) { return {}; } })();
  function styled(key, styles, build) {
    const seg = h("div", { class: "hc-seg", role: "group", "aria-label": "Chart style" }), body = h("div", { class: "hc-styled" });
    let cur = styles.some(([id]) => id === mem[key]) ? mem[key] : styles[0][0];
    const draw = () => {
      seg.querySelectorAll("button").forEach((b) => { const on = b.dataset.s === cur; b.classList.toggle("on", on); b.setAttribute("aria-pressed", on); });
      let el; try { el = build(cur); } catch (e) { el = empty("Couldn't draw this chart: " + e.message); }
      if (el && el.parentNode !== body) clear(body).append(el);
    };
    styles.forEach(([id, label]) => seg.append(h("button", { type: "button", "data-s": id, text: label, onclick: (e) => {
      e.stopPropagation(); cur = id; mem[key] = id; try { localStorage.setItem(KEY, JSON.stringify(mem)); } catch (x) { /* storage blocked */ }
      draw();
    } })));
    draw();
    return { seg, body, redraw: draw, get style() { return cur; } };
  }

  // compass maths for the radar
  const rad = (d) => (d * Math.PI) / 180;
  function bearing(a, b) {
    const y = Math.sin(rad(b.lon - a.lon)) * Math.cos(rad(b.lat)), x = Math.cos(rad(a.lat)) * Math.sin(rad(b.lat)) - Math.sin(rad(a.lat)) * Math.cos(rad(b.lat)) * Math.cos(rad(b.lon - a.lon));
    return ((Math.atan2(y, x) * 180) / Math.PI + 360) % 360;
  }
  function km(a, b) {
    const s = Math.sin(rad(b.lat - a.lat) / 2) ** 2 + Math.cos(rad(a.lat)) * Math.cos(rad(b.lat)) * Math.sin(rad(b.lon - a.lon) / 2) ** 2;
    return 12742 * Math.asin(Math.min(1, Math.sqrt(s)));
  }
  const place = (me, n) => (me && fin(me.lat) && fin(me.lon) && fin(n.lat) && fin(n.lon) && (n.lat || n.lon) ? { deg: bearing(me, n), km: km(me, n) } : {});

  // the charts' look; colours come from the page's theme variables
  const CSS = `
.hc{position:relative;width:100%}.hc-svg{width:100%;height:auto;display:block;overflow:visible}
.hc-grid{stroke:var(--hc-grid)}.hc-axis{fill:var(--hc-ink3);font-size:11px;font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace}
.hc-band{fill:var(--violet);fill-opacity:.07}.hc-cross{stroke:var(--hc-ink3);stroke-dasharray:3 4}.hc-hdot{stroke:var(--hc-bg);stroke-width:2}
.hc-line{filter:drop-shadow(0 0 6px color-mix(in srgb,var(--cyan) 30%,transparent))}
.hc-tip{position:absolute;top:6px;z-index:6;pointer-events:none;min-width:170px;padding:10px 12px;border-radius:12px;background:var(--hc-pop);border:1px solid var(--hc-edge);box-shadow:0 16px 40px -16px #000;font-size:12px;color:var(--text);-webkit-backdrop-filter:blur(10px);backdrop-filter:blur(10px)}
.hc-tip[hidden]{display:none}.hc-tip-t{color:var(--hc-ink3);margin-bottom:6px}.hc-tip-r{display:flex;gap:8px;align-items:center}.hc-tip-r b{margin-left:auto;padding-left:12px;font-variant-numeric:tabular-nums}
.hc-tot{border-top:1px solid var(--hc-edge);margin-top:4px;padding-top:4px}
.hc-sw{width:9px;height:9px;border-radius:3px;display:inline-block;flex:none}
.hc-lg{display:flex;gap:6px 14px;flex-wrap:wrap;align-items:center;font-size:12px;color:var(--hc-ink2);margin-top:8px}.hc-lg span{display:inline-flex;gap:6px;align-items:center}
.hc-empty{color:var(--hc-ink3);padding:24px 8px;text-align:center;font-size:13px}
.hc-bars{display:flex;flex-direction:column;gap:4px}.hc-bar-row{display:grid;grid-template-columns:minmax(90px,170px) 1fr 64px;gap:12px;align-items:center;padding:5px 8px;border-radius:9px}
.hc-bar-row.hc-click:hover{background:var(--hc-hi)}.hc-bar-l{color:var(--hc-ink2);font-size:13px;white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.hc-bar-track{height:8px;border-radius:8px;background:var(--hc-hi);overflow:hidden}.hc-bar-fill{display:block;height:100%;border-radius:8px;box-shadow:0 0 10px currentColor;animation:hcgrow .9s cubic-bezier(.2,.8,.2,1);transform-origin:left}
.hc-bar-v{text-align:right;font-variant-numeric:tabular-nums;font-size:12.5px;color:var(--hc-ink2)}
@keyframes hcgrow{from{transform:scaleX(0)}}
.hc-ring{position:relative}.hc-ring svg{width:100%;display:block}.hc-ring-bg{fill:none;stroke:var(--hc-hi);stroke-width:7}
.hc-ring-fg{fill:none;stroke-width:7;stroke-linecap:round;transition:stroke-dasharray 1s}.hc-ring-c{position:absolute;inset:0;display:grid;place-content:center;text-align:center}
.hc-ring-c b{font-size:20px;font-weight:500;font-variant-numeric:tabular-nums}.hc-ring-c small{display:block;font-size:10.5px;color:var(--hc-ink3)}
.hc-radar-w{display:flex;justify-content:center}.hc-radar{width:min(100%,420px);height:auto;display:block}
.hc-rd-edge{stroke:var(--cyan);stroke-opacity:.3}.hc-rd-ring{fill:none;stroke:var(--cyan);stroke-opacity:.14}.hc-rd-spoke{stroke:var(--cyan);stroke-opacity:.06}
.hc-rd-lab{fill:var(--hc-ink3);font-size:10px;font-family:ui-monospace,Menlo,Consolas,monospace}.hc-rd-card{fill:var(--cyan);font-size:11px;letter-spacing:.1em;opacity:.75}
.hc-rd-sweep{transform-origin:50% 50%;transform-box:view-box;animation:hcspin 6s linear infinite}@keyframes hcspin{to{transform:rotate(360deg)}}
.hc-rd-dot{filter:drop-shadow(0 0 5px currentColor)}.hc-rd-halo{fill:none;opacity:.5}.hc-rd-node.hc-click{cursor:pointer}.hc-rd-node:hover .hc-rd-dot{r:7}
.hc-rd-me{fill:var(--text);filter:drop-shadow(0 0 8px var(--cyan))}.hc-rd-me-ring{fill:none;stroke:var(--cyan);opacity:.6;animation:hcpulse 2.4s ease-out infinite;transform-origin:center;transform-box:fill-box}
@keyframes hcpulse{0%{transform:scale(.6);opacity:.8}100%{transform:scale(2.2);opacity:0}}
.hc-heat .hc-hm-cell:hover{stroke:var(--text);stroke-width:1.5}.hc-hm-none{fill:var(--hc-hi)}
.hc-hm-key{display:flex;align-items:center;gap:8px;justify-content:flex-end;font-size:11px;color:var(--hc-ink3);margin-top:6px}.hc-hm-key i{width:120px;height:8px;border-radius:4px}
.hc-flow{max-width:720px;margin:0 auto}.hc-sk-link{fill-opacity:.26;transition:fill-opacity .2s}.hc-sk-link:hover{fill-opacity:.55}.hc-sk-lab{fill:var(--hc-ink2);font-size:12.5px}.hc-sk-v{fill:var(--text);font-size:12px;font-variant-numeric:tabular-nums}
.hc-hx{fill-opacity:.55;stroke:var(--hc-bg);stroke-width:1;transition:fill-opacity .2s,transform .2s;transform-box:fill-box;transform-origin:center}.hc-hx:hover{fill-opacity:.95;transform:scale(1.18)}
.hc-quad{stroke:var(--hc-ink3);stroke-opacity:.6;stroke-dasharray:4 5}.hc-q-lab{fill:var(--hc-ink3);font-size:12px}
.hc-sc-dot{stroke:var(--hc-bg);stroke-width:2;transition:r .2s}.hc-sc-dot:hover{r:9}
.hc-click{cursor:pointer}.hc-click:focus-visible{outline:2px solid var(--cyan);outline-offset:2px}
.hc-seg{display:inline-flex;padding:2px;gap:2px;border-radius:10px;background:var(--hc-hi);border:1px solid var(--hc-edge);flex-wrap:wrap;text-transform:none;letter-spacing:0;font-weight:500}
.hc-seg button{border:0;background:none;padding:3px 10px;border-radius:8px;color:var(--hc-ink2);font:inherit;font-size:12px;cursor:pointer;transition:background .2s,color .2s}
.hc-seg button:hover{color:var(--text)}.hc-seg button.on{background:color-mix(in srgb,var(--cyan) 20%,transparent);color:var(--text);box-shadow:inset 0 0 0 1px color-mix(in srgb,var(--cyan) 40%,transparent)}
@media (prefers-reduced-motion:reduce){.hc-rd-sweep,.hc-rd-me-ring,.hc-bar-fill{animation:none}}`;
  const style = document.createElement("style");
  style.id = "hx-charts-css"; style.textContent = CSS;
  (document.head || document.documentElement).append(style);

  return { setMiles: (f) => { miles = f; }, h, clear, num, col, timeChart, bars, ring, radar, heatmap, flow, honeycomb, linkScatter, styled, place, km, bearing };
})();
