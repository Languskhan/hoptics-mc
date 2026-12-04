/* Hoptics-MC web dashboard: background and header art, chat links and pictures. MIT licence. */
// ---- Hoptics scene: the background and header art. A 3D model of the Sacramento Valley with radios on its towns
// and hilltops passing packets along, hop by hop, in the Hoptics wireframe style. All made-up; nothing is fetched. It draws at most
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
    const dpr = Math.min(2, devicePixelRatio || 1); // sharp on Retina and phone screens
    cv.width = Math.max(1, Math.round(w * dpr)); cv.height = Math.max(1, Math.round(h * dpr));
    return dpr;
  };
  const bez = (a, m, b, k) => (1 - k) ** 2 * a + 2 * (1 - k) * k * m + k * k * b;
  const ease = (u) => 1 - (1 - u) ** 3;

  // the page background: colors() returns { line, acc, text, soft, bg, glow (0..1) } from the page's own theme
  // ---- the Sacramento Valley in 3D, seen from the south: the Coast Range on the left, the Sutter Buttes in the
  // middle, the Sierra foothills rising on the right, cut by their river canyons. Real heights
  // (below), stretched 6x so the hills read. Radios sit on real towns and hilltops.
  const LAT0 = 38.25, LAT1 = 39.45, LON0 = -122.45, LON1 = -120.35, KX = 86.6, KZ = 111; // km per degree here
  const RIVERS = { // [lat, lon] down to the mouth, roughly
    sac: [[39.45, -122.02], [39.21, -122.0], [39.0, -121.93], [38.8, -121.72], [38.68, -121.6], [38.58, -121.51], [38.42, -121.52], [38.25, -121.57]],
    feather: [[39.45, -121.6], [39.14, -121.6], [38.98, -121.57], [38.79, -121.61]],
    yuba: [[39.42, -120.8], [39.27, -121.2], [39.18, -121.45], [39.14, -121.59]],
    bear: [[39.12, -120.75], [39.03, -121.2], [38.94, -121.5], [38.94, -121.58]],
    american: [[38.72, -121.15], [38.64, -121.27], [38.6, -121.42], [38.6, -121.51]],
  };
  const RADIOS = [ // name, lat, lon, repeater? (repeaters stand on high ground), label?
    ["Sutter Buttes", 39.206, -121.82, 1, 1], ["Mt Vaca", 38.4, -122.105, 1, 1], ["Blue Ridge", 38.75, -122.14, 1, 0],
    ["Pine Hill", 38.716, -120.985, 1, 1], ["Auburn", 38.9, -121.07, 1, 1], ["Grass Valley", 39.22, -121.06, 1, 1],
    ["Placerville", 38.73, -120.8, 1, 1], ["Georgetown", 38.91, -120.84, 1, 0], ["Sacramento", 38.58, -121.49, 1, 1],
    ["Davis", 38.545, -121.74, 0, 1], ["Woodland", 38.68, -121.77, 0, 0], ["Dixon", 38.45, -121.82, 0, 0],
    ["Vacaville", 38.36, -121.99, 0, 0], ["Elk Grove", 38.41, -121.37, 0, 0], ["Rancho Cordova", 38.59, -121.3, 0, 0],
    ["Folsom", 38.68, -121.17, 0, 1], ["Orangevale", 38.68, -121.22, 0, 0], ["Citrus Heights", 38.71, -121.28, 0, 0],
    ["Roseville", 38.75, -121.29, 0, 1], ["Rocklin", 38.79, -121.24, 0, 0], ["Lincoln", 38.89, -121.29, 0, 0],
    ["Yuba City", 39.14, -121.62, 0, 1], ["Marysville", 39.15, -121.58, 0, 0], ["Natomas", 38.65, -121.52, 0, 0],
    ["Cameron Park", 38.67, -120.99, 0, 0], ["Wheatland", 39.01, -121.42, 0, 0], ["Colusa", 39.21, -122.01, 0, 0],
    ["Williams", 39.15, -122.15, 0, 0], ["Galt", 38.26, -121.3, 0, 0], ["Winters", 38.52, -121.97, 0, 0],
  ];
  // real heights: a 60 x 40 grid over the area above, south to north, west to east, in metres (Open-Meteo elevation API,
  // 90 m Copernicus DEM; sampled Dec 2026), two base-64 characters a point
  const DEM = (() => {
    const A = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_", s = "AHAUBZAyAMAGDkF9AgB9AQAJAHAIAKAKAJAIAEACAAAAACAAAAAAAAAAAAACAFAJAOAQAVAWAcAjA8A9BsCOBdCnCKCtEgGJH5GJGDJJJdKdMUMwN8O8T9UlAWBJCpBqAoAMBGE0DWA-AfBRAaAMAcATAMAHAEACABAAAAAAAAABAAAAACAEANAJAPASAWAaAoApA1A8BsBjBQBQCECxCqFlEaGCE0GnKBMfM9LsN3OyRxVHB0D9DGBAAXAdBqGyHVBMBBD4CaD3AdAUAQAAAFADABAAAAAAAAAAAAACADAHAHAKANASATAWAnA3BFA9BDA8BYBqCbE2EWGbE4FtIAHcK5M2MpN1Q2RiRoTjFKE8ClAqAUATDnHCCiB1CKGDBGAxAiAXAPALAIAFADACABAAABAAAAABAEAHAKAKAOASAWAbAeAoBMBXBcBFBRCQDGFWFSGLGjIHIiFvMwM4NoNYNYP2TQX3LuGICwAaAXB0EsDfEYCaGvDrBRBWAfAZARAOAKAHAFAEAEADAAABAJADAFAHALAPASARAXAdAiA2AyBDBqBZBeDADWDmG0GqHYH1JrMZGEJZMMM3O_RPUOYGFZFyA3AZDGIbGxFMHpGBI8HfCQBSAjAaAUAQAMAJAIAHAEABAAAAABACAEAJAOASATAXAjAlAnAoBBA6BEBLCKCWDMFHGzHvH5JWLEMKMJMiNWPTQkQtUlTlIPA7AjCVG7G-IGEhEnKmFHCaCxA6AnAdAXAZAQAMALAHAEADAAAAAAADAFAGANAPAYAdAYAkAsA6AyA8BABoC7DcDaE2FVHdI6HyJmMDOjPJPORDR6UVVAXSBUAuAtGMIYJlE1EcFXHcH5CeBxBKAtAdAZAZAaAOALAHAGADABABACACAFAIANAcAXAcApAcAtAtBKA2BSCXCrDaDyFHGYH_I4JpMdOLL1OyRTRQRdUqOEOvBBBsBfCeGaHKE9B_D0EVEUDsBTAwAnAkAcAXATAQAMAJAHAEACAFADAEAHALAOAQAWAkAiAwAgA0AvA5CMCCCvDwEZEoGwH6JjK6L8N4OIQsSETbVNWPUkWSETD_GqDAGMExGHB_B_ChHREDB2AyAoAjAdAYAWARAMANAGAGADACADAHALALATASASAnAvA1AoAvBHBpCICuB5DSC2EeHZI2KmKRK2MMOTO_Q5S4U9WqZOZqHcIrE0FvFQIzDJB_E0FvHpCkBSBBAoAiAdAbATARAOAMAHAEADAEAGARALAOANASAZAkAzA9A-AxBbCdCeEHEhCxEyEYGNHuKGLkMDOUO-RrR5S-VVVVXcZgJMFqGhDcIAEWB_CmGuKqHoCCBtA6AqAjAgAZAUARAPAGAFAFADAFAGAJATANAWAbAaAjAyA6BXBJB-CKExEbFgD_FXEwHTIiJtKDLlMzQgNcRRT3VRW6ZEYaEsDODSChEQB_B_GcLfIcIWB5BhA1AvAlAgAZAUARALAIAGAEAEAJADAFAJASAYAhArAeAoA8BYBxCJCVE1E5GOEgGuIgE7HcJzJLKcJIPHRvTMUzVIX6Z5cND6DTDpFyC4B_DVI_KzGsFfBnBHA2AsAlAiAaAVAUAMAIAIADAGAEAIAHALASAaAeAsA4BHAyBSBpDeC6FkFGGWGlFxJAGEKXGIIwKlKAMaQFTPW3X-ZIZvbgGVGyDYCqETCCEiLaG5FiCEBdA4AxArAnAkAgAaAVAMAQAHABAFABAIAIANASAcAuAuA0BHBTBXBwDdE6F7F3HJGjHPH4ILKBLRMvL7MsOxRyVeVHXXWjZbanFNEWDqFfDxE4FCHZDuBkBGBCAzAwAuApAiAbAWAPALAKAHAFAGAFAEAIARAZAbAzAxA1BABfCECECiDvFTH7GHFqHBIJIWKZKOLAMTN0P0RMTaTuXdYFZJasFgC8FaG8FrDfKxFyBsBSC5BNA6A1A3BEA6AWAUAQAKAIAIAFAOAFAFALAQAYAhAmArA0BGBeCBCECiCrE2F2E-EzFmHUIVKJM7OIPaP9QfTeRiUnVDV8X2ZJFUDwJfJzEbETIsESBdEcCqBkBEBDA-A8AVARAMALAKAIAGAMAIAFAJALARAWAhAlAsA1BCClCNChD8DWCwD-GNGoHeEYF4GcIxKGO-PeRvQeS1Q6PvQ_SBWUFyE2FJHqHHJgIhCACrHbCSByBLA2AzAdALALAJAJAIAOAGAKAGAGAIAMASAXAaAjAhA8ByBpCpClCEF4GPD7GHDiE2HgKdIgMQOcNpOdRMSYVyW3XtXwaMaMIqG-HoH2J7KBF2B1E7GhC0BrBdAzAtALAHAHAHAHAHAFAFAIAHAIAJANARAYAdAnAoBLBzB3CJDUDrFyGVFBEPG4JRJUK4KULaPuRCT0TaV0SPV7XwYcZmZNK-KDKkIXGcLDDaCrHYD4C-BuBaA-AQAJAGAGAIAHAHAGAFAJAMAIALAPASAYAbAhAqBJCODADEDvFRDrG2HBHdIbKCJ9LRMsNtOtR3T-WqXGWYZ_WYXBX6Y2LdMDGVKZF4H5CeIAG9DyCbBnBQAeAQAIAGAGAJAHAFAFAGAIAKAKANAPAUAZAeAjArA7BZBrCjECFlGgHSHdIiI7KNLrMaNwO2TcTfUrU2U2WGYPZNazYDbUL8FkEBFzLuG7GDFNEkDmCCBcA6AmATAIAGALAIAHAGAGAHAKARALARARAUAaAdAkAtA-BaBrCzF0GuHeHiDAJCKkLnLLNcPGP1TpSVTeSvUkRNYHaKbGa1bwGKHpHTECJrDkEZFOETChBqBLAuAXAOAIAHAKAIAGAGAHAIAKAMAOAQATAWAZAcAfAsBICTDeEwGIGkGxH6GaJIDwDvFkLvLWPsSBIbUHS9V5YCTAViXMZvaiGjJUI7IiIkDMDxEGDKBzBPA5AfAMAIAHAHAIAIAIAIAJAJALANAMAPAVAcAZAhAoBEBJCKDZG7GTGbIIIkIyE2JwL2LXHkP5Q0L8J4Q2UET0YqY3Thb1aKa-KBJcIRHkHUDMC1DjCbBPA3ApAVAJAIAIAIAJALAJAQAKAKAOAOANAQAVAVAZAhAlBWB3CJEaDLG1G0ILH-JwJUEsMIOhPpMBLIM8IaTKP7W3UlZBYgblc-eOIHG8F8FgGACqCeBdBBA6AoAZAQAJALAJALAMAJAJAKALANAQAMAQARAWAZAeAmA0BaChEcF0FUHJG-HcJfKMKXKXI1KzOrRnSxKPPTUPVga6SIZ-YhYPgWlJLFGJGBD8DzBmB9BQAxAkAZATANAJAMALAMALAKAKALAMAOAQAUARASAVAZAeAjA1B6CnEZE0G9HmGoHEIuJWKvImM1MlMLRKTpPQT8V_YDa9WsZqb7arVtV3H8GVDDD8CxBQBJAtAnAfAXASAMALANAQALAKAKALAMANAQASAWATAVAXAYAjApBGBPBmDREMFhIDHkKiJTI_MTHsJJNsRTRUT-TTWBRxXgYzcparYwaJgKh8GzIREhCNBWA1AqAgAeAZATAPAMALAOATAMAOANANAPARARASATAWAXAZAcAsAyB7B7DaG0GhHCIkL7KcJILRLCNKNuIfR1SYT7UuXfXcXXW_ded8dacpbWgdGeHiDhIzBVAvAoAeAWATAQAOANANAPANAUBfCQBWAUARASATATAVAaAeAjA1BbCCD_EQGHHSIcK4KSK7MSMhMPNHNDOERiM0OzQsYxZlaRcLe8bofkg6afhjHiJqG4HAA7AoAfAZAVASAPAOAPASARANAcE1ELCSAhASAUAWAVAVAaAeAmAmBgC0DJE1GNHOGyJELOLbN3MnL8NuOhOPQxU3NgUbLqQxO6VWd7T1awf_d8iJG6J-FTGrBUAqAgAaAUARAPAPARARAQATAiBMC9DEAlAUAVAUAfAYAZAcAjBwBCB3CECqFLGaH8KBLZMhNWPbPVOjPASoRTV0UkVGWRaGc-WzUvdDj9cmhwdnJOIxEtDeBbAqAiAbAWARAQAQAZASAPAPASA7BTAeAUAXAWAdAZAaAeAgBLBuCQCeEaFZHkFuIVKzJ-L1MrM-QGPbPUTNS_VLUpXkZCa4a_drdKbCgmcId8fCI-EjC_CgBPAvAjAeAWATARASAUARAQAQAQAUAXAYAWAYAYAYAcAbAiAlBXBnDBETFsHyHQDvIYFEHmLZMWOPPSSlP0STVqXAXwVbYIaCbXd1clgMgrgOhElJINFwCxBnBmAxAsAbAYATARASAcATASASASATAWAYAYAbAaAdAbAaAjA2BJB2CxEmFkJGJ-EYKsJrJeMrJOL4LkO7TWSySDSpXFWKTeXzZ5bgeGghgHd1gJkXG4DbD0BgB2A3AiAaAZAUATATAXAUATATASAUAVAWAZAbAeAdAcAdAhBABlC3DMEwGcHYIuH2L1JlLTLdNBN_OuPYRCQ_OMNePBUSZ7cOZlapcJhhjgiRikmPJIF4CJB9CIAuAhAcAZAVAUAUAWAWAUAUAUAUAWAWAZAcAfApAgAiAyBXB6DaEiGlI5JMI0KuODLSHsJGJgOUTWUpSzWeWNQ8X1bbbdfDgdhri7gGgThtkQmLGJFaCUCNBgArAkAeAZAZAXAWAXAYAWAVAWAWAXAZAaAhAgAjAjAuA1B6CcDPHSEsLENSKVMTK-JMKDJaP7PVNrNBTcUxXfUjZedubgeZfrecgvinjqm-lPi2EvFYC0B8BkAtAoAjAcAcAZAYAaAYAZAXAYAYAZAbAdAhAiAkA7A1BmCdD9FwGeHfJPJ2MhMbMoKGKDNXQKSZTVU1SLVWScQFXTbcdOaZbtjKgCfdjVh4hVlj";
    const v = new Float32Array(s.length / 2);
    for (let i = 0; i < v.length; i++) v[i] = A.indexOf(s[2 * i]) * 64 + A.indexOf(s[2 * i + 1]);
    return v;
  })(), DC = 60, DR = 40;
  const hash = (x, y) => { const s = Math.sin(x * 127.1 + y * 311.7) * 43758.5453; return s - Math.floor(s); };
  const vnoise = (x, y) => {
    const xi = Math.floor(x), yi = Math.floor(y), xf = x - xi, yf = y - yi, u = xf * xf * (3 - 2 * xf), v = yf * yf * (3 - 2 * yf);
    const a = hash(xi, yi), b = hash(xi + 1, yi), c = hash(xi, yi + 1), d = hash(xi + 1, yi + 1);
    return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v;
  };
  const cr = (p0, p1, p2, p3, t) => p1 + .5 * t * (p2 - p0 + t * (2 * p0 - 5 * p1 + 4 * p2 - p3 + t * (3 * (p1 - p2) + p3 - p0)));
  const elev = (lat, lon) => { // the real grid, smooth in between (Catmull-Rom), with a little roughness that grows with height
    const fx = Math.max(0, Math.min(DC - 1.001, (lon - LON0) / (LON1 - LON0) * (DC - 1))), fy = Math.max(0, Math.min(DR - 1.001, (lat - LAT0) / (LAT1 - LAT0) * (DR - 1)));
    const i = Math.floor(fx), j = Math.floor(fy), u = fx - i, v = fy - j;
    const g = (x, y) => DEM[Math.max(0, Math.min(DR - 1, y)) * DC + Math.max(0, Math.min(DC - 1, x))];
    const row = (y) => cr(g(i - 1, y), g(i, y), g(i + 1, y), g(i + 2, y), u);
    const h = Math.max(0, cr(row(j - 1), row(j), row(j + 1), row(j + 2), v));
    return h + Math.min(h, 1500) * .035 * (vnoise(lat * 60, lon * 48) - .5);
  };

  function backdrop(cv, colors) {
    const ctx = cv.getContext("2d"), NX = 210, NZ = 140;
    const grid = new Float32Array((NX + 1) * (NZ + 1)), at = (i, j) => grid[j * (NX + 1) + i];
    for (let j = 0; j <= NZ; j++) for (let i = 0; i <= NX; i++) grid[j * (NX + 1) + i] = elev(LAT0 + (LAT1 - LAT0) * j / NZ, LON0 + (LON1 - LON0) * i / NX);
    const lerpH = (lat, lon) => { // from the grid, so radios sit exactly on the drawn ground
      const fi = Math.max(0, Math.min(NX - 1e-6, (lon - LON0) / (LON1 - LON0) * NX)), fj = Math.max(0, Math.min(NZ - 1e-6, (lat - LAT0) / (LAT1 - LAT0) * NZ));
      const i = Math.floor(fi), j = Math.floor(fj), u = fi - i, v = fj - j;
      return (at(i, j) * (1 - u) + at(i + 1, j) * u) * (1 - v) + (at(i, j + 1) * (1 - u) + at(i + 1, j + 1) * u) * v;
    };
    const XMID = (LON0 + LON1) / 2, XMAX = (LON1 - LON0) / 2 * KX, ZMAX = (LAT1 - LAT0) * KZ, EX = 6, CY = 62, CZ = 70;
    const nodes = RADIOS.map(([name, lat, lon, rpt, label]) => ({ name, lat, lon, rpt: !!rpt, label: !!label, h: lerpH(lat, lon) }));
    const near = nodes.map(() => []);
    nodes.forEach((a, i) => nodes.forEach((b, j) => {
      if (j <= i) return;
      const d = Math.hypot((a.lon - b.lon) * KX, (a.lat - b.lat) * KZ), reach = a.rpt && b.rpt ? 62 : a.rpt || b.rpt ? 20 + (a.h + b.h) / 90 : 10;
      if (d < reach) { near[i].push(j); near[j].push(i); }
    }));
    nodes.forEach((n, i) => { // every radio hears at least one repeater
      if (near[i].some((j) => nodes[j].rpt)) return;
      let b = -1, bd = 1e9;
      nodes.forEach((m, j) => { const d = Math.hypot((n.lon - m.lon) * KX, (n.lat - m.lat) * KZ); if (m.rpt && j !== i && d < bd) { bd = d; b = j; } });
      near[i].push(b); near[b].push(i);
    });

    let W = 0, H = 0, dpr = 1, col = {}, hills = null, F = 1, FX = 1, HZ = 0;
    const proj = (lat, lon, hm) => {
      const x = (lon - XMID) * KX, z = (lat - LAT0) * KZ, d = z + CZ;
      return [W / 2 + x * FX / d, HZ + (CY - hm / 1000 * EX) * F / d, CZ / d];
    };
    const rgb = (c) => { const t = document.createElement("canvas").getContext("2d"); t.fillStyle = c; t.fillRect(0, 0, 1, 1); return [...t.getImageData(0, 0, 1, 1).data].slice(0, 3); };
    function drawHills() {
      hills = document.createElement("canvas"); fit(hills, W, H);
      const t = hills.getContext("2d"); t.scale(dpr, dpr);
      const bg = rgb(col.bg), ln = rgb(col.line), tx = rgb(col.text), g = .4 + .6 * col.glow, dx = (LON1 - LON0) / NX * KX, dz = (LAT1 - LAT0) / NZ * KZ;
      const mix = (a, b, k) => a.map((c, n) => c + (b[n] - c) * k);
      const low = mix(bg, ln, .2), mid = ln, high = mix(ln, tx, .55); // valley floor, foothills, ridge tops
      const P = new Array((NX + 1) * (NZ + 1)), S = new Float32Array((NX + 1) * (NZ + 1));
      const L = [-.55, .62, .56]; // light from the north-west, above
      for (let j = 0; j <= NZ; j++) for (let i = 0; i <= NX; i++) {
        P[j * (NX + 1) + i] = proj(LAT0 + (LAT1 - LAT0) * j / NZ, LON0 + (LON1 - LON0) * i / NX, at(i, j));
        const hx = (at(Math.min(NX, i + 1), j) - at(Math.max(0, i - 1), j)) / 2000 * EX / dx, hz = (at(i, Math.min(NZ, j + 1)) - at(i, Math.max(0, j - 1))) / 2000 * EX / dz;
        S[j * (NX + 1) + i] = Math.max(0, (-hx * L[0] + L[1] - hz * L[2]) / Math.hypot(hx, 1, hz));
      }
      for (let j = NZ - 1; j >= 0; j--) { // far to near, so nearer ground covers what's behind it
        const fade = .4 + .6 * (1 - j / NZ);
        for (let i = 0; i < NX; i++) {
          const q = [j * (NX + 1) + i, j * (NX + 1) + i + 1, (j + 1) * (NX + 1) + i + 1, (j + 1) * (NX + 1) + i];
          const shade = (S[q[0]] + S[q[1]] + S[q[2]] + S[q[3]]) / 4, up = Math.min(1, (at(i, j) + at(i + 1, j + 1)) / 2 / 2000);
          const base = up < .25 ? mix(low, mid, up / .25 * .55) : mix(mix(low, mid, .55), high, Math.min(1, (up - .25) / .75));
          const lit = Math.max(.42, Math.min(1.3, .68 + 1.15 * (shade - .62) + .3 * up));
          const c = mix(bg, base, Math.min(1, lit * fade * g));
          t.fillStyle = t.strokeStyle = `rgb(${c.map(Math.round).join(",")})`;
          const a = P[q[0]], b = P[q[1]], cc = P[q[2]], d = P[q[3]];
          t.beginPath(); t.moveTo(a[0], a[1]); t.lineTo(b[0], b[1]); t.lineTo(cc[0], cc[1]); t.lineTo(d[0], d[1]); t.closePath(); t.fill(); t.lineWidth = .5; t.stroke();
        }
      }
      t.strokeStyle = col.line; // the Hoptics wireframe over the ground
      for (let j = NZ; j >= 0; j -= 3) {
        t.globalAlpha = (.06 + .26 * (1 - j / NZ)) * g; t.lineWidth = .4 + .5 * (1 - j / NZ);
        t.beginPath(); for (let i = 0; i <= NX; i++) { const p = P[j * (NX + 1) + i]; i ? t.lineTo(p[0], p[1]) : t.moveTo(p[0], p[1]); } t.stroke();
      }
      t.globalAlpha = .07 * g; t.lineWidth = .5;
      for (let i = 0; i <= NX; i += 5) { t.beginPath(); for (let j = 0; j <= NZ; j++) { const p = P[j * (NX + 1) + i]; j ? t.lineTo(p[0], p[1]) : t.moveTo(p[0], p[1]); } t.stroke(); }
      t.strokeStyle = col.acc; t.lineCap = t.lineJoin = "round"; t.shadowColor = col.acc; t.shadowBlur = 6 * col.glow; // rivers, glowing, following the ground
      for (const r of Object.values(RIVERS)) {
        t.globalAlpha = .7 * g; t.beginPath();
        for (let k = 1, first = 1; k < r.length; k++) for (let s = 0; s <= 12; s++) {
          const la = r[k - 1][0] + (r[k][0] - r[k - 1][0]) * s / 12, lo = r[k - 1][1] + (r[k][1] - r[k - 1][1]) * s / 12;
          if (la < LAT0 || la > LAT1 || lo < LON0 || lo > LON1) { first = 1; continue; }
          const p = proj(la, lo, lerpH(la, lo) + 15); t.lineWidth = .5 + 1.2 * p[2];
          first ? t.moveTo(p[0], p[1]) : t.lineTo(p[0], p[1]); first = 0;
        }
        t.stroke();
      }
      const lake = proj(38.74, -121.12, 160); // Folsom Lake
      t.globalAlpha = .35 * g; t.fillStyle = col.acc; t.beginPath(); t.ellipse(lake[0], lake[1], 16 * lake[2], 5 * lake[2], -.4, 0, 7); t.fill();
      t.shadowBlur = 0; t.globalAlpha = 1;
    }
    function resize() {
      W = cv.clientWidth || innerWidth; H = cv.clientHeight || innerHeight;
      dpr = fit(cv, W, H); col = colors();
      const yFar = H * (W < 720 ? .3 : .24), yNear = H * 1.02; // where the far and near edges of the flat valley fall
      F = (yNear - yFar) / (CY / CZ - CY / (CZ + ZMAX)); HZ = yFar - CY * F / (CZ + ZMAX); FX = (W < 720 ? .95 : .62) * W * CZ / XMAX;
      drawHills();
      nodes.forEach((n) => { [n.gx, n.gy, n.p] = proj(n.lat, n.lon, n.h); n.sx = n.gx; n.sy = n.gy - (n.rpt ? 16 : 8) * n.p; });
    }

    // a packet leaves a radio in town; repeaters pass it on, up to three hops, as MeshCore does
    const HOP = 650, waves = [];
    let next = 0, from = 0;
    function wave(now) {
      do from = (from + 11) % nodes.length; while (nodes[from].rpt);
      const at = new Map([[from, { t: 0, by: -1, hop: 0 }]]), q = [from];
      while (q.length) {
        const i = q.shift(), me = at.get(i);
        if (me.hop >= 3 || (i !== from && !nodes[i].rpt)) continue;
        for (const j of near[i]) if (!at.has(j)) { at.set(j, { t: me.t + HOP + ((j * 97) % 23) * 12, by: i, hop: me.hop + 1 }); q.push(j); }
      }
      waves.push({ at, t0: now, end: Math.max(...[...at.values()].map((v) => v.t)) + 1300 });
    }
    function frame(now) {
      if (!W) resize();
      if (still.matches) { waves.length = 0; wave(0); now = 1600; waves[0].t0 = 0; } // one packet, caught mid-way
      else if (now >= next) { wave(now); next = now + 2800; }
      while (waves.length && now - waves[0].t0 > waves[0].end) waves.shift();
      ctx.setTransform(dpr, 0, 0, dpr, 0, 0); ctx.clearRect(0, 0, W, H); ctx.drawImage(hills, 0, 0, W, H);
      ctx.lineWidth = 1; ctx.strokeStyle = col.soft; // who can hear whom
      nodes.forEach((a, i) => near[i].forEach((j) => {
        if (j < i) return; const b = nodes[j];
        ctx.globalAlpha = .12 * Math.min(a.p, b.p) + .05; ctx.beginPath(); ctx.moveTo(a.sx, a.sy); ctx.lineTo(b.sx, b.sy); ctx.stroke();
      }));
      const lit = new Map();
      for (const w of waves) {
        const t = now - w.t0, fade = Math.min(1, (w.end - t) / 900);
        for (const [j, v] of w.at) {
          if (t >= v.t) lit.set(j, Math.min(lit.get(j) ?? 1e9, t - v.t));
          if (v.by < 0) continue;
          const a = nodes[v.by], b = nodes[j], t0 = w.at.get(v.by).t, u = Math.min(1, Math.max(0, (t - t0) / (v.t - t0)));
          if (u <= 0) continue;
          const mx = (a.sx + b.sx) / 2, my = Math.min(a.sy, b.sy) - 40 * Math.min(a.p, b.p) - 6, e = ease(u), n = Math.ceil(18 * e);
          ctx.strokeStyle = col.acc; ctx.lineWidth = 1.5; ctx.globalAlpha = .7 * fade;
          ctx.beginPath(); ctx.moveTo(a.sx, a.sy);
          for (let s = 1; s <= n; s++) { const k = Math.min(e, s / 18); ctx.lineTo(bez(a.sx, mx, b.sx, k), bez(a.sy, my, b.sy, k)); }
          ctx.stroke();
          if (u < 1) {
            ctx.globalAlpha = fade; ctx.fillStyle = col.text; ctx.shadowColor = col.acc; ctx.shadowBlur = 14 * col.glow;
            ctx.beginPath(); ctx.arc(bez(a.sx, mx, b.sx, e), bez(a.sy, my, b.sy, e), 2.8, 0, 7); ctx.fill(); ctx.shadowBlur = 0;
          }
        }
      }
      const font = (p) => `600 ${Math.round(9 + 4 * p)}px system-ui,-apple-system,"Segoe UI",sans-serif`;
      nodes.forEach((n, i) => {
        const age = lit.has(i) ? lit.get(i) : -1, on = age >= 0 && age < 2400, r = (n.rpt ? 4.4 : 2.8) * (.55 + .7 * n.p);
        ctx.globalAlpha = .5; ctx.strokeStyle = on ? col.acc : col.soft; ctx.lineWidth = 1; // the pin, from the ground up
        ctx.beginPath(); ctx.moveTo(n.gx, n.gy); ctx.lineTo(n.sx, n.sy); ctx.stroke();
        ctx.beginPath(); ctx.ellipse(n.gx, n.gy, 4 * n.p + 1, 1.6 * n.p + .5, 0, 0, 7); ctx.stroke();
        if (age >= 0 && age < 1200) {
          ctx.strokeStyle = col.acc; ctx.globalAlpha = (1 - age / 1200) * .85; ctx.lineWidth = 1.4;
          ctx.beginPath(); ctx.ellipse(n.gx, n.gy, r + age / 1200 * 34 * n.p + 2, (r + age / 1200 * 34 * n.p + 2) * .38, 0, 0, 7); ctx.stroke();
        }
        ctx.globalAlpha = on ? 1 : .7; ctx.fillStyle = on ? col.acc : col.soft;
        ctx.shadowColor = col.acc; ctx.shadowBlur = on ? 14 * col.glow : 0;
        ctx.beginPath();
        if (n.rpt) { ctx.moveTo(n.sx, n.sy - r * 1.3); ctx.lineTo(n.sx + r, n.sy); ctx.lineTo(n.sx, n.sy + r * 1.3); ctx.lineTo(n.sx - r, n.sy); ctx.closePath(); }
        else ctx.arc(n.sx, n.sy, r, 0, 7);
        ctx.fill(); ctx.shadowBlur = 0;
        if (n.label && n.p > .36) {
          ctx.globalAlpha = on ? .95 : .55; ctx.fillStyle = on ? col.text : col.soft; ctx.font = font(n.p);
          ctx.lineJoin = "round"; ctx.lineWidth = 3; ctx.strokeStyle = col.bg; ctx.strokeText(n.name, n.sx + r + 5, n.sy + 3); ctx.fillText(n.name, n.sx + r + 5, n.sy + 3);
        }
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
