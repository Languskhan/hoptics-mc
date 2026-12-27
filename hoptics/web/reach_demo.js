/* Hoptics Reach: a made-up CoreScope server for the previews (not part of the firmware). It answers Reach's lookups in a
 * real server's shape, from the preview's own made-up nodes. MIT licence. */
"use strict";
// world: () => { me: { key (64 hex), name, lat, lon }, nodes: [{ key (64 hex), name, lat, lon, repeater }] }
const HxReachDemo = (world) => {
  const U = (s, n) => s.slice(0, n).toUpperCase(), adverts = [], types = new Map(), times = new Map();
  const reps = () => world().nodes.filter((n) => n.repeater && n.lat != null), far = (a, b) => Math.hypot((a.lon - b.lon) * 0.78, a.lat - b.lat);
  const watchers = () => { const m = world().me, r = reps().sort((a, b) => far(m, b) - far(m, a)); return [0.15, 0.4, 0.65, 0.85].map((f) => r[Math.floor(f * r.length)]).filter((x, i, l) => x && l.indexOf(x) === i); };
  const way = (to, seed) => { const m = world().me, d = far(m, to); return reps().filter((r) => r !== to && far(m, r) + far(r, to) < d * 1.18).sort((a, b) => far(m, a) - far(m, b)).filter((r, i) => (parseInt(r.key.slice(0, 2), 16) + seed + i) % 3).slice(0, 5); };
  const json = (x) => JSON.parse(JSON.stringify(x));
  return {
    sent(hash, type, at) { types.set(hash, type); times.set(hash, at); if (type === 4) adverts.unshift(hash); },
    async ask(kind, arg) {
      await new Promise((r) => setTimeout(r, kind === "links" ? 1200 : 250));
      const m = world().me, seed = parseInt(String(arg).slice(0, 2), 16) || 0;
      if (kind === "packet") { const t = types.get(arg) ?? 5; return json({ packets: [{ hash: arg, route_type: 1, payload_type: t, first_seen: new Date((times.get(arg) || Date.now() / 1000) * 1000).toISOString(), decoded_json: t === 4 ? JSON.stringify({ pubKey: m.key, name: m.name, lat: m.lat, lon: m.lon }) : "{}" }] }); }
      if (kind === "traces") return json({ traces: watchers().map((o, i) => ({ observer: o.key, observer_name: o.name, snr: [6.5, 1.25, -4.5, -9][i], rssi: -92 - i * 6, path_json: JSON.stringify(way(o, seed).map((r) => U(r.key, 4))) })) });
      if (kind === "hops") return json({ resolved: Object.fromEntries(String(arg).split(",").map((c) => [c, reps().filter((r) => U(r.key, c.length) === c)]).filter(([, l]) => l.length).map(([c, l]) => [c, { confidence: l.length === 1 ? "unique_prefix" : "ambiguous", candidates: l.map((r) => ({ name: r.name, pubkey: r.key, lat: r.lat, lon: r.lon })) }])) });
      if (kind === "observers") return json({ observers: watchers().map((o) => ({ id: o.key, name: o.name, lat: o.lat, lon: o.lon, iata: "DEMO" })) });
      if (kind === "adverts") return json({ packets: adverts.map((h) => ({ hash: h, decoded_json: JSON.stringify({ pubKey: m.key }) })) });
      if (kind === "find") return json({ nodes: world().nodes.filter((n) => n.name.toLowerCase().includes(String(arg).toLowerCase()) || n.key.startsWith(String(arg).toLowerCase())).slice(0, 8).map((n) => ({ public_key: n.key, name: n.name, role: n.repeater ? "repeater" : "companion", lat: n.lat, lon: n.lon })) });
      if (kind === "links") { const at = world().nodes.find((n) => n.key === arg) || m; return json({ links: reps().filter((r) => r.key !== arg).sort((a, b) => far(at, a) - far(at, b)).slice(0, 11).map((r, i) => ({ pubkey: r.key, name: r.name, lat: r.lat, lon: r.lon, we_hear: Math.round(420 / (1 + i * 0.7)), they_hear: i === 4 || i === 8 ? 0 : Math.round(390 / (1 + i * 0.8)) })), window: {} }); }
      return null;
    },
    async trace(codes) { await new Promise((r) => setTimeout(r, 2200)); return { snr: codes.map((c, i) => Math.round((9 - ((parseInt(c, 16) + i * 5) % 17)) * 4) / 4), back: 5.25 }; },
  };
};
