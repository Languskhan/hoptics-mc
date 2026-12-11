/* Hoptics web themes, shared by the Hoptics-MC companion page and the Hoptics dashboard (M7, G2, RC32, Heltec).
   MIT licence. Hoptics is the default; the other ten restyle colours, glass, type, card shapes, the background art
   and the 3D valley behind the page. Pure CSS and SVG made here: nothing is fetched, so the pages' strict CSP holds.
   The pick is kept in this browser only (localStorage "hx.theme"); nothing is sent to the node.
   Dracula, Nord, Tokyo Night and Catppuccin use those projects' published colour palettes (all MIT licensed). */
const HxTheme = (() => {
  "use strict";
  const KEY = "hx.theme";
  const enc = (s) => "url(\"data:image/svg+xml," + encodeURIComponent(s) + "\")";
  const seeded = (s) => () => ((s = (s * 16807) % 2147483647) - 1) / 2147483646;
  const svg = (w, h, body) => `<svg xmlns='http://www.w3.org/2000/svg' width='${w}' height='${h}' viewBox='0 0 ${w} ${h}'>${body}</svg>`;
  const MONO = 'ui-monospace,"Cascadia Mono","SF Mono",SFMono-Regular,Menlo,Consolas,monospace';
  const SANS = '-apple-system,BlinkMacSystemFont,"SF Pro Text","Segoe UI Variable","Segoe UI",Inter,Roboto,sans-serif';

  // ---- background art, drawn once as SVG
  const art = {
    sigil() { // a ring of runes around an inverted star, for Hellfire
      const P = (r, a) => [100 + r * Math.cos((a * Math.PI) / 180), 100 + r * Math.sin((a * Math.PI) / 180)];
      const star = [0, 2, 4, 1, 3].map((k) => P(70, 90 + k * 72).map((v) => v.toFixed(1)).join(",")).join(" ");
      let ticks = "";
      for (let i = 0; i < 36; i++) { const a = i * 10, [x1, y1] = P(80, a), [x2, y2] = P(i % 3 ? 86 : 92, a + (i % 2 ? 4 : -4)); ticks += `<path d='M${x1.toFixed(1)} ${y1.toFixed(1)}L${x2.toFixed(1)} ${y2.toFixed(1)}'/>`; }
      return enc(svg(200, 200, `<g fill='none' stroke='#c1121f' stroke-width='1.1'><circle cx='100' cy='100' r='96'/><circle cx='100' cy='100' r='78'/><circle cx='100' cy='100' r='26'/><polygon points='${star}'/>${ticks}</g>`));
    },
    thorns(c) { const w = 28; return enc(svg(w, 10, `<path d='M0 0L${w / 2} 10L${w} 0Z' fill='${c}'/>`)); },
    embers() { // sparks drifting up; tile is one screen tall, the layer is two, and it slides one tile
      const r = seeded(666); let b = "";
      for (let i = 0; i < 46; i++) b += `<circle cx='${(r() * 400).toFixed(0)}' cy='${(r() * 800).toFixed(0)}' r='${(0.6 + r() * 1.8).toFixed(1)}' fill='${["#ff7a1a", "#ff3b1f", "#ffc04d"][i % 3]}' opacity='${(0.35 + r() * 0.65).toFixed(2)}'/>`;
      return enc(svg(400, 800, b));
    },
    shapes() { // Bauhaus shapes for Geometry
      return enc(svg(240, 240, "<g opacity='.9'><circle cx='42' cy='46' r='22' fill='#f5c518'/><path d='M150 20l38 66h-76z' fill='#2ec4b6'/>" +
        "<rect x='176' y='150' width='38' height='38' fill='#ff595e' transform='rotate(18 195 169)'/><path d='M30 190a34 34 0 0 1 68 0z' fill='#1982c4'/>" +
        "<path d='M96 128l14-12 14 12 14-12 14 12' stroke='#ff924c' stroke-width='5' fill='none'/><g fill='#f2efe8'><circle cx='120' cy='206' r='3'/><circle cx='134' cy='206' r='3'/><circle cx='148' cy='206' r='3'/></g></g>"));
    },
    rain() { // falling characters for Terminal
      const r = seeded(1337), ch = "01ABCDEF/=+*ｱｲｳｴｵｶｷｸｹｺｻｼｽｾｿ"; let b = "";
      for (let x = 10; x < 400; x += 22) {
        const y0 = r() * 800, n = 8 + Math.floor(r() * 14);
        for (let i = 0; i < n; i++) b += `<text x='${x}' y='${((y0 + i * 18) % 800).toFixed(0)}' opacity='${(0.15 + (i / n) * 0.85).toFixed(2)}'>${ch[Math.floor(r() * ch.length)]}</text>`;
      }
      return enc(svg(400, 800, `<g fill='#33ff66' font-family='monospace' font-size='14'>${b}</g>`));
    },
    skyline() { // a night city along the bottom, for Tokyo Night
      const r = seeded(808); let b = "", x = 0;
      while (x < 1600) {
        const w = 40 + r() * 90, hh = 70 + r() * 210, y = 300 - hh;
        b += `<rect x='${x.toFixed(0)}' y='${y.toFixed(0)}' width='${w.toFixed(0)}' height='${hh.toFixed(0)}' fill='#11121b'/>`;
        for (let wy = y + 10; wy < 290; wy += 14) for (let wx = x + 7; wx < x + w - 8; wx += 12)
          if (r() < 0.16) b += `<rect x='${wx.toFixed(0)}' y='${wy.toFixed(0)}' width='5' height='7' fill='${["#e0af68", "#7dcfff", "#bb9af7", "#7aa2f7"][Math.floor(r() * 4)]}' opacity='.8'/>`;
        if (r() < 0.2) b += `<rect x='${(x + w / 2 - 1).toFixed(0)}' y='${(y - 26).toFixed(0)}' width='2' height='26' fill='#11121b'/><circle cx='${(x + w / 2).toFixed(0)}' cy='${(y - 27).toFixed(0)}' r='2.5' fill='#f7768e'/>`;
        x += w + 2 + r() * 6;
      }
      return enc(svg(1600, 300, b));
    },
    moon() { // crescent and stars, for Dracula
      const r = seeded(13); let b = "";
      for (let i = 0; i < 70; i++) b += `<circle cx='${(r() * 800).toFixed(0)}' cy='${(r() * 500).toFixed(0)}' r='${(0.4 + r()).toFixed(1)}' fill='#f8f8f2' opacity='${(0.2 + r() * 0.6).toFixed(2)}'/>`;
      return enc(svg(800, 500, b + "<circle cx='690' cy='90' r='40' fill='#f1fa8c' opacity='.85'/><circle cx='706' cy='78' r='36' fill='#1e1f29'/>"));
    },
    snow() {
      const r = seeded(42); let b = "";
      for (let i = 0; i < 60; i++) b += `<circle cx='${(r() * 400).toFixed(0)}' cy='${(r() * 800).toFixed(0)}' r='${(0.6 + r() * 1.6).toFixed(1)}' fill='#eceff4' opacity='${(0.25 + r() * 0.5).toFixed(2)}'/>`;
      return enc(svg(400, 800, b));
    },
    sparkle() {
      const r = seeded(7); let b = "";
      for (let i = 0; i < 26; i++) { const x = r() * 600, y = r() * 600, s = 2 + r() * 4, c = ["#f5c2e7", "#cba6f7", "#89dceb", "#f9e2af", "#a6e3a1"][i % 5];
        b += `<path d='M${x.toFixed(0)} ${(y - s).toFixed(1)}L${(x + s / 3).toFixed(1)} ${(y - s / 3).toFixed(1)}L${(x + s).toFixed(1)} ${y.toFixed(0)}L${(x + s / 3).toFixed(1)} ${(y + s / 3).toFixed(1)}L${x.toFixed(0)} ${(y + s).toFixed(1)}L${(x - s / 3).toFixed(1)} ${(y + s / 3).toFixed(1)}L${(x - s).toFixed(1)} ${y.toFixed(0)}L${(x - s / 3).toFixed(1)} ${(y - s / 3).toFixed(1)}Z' fill='${c}' opacity='.55'/>`; }
      return enc(svg(600, 600, b));
    },
  };
  // a full-screen layer; slide: slides it up (or down) by one tile, on the compositor only
  const layer = (extra) => "content:'';position:fixed;left:0;right:0;top:0;height:100vh;z-index:-1;pointer-events:none;" + extra;
  const drift = (dir) => `height:200vh;animation:hxt-${dir} 40s linear infinite;will-change:transform;`;
  const floor = (c, o) => layer(`top:auto;bottom:-12vh;left:-60%;right:-60%;height:58vh;opacity:${o};background:linear-gradient(${c} 1px,transparent 1px) 0 0/64px 64px,linear-gradient(90deg,${c} 1px,transparent 1px) 0 0/64px 64px;transform:perspective(300px) rotateX(64deg);transform-origin:50% 100%;-webkit-mask-image:linear-gradient(to top,#000 10%,transparent 90%);mask-image:linear-gradient(to top,#000 10%,transparent 90%);`);

  // ---- the themes. v: colours and shapes; wall: page background; under/over: art behind / in front of the 3D
  // valley; css: the theme's own touches; scene: colours for the valley; prev: the swatch in the picker.
  const THEMES = [
    { id: "hoptics", name: "Hoptics", tag: "The original: glass, teal and the valley at night", prev: "radial-gradient(circle at 50% 40%,#0f2a33,#060c11)", dot: ["#3fd6e0", "#46e08a", "#a78bfa"] },
    { id: "grid", name: "Grid Runner", tag: "Neon light-cycle grid, black glass and hard edges",
      prev: "linear-gradient(#00f0ff55 1px,transparent 1px) 0 0/10px 10px,linear-gradient(90deg,#00f0ff55 1px,transparent 1px) 0 0/10px 10px,#020509", dot: ["#00f0ff", "#ff7a00", "#dffcff"],
      v: { bg: "#020509", panel: "rgba(0,14,22,.74)", panel2: "rgba(0,240,255,.08)", edge: "rgba(0,240,255,.34)", edge2: "rgba(0,240,255,.62)", text: "#dffcff", muted: "#86c1cc", dim: "#4f7d88",
        cyan: "#00f0ff", green: "#00ffa3", amber: "#ffb000", red: "#ff3b5c", violet: "#8f7bff", blue: "#2f9bff", pink: "#ff4fd8", orange: "#ff7a00", onAcc: "#001218",
        radius: "3px", blur: "8px", hfont: '"Orbitron","Eurostile","Bank Gothic","Michroma","Segoe UI",sans-serif', hcase: "uppercase", htrack: ".14em", sky: ".8" },
      wall: "radial-gradient(ellipse 120% 60% at 50% 110%,rgba(0,240,255,.16),transparent 60%),#020509",
      under: layer("background:repeating-linear-gradient(0deg,rgba(0,240,255,.03) 0 1px,transparent 1px 3px);"),
      over: floor("rgba(0,240,255,.55)", ".22"),
      css: "body.hxt .card,body.hxt .tile,body.hxt header,body.hxt nav{box-shadow:0 0 0 1px rgba(0,240,255,.22),0 0 26px rgba(0,240,255,.12),inset 0 0 22px rgba(0,240,255,.05)}" +
        "body.hxt h1{filter:drop-shadow(0 0 8px rgba(0,240,255,.6))}body.hxt nav button.on{box-shadow:inset 0 -2px 0 #ff7a00,0 0 14px rgba(255,122,0,.25)}body.hxt .tile .v{filter:drop-shadow(0 0 7px rgba(0,240,255,.45))}",
      scene: { line: "#00f0ff", acc: "#ff7a00", text: "#dffcff", soft: "#4f7d88", bg: "#020509", glow: 1 } },
    { id: "outrun", name: "Outrun", tag: "Synthwave sunset: hot pink, chrome cyan, the retro sun",
      prev: "linear-gradient(#fede5d,#ff7edb 50%,#2b0a4a 51%,#12002b)", dot: ["#ff7edb", "#36f9f6", "#fede5d"],
      v: { bg: "#12002b", panel: "rgba(34,8,64,.58)", panel2: "rgba(255,126,219,.09)", edge: "rgba(255,126,219,.3)", edge2: "rgba(255,126,219,.58)", text: "#fff0fb", muted: "#d0a9e0", dim: "#9170aa",
        cyan: "#36f9f6", green: "#72f1b8", amber: "#fede5d", red: "#fe4450", violet: "#b893ff", blue: "#6c8cff", pink: "#ff7edb", orange: "#f97e72", onAcc: "#12002b",
        radius: "14px", blur: "22px", hfont: '"Futura","Trebuchet MS","Avenir Next","Segoe UI",sans-serif', hcase: "uppercase", htrack: ".12em", sky: ".7",
        btn: "linear-gradient(135deg,#ff7edb,#b893ff)" },
      wall: "linear-gradient(180deg,#12002b 0%,#2b0a4a 42%,#4a0d4f 62%,#1a0033 80%,#12002b 100%)",
      under: layer("left:50%;right:auto;top:12vh;height:auto;width:min(48vw,480px);aspect-ratio:1;transform:translateX(-50%);border-radius:50%;opacity:.6;background:linear-gradient(180deg,#fede5d 0%,#ff7edb 55%,#b83fff 100%);" +
        "-webkit-mask-image:linear-gradient(180deg,#000 0 50%,transparent 50% 54%,#000 54% 62%,transparent 62% 66%,#000 66% 73%,transparent 73% 78%,#000 78% 84%,transparent 84% 90%,#000 90% 94%,transparent 94%);" +
        "mask-image:linear-gradient(180deg,#000 0 50%,transparent 50% 54%,#000 54% 62%,transparent 62% 66%,#000 66% 73%,transparent 73% 78%,#000 78% 84%,transparent 84% 90%,#000 90% 94%,transparent 94%);"),
      over: floor("rgba(255,126,219,.6)", ".28"),
      css: "body.hxt h1,body.hxt .card h3{font-style:italic}body.hxt h1{background:linear-gradient(90deg,#fede5d,#ff7edb,#36f9f6);-webkit-background-clip:text;background-clip:text;color:transparent}" +
        "body.hxt .card,body.hxt .tile{box-shadow:0 18px 50px -20px rgba(255,126,219,.45),inset 0 1px 0 rgba(255,255,255,.12)}",
      scene: { line: "#ff7edb", acc: "#36f9f6", text: "#fff0fb", soft: "#9170aa", bg: "#12002b", glow: 1 } },
    { id: "hellfire", name: "Hellfire", tag: "Red and black. Runes, embers, blackletter: death metal",
      prev: "radial-gradient(circle at 50% 110%,#ff3b1f,#7a0000 40%,#070303 75%)", dot: ["#e0222f", "#ff8a1e", "#efe3d0"],
      v: { bg: "#070303", panel: "rgba(20,6,6,.8)", panel2: "rgba(170,10,20,.13)", edge: "rgba(190,20,30,.36)", edge2: "rgba(235,40,40,.62)", text: "#efe3d0", muted: "#b9a08a", dim: "#7d6151",
        cyan: "#e0222f", green: "#9cc84a", amber: "#ff8a1e", red: "#ff2a2a", violet: "#b0304a", blue: "#c45a3a", pink: "#ff4d6d", orange: "#ff6a00", onAcc: "#fff3e6",
        radius: "2px", blur: "10px", hfont: '"Old English Text MT","UnifrakturMaguntia","Blackletter","Luminari",Georgia,"Times New Roman",serif', hcase: "none", htrack: ".03em", sky: ".55",
        btn: "linear-gradient(180deg,#e0222f,#7a0a12)" },
      wall: "radial-gradient(120% 60% at 50% 118%,rgba(255,70,0,.4),rgba(130,0,0,.28) 38%,transparent 66%),radial-gradient(80% 50% at 50% -12%,rgba(100,0,0,.5),transparent 70%),#070303",
      under: () => layer(`left:50%;right:auto;top:50%;height:auto;width:min(88vmin,760px);aspect-ratio:1;margin:calc(min(88vmin,760px) / -2) 0 0 calc(min(88vmin,760px) / -2);opacity:.16;background:${art.sigil()} center/contain no-repeat;animation:hxt-turn 240s linear infinite;`),
      over: () => layer(`opacity:.7;background:${art.embers()} 0 0/400px 50% repeat;` + drift("up")),
      css: () => "body.hxt h1{filter:drop-shadow(0 0 9px rgba(255,40,40,.6)) drop-shadow(0 2px 0 #000)}body.hxt .card h3{font-size:19px;color:#f2e6d2;text-shadow:0 0 10px rgba(255,40,40,.35)}" +
        "body.hxt .card,body.hxt .tile{border-top-color:rgba(255,50,40,.75);box-shadow:inset 0 1px 0 rgba(255,80,60,.25),inset 0 -40px 60px -40px rgba(255,40,0,.18),0 18px 40px rgba(0,0,0,.6)}" +
        `body.hxt header::after{content:'';position:absolute;left:24px;right:24px;bottom:-9px;height:9px;pointer-events:none;background:${art.thorns("rgba(200,20,30,.85)")} 0 0/28px 9px repeat-x}` +
        "body.hxt .tile .v{color:#fff0e0;filter:drop-shadow(0 0 8px rgba(255,60,20,.45))}",
      scene: { line: "#8a1016", acc: "#ff3b1f", text: "#efe3d0", soft: "#7d6151", bg: "#070303", glow: 1 } },
    { id: "geometry", name: "Geometry", tag: "Bauhaus shapes, bold blocks, flat colour and hard shadows",
      prev: "radial-gradient(circle at 75% 30%,#f5c518 0 22%,transparent 23%),linear-gradient(135deg,transparent 60%,#2ec4b6 60%),#101418", dot: ["#f5c518", "#2ec4b6", "#ff595e"],
      v: { bg: "#101418", panel: "rgba(24,29,36,.94)", panel2: "rgba(255,255,255,.06)", edge: "rgba(242,239,232,.16)", edge2: "rgba(245,197,24,.7)", text: "#f2efe8", muted: "#aeb2b8", dim: "#737a83",
        cyan: "#2ec4b6", green: "#8ac926", amber: "#f5c518", red: "#ff595e", violet: "#9b72cf", blue: "#1982c4", pink: "#ff6fb5", orange: "#ff924c", onAcc: "#101418",
        radius: "0px", blur: "0px", hfont: '"Futura","Century Gothic","Avenir Next","Montserrat","Segoe UI",sans-serif', hcase: "uppercase", htrack: ".1em", sky: ".3",
        btn: "#f5c518" },
      wall: "#101418",
      under: () => layer(`opacity:.14;background:${art.shapes()} 0 0/240px 240px repeat;`),
      over: layer("opacity:.2;background:radial-gradient(circle at 104% -6%,#f5c518 0 22vmin,transparent calc(22vmin + 1px)),linear-gradient(36deg,#2ec4b6 0 16%,transparent 16%),radial-gradient(circle at -4% 60%,transparent 0 16vmin,#ff595e calc(16vmin + 1px) calc(16vmin + 14px),transparent calc(16vmin + 15px));"),
      css: "body.hxt .card,body.hxt .tile,body.hxt header,body.hxt nav{border-width:2px;box-shadow:7px 7px 0 rgba(0,0,0,.55)}" +
        "body.hxt .tile{border-top:6px solid var(--amber)}body.hxt .tile:nth-child(5n+2){border-top-color:var(--cyan)}body.hxt .tile:nth-child(5n+3){border-top-color:var(--red)}body.hxt .tile:nth-child(5n+4){border-top-color:var(--blue)}body.hxt .tile:nth-child(5n){border-top-color:var(--orange)}" +
        "body.hxt nav button.on{background:var(--amber);color:#101418;box-shadow:none}body.hxt h1{font-weight:800}",
      scene: { line: "#2ec4b6", acc: "#f5c518", text: "#f2efe8", soft: "#737a83", bg: "#101418", glow: 0.2 } },
    { id: "terminal", name: "Terminal", tag: "Green phosphor, scanlines and falling code",
      prev: "repeating-linear-gradient(0deg,#33ff6622 0 1px,transparent 1px 3px),radial-gradient(circle,#032a0c,#000500)", dot: ["#33ff66", "#ffd23f", "#b6ffc4"],
      v: { bg: "#000500", panel: "rgba(0,18,5,.84)", panel2: "rgba(51,255,102,.07)", edge: "rgba(51,255,102,.28)", edge2: "rgba(51,255,102,.6)", text: "#b6ffc4", muted: "#62d47d", dim: "#2f7a45",
        cyan: "#33ff66", green: "#33ff66", amber: "#ffd23f", red: "#ff4141", violet: "#7dffb0", blue: "#39d0ff", pink: "#d4ff3b", orange: "#ffb000", onAcc: "#001a06",
        radius: "2px", blur: "4px", font: MONO, hfont: MONO, hcase: "uppercase", htrack: ".08em", sky: ".45" },
      wall: "radial-gradient(ellipse at center,#031a08 0%,#000500 75%)",
      under: () => layer(`opacity:.22;background:${art.rain()} 0 0/400px 50% repeat;` + drift("down")),
      over: layer("background:repeating-linear-gradient(0deg,rgba(0,0,0,.28) 0 1px,transparent 1px 3px),radial-gradient(ellipse at center,transparent 55%,rgba(0,0,0,.6));"),
      css: "body.hxt{text-shadow:0 0 6px rgba(51,255,102,.28)}body.hxt .card h3::before{content:'> ';color:var(--cyan)}body.hxt .tile .v{filter:drop-shadow(0 0 6px rgba(51,255,102,.55))}",
      scene: { line: "#1f9e3f", acc: "#33ff66", text: "#b6ffc4", soft: "#2f7a45", bg: "#000500", glow: 1 } },
    { id: "prism", name: "Prism", tag: "Colourful: aurora gradients and rainbow-edged glass",
      prev: "radial-gradient(circle at 20% 20%,#f472b6,transparent 50%),radial-gradient(circle at 80% 30%,#22d3ee,transparent 50%),radial-gradient(circle at 50% 90%,#facc15,transparent 50%),#0b0820", dot: ["#f472b6", "#22d3ee", "#facc15"],
      v: { bg: "#0b0820", panel: "rgba(22,16,52,.5)", panel2: "rgba(255,255,255,.08)", edge: "rgba(255,255,255,.16)", edge2: "rgba(255,255,255,.34)", text: "#fbf8ff", muted: "#c3badf", dim: "#857caa",
        cyan: "#22d3ee", green: "#4ade80", amber: "#facc15", red: "#fb7185", violet: "#a78bfa", blue: "#60a5fa", pink: "#f472b6", orange: "#fb923c", onAcc: "#0b0820",
        radius: "22px", blur: "30px", sky: ".55", btn: "linear-gradient(120deg,#22d3ee,#a78bfa,#f472b6)" },
      wall: "radial-gradient(60vmax 50vmax at 10% 0%,rgba(244,114,182,.35),transparent 60%),radial-gradient(60vmax 50vmax at 95% 15%,rgba(34,211,238,.3),transparent 60%),radial-gradient(60vmax 50vmax at 60% 105%,rgba(250,204,21,.22),transparent 60%),radial-gradient(50vmax 40vmax at 0% 90%,rgba(167,139,250,.3),transparent 60%),#0b0820",
      over: layer("left:50%;top:50%;width:140vmax;height:140vmax;margin:-70vmax 0 0 -70vmax;opacity:.16;filter:blur(60px);background:conic-gradient(from 0deg,#f472b6,#facc15,#4ade80,#22d3ee,#a78bfa,#f472b6);border-radius:50%;animation:hxt-turn 90s linear infinite;will-change:transform;"),
      css: "body.hxt .card,body.hxt .tile,body.hxt header,body.hxt nav{position:relative;border-color:transparent}" +
        "body.hxt .card::before,body.hxt .tile::before,body.hxt header::before,body.hxt nav::before{content:'';position:absolute;inset:0;border-radius:inherit;padding:1px;pointer-events:none;background:linear-gradient(120deg,#22d3ee,#a78bfa,#f472b6,#facc15);" +
        "-webkit-mask:linear-gradient(#000 0 0) content-box,linear-gradient(#000 0 0);-webkit-mask-composite:xor;mask:linear-gradient(#000 0 0) content-box,linear-gradient(#000 0 0);mask-composite:exclude;opacity:.75}" +
        "body.hxt nav button.on{background:linear-gradient(120deg,rgba(34,211,238,.3),rgba(244,114,182,.3))}body.hxt h1{background:linear-gradient(90deg,#22d3ee,#a78bfa,#f472b6,#facc15);-webkit-background-clip:text;background-clip:text;color:transparent}",
      scene: { line: "#a78bfa", acc: "#f472b6", text: "#fbf8ff", soft: "#857caa", bg: "#0b0820", glow: 1 } },
    { id: "dracula", name: "Dracula", tag: "The popular purple dark palette, under a crescent moon",
      prev: "radial-gradient(circle at 78% 26%,#f1fa8c 0 9%,transparent 10%),linear-gradient(160deg,#282a36,#1e1f29)", dot: ["#bd93f9", "#ff79c6", "#50fa7b"],
      v: { bg: "#1e1f29", panel: "rgba(40,42,54,.82)", panel2: "rgba(68,71,90,.55)", edge: "rgba(98,114,164,.38)", edge2: "rgba(189,147,249,.62)", text: "#f8f8f2", muted: "#bfc3dc", dim: "#6272a4",
        cyan: "#bd93f9", green: "#50fa7b", amber: "#ffb86c", red: "#ff5555", violet: "#ff79c6", blue: "#8be9fd", pink: "#ff79c6", orange: "#ffb86c", onAcc: "#1e1f29",
        radius: "12px", blur: "18px", sky: ".55" },
      wall: "radial-gradient(80vmax 60vmax at 80% -10%,rgba(189,147,249,.2),transparent 60%),radial-gradient(60vmax 50vmax at 0% 100%,rgba(255,121,198,.12),transparent 60%),#1e1f29",
      under: () => layer(`background:${art.moon()} top right/min(100vw,1100px) auto no-repeat;opacity:.9;`),
      scene: { line: "#6272a4", acc: "#ff79c6", text: "#f8f8f2", soft: "#6272a4", bg: "#1e1f29", glow: 0.8 } },
    { id: "nord", name: "Nord", tag: "Arctic calm: frost blues, aurora and falling snow",
      prev: "linear-gradient(180deg,rgba(163,190,140,.5),rgba(136,192,208,.25) 30%,transparent 55%),#242933", dot: ["#88c0d0", "#a3be8c", "#b48ead"],
      v: { bg: "#242933", panel: "rgba(46,52,64,.78)", panel2: "rgba(67,76,94,.55)", edge: "rgba(129,161,193,.3)", edge2: "rgba(136,192,208,.6)", text: "#eceff4", muted: "#c3cad6", dim: "#7b8598",
        cyan: "#88c0d0", green: "#a3be8c", amber: "#ebcb8b", red: "#bf616a", violet: "#b48ead", blue: "#81a1c1", pink: "#b48ead", orange: "#d08770", onAcc: "#2e3440",
        radius: "10px", blur: "20px", sky: ".6" },
      wall: "linear-gradient(180deg,#2e3440,#242933 60%)",
      under: layer("height:60vh;opacity:.5;filter:blur(30px);background:radial-gradient(60% 40% at 30% 30%,rgba(163,190,140,.55),transparent 70%),radial-gradient(50% 35% at 65% 20%,rgba(136,192,208,.5),transparent 70%),radial-gradient(40% 30% at 85% 40%,rgba(180,142,173,.45),transparent 70%);animation:hxt-sway 30s ease-in-out infinite alternate;will-change:transform;"),
      over: () => layer(`opacity:.55;background:${art.snow()} 0 0/400px 50% repeat;` + drift("down")),
      scene: { line: "#81a1c1", acc: "#88c0d0", text: "#eceff4", soft: "#7b8598", bg: "#242933", glow: 0.7 } },
    { id: "tokyo", name: "Tokyo Night", tag: "Downtown at night: indigo, neon windows and rain",
      prev: "linear-gradient(0deg,#11121b 0 26%,transparent 26%),linear-gradient(180deg,#1a1b26,#24283b)", dot: ["#7aa2f7", "#bb9af7", "#7dcfff"],
      v: { bg: "#16161e", panel: "rgba(26,27,38,.8)", panel2: "rgba(41,46,66,.6)", edge: "rgba(122,162,247,.22)", edge2: "rgba(122,162,247,.55)", text: "#c0caf5", muted: "#a9b1d6", dim: "#565f89",
        cyan: "#7aa2f7", green: "#9ece6a", amber: "#e0af68", red: "#f7768e", violet: "#bb9af7", blue: "#7dcfff", pink: "#ff007c", orange: "#ff9e64", onAcc: "#16161e",
        radius: "14px", blur: "20px", sky: ".4" },
      wall: "radial-gradient(70vmax 50vmax at 50% 110%,rgba(187,154,247,.18),transparent 60%),linear-gradient(180deg,#1a1b26,#16161e)",
      under: layer("opacity:.12;background:repeating-linear-gradient(105deg,transparent 0 22px,rgba(125,207,255,.5) 22px 23px,transparent 23px 61px) 0 0/100% 50%;height:200vh;animation:hxt-down 6s linear infinite;will-change:transform;"),
      over: () => layer(`top:auto;bottom:0;height:min(32vh,300px);opacity:.82;background:${art.skyline()} bottom center/auto 100% repeat-x;-webkit-mask-image:linear-gradient(to top,#000 60%,transparent);mask-image:linear-gradient(to top,#000 60%,transparent);`),
      css: "body.hxt h1{filter:drop-shadow(0 0 8px rgba(187,154,247,.5))}",
      scene: { line: "#3b4261", acc: "#bb9af7", text: "#c0caf5", soft: "#565f89", bg: "#16161e", glow: 0.9 } },
    { id: "catppuccin", name: "Catppuccin Mocha", tag: "Soft pastels on warm dark: the cosy one",
      prev: "radial-gradient(circle at 25% 30%,#cba6f799,transparent 45%),radial-gradient(circle at 75% 70%,#f5c2e799,transparent 45%),#1e1e2e", dot: ["#cba6f7", "#f5c2e7", "#a6e3a1"],
      v: { bg: "#11111b", panel: "rgba(30,30,46,.78)", panel2: "rgba(49,50,68,.6)", edge: "rgba(108,112,134,.35)", edge2: "rgba(203,166,247,.6)", text: "#cdd6f4", muted: "#bac2de", dim: "#7f849c",
        cyan: "#cba6f7", green: "#a6e3a1", amber: "#f9e2af", red: "#f38ba8", violet: "#b4befe", blue: "#89b4fa", pink: "#f5c2e7", orange: "#fab387", onAcc: "#11111b",
        radius: "20px", blur: "24px", sky: ".45", btn: "linear-gradient(135deg,#cba6f7,#f5c2e7)" },
      wall: "radial-gradient(50vmax 40vmax at 15% 10%,rgba(203,166,247,.22),transparent 60%),radial-gradient(50vmax 40vmax at 90% 30%,rgba(245,194,231,.16),transparent 60%),radial-gradient(60vmax 40vmax at 50% 110%,rgba(137,220,235,.14),transparent 60%),#11111b",
      under: () => layer(`opacity:.7;background:${art.sparkle()} 0 0/600px 600px repeat;`),
      scene: { line: "#6c7086", acc: "#cba6f7", text: "#cdd6f4", soft: "#7f849c", bg: "#11111b", glow: 0.7 } },
  ];
  const byId = (id) => THEMES.find((t) => t.id === id);
  const val = (x) => (typeof x === "function" ? x() : x || "");

  let page = "mc", cur = "hoptics";
  // the variable names differ a little between the two pages; one theme fills both sets
  function varsFor(t) {
    const v = t.v, glass = `blur(${v.blur}) saturate(170%)`, sh = v.blur === "0px" ? "none" : "inset 0 1px 0 rgba(255,255,255,.08),0 16px 40px rgba(0,0,0,.38)";
    const shared = { "--text": v.text, "--cyan": v.cyan, "--green": v.green, "--amber": v.amber, "--red": v.red, "--violet": v.violet, "--blue": v.blue, "--pink": v.pink, "--orange": v.orange,
      "--wall": t.wall, "--radius": v.radius, "--font": v.font || SANS, "--hfont": v.hfont || "inherit", "--hcase": v.hcase || "none", "--htrack": v.htrack || "normal",
      "--btn": v.btn || v.cyan, "--onbtn": v.onAcc, "--sky": v.sky, "--pop": v.popc || "color-mix(in srgb," + v.bg + " 92%,transparent)",
      "--hc-ink2": v.muted, "--hc-ink3": v.dim, "--hc-grid": v.panel2, "--hc-pop": "color-mix(in srgb," + v.bg + " 94%,transparent)", "--hc-edge": v.edge2, "--hc-hi": v.panel2, "--hc-bg": v.bg };
    const m7 = { "--dim": v.muted, "--faint": v.panel2, "--glass": v.panel, "--glass2": v.panel2, "--edge": v.edge, "--th": "color-mix(in srgb," + v.bg + " 94%,transparent)", "--opt": v.bg,
      "--blur": v.blur, "--hi": v.panel2, "--hi2": "color-mix(in srgb," + v.cyan + " 18%,transparent)", "--shadow": sh };
    const mc = { "--bg": v.bg, "--bg2": v.bg, "--bar": "color-mix(in srgb," + v.bg + " 80%,transparent)", "--card": v.panel, "--card2": v.panel2, "--line": v.edge, "--line2": v.edge2,
      "--solid": v.bg, "--muted": v.muted, "--dim": v.dim, "--quiet": v.panel2, "--r": v.radius, "--glass": glass, "--shadow": sh,
      "--glow": "0 0 0 1px " + v.edge2 + ",0 8px 30px color-mix(in srgb," + v.cyan + " 14%,transparent)",
      "--mapf": "invert(1) hue-rotate(180deg) brightness(.8) contrast(.92) saturate(.5)" };
    return Object.entries({ ...shared, ...(page === "m7" ? m7 : mc) }).map(([k, x]) => k + ":" + x).join(";");
  }
  const KEYFRAMES = "@keyframes hxt-up{to{transform:translateY(-50%)}}@keyframes hxt-down{from{transform:translateY(-50%)}to{transform:translateY(0)}}" +
    "@keyframes hxt-turn{to{transform:rotate(360deg)}}@keyframes hxt-sway{from{transform:translateX(-6%)}to{transform:translateX(6%)}}" +
    "@media (prefers-reduced-motion:reduce){body.hxt::before,body.hxt::after{animation:none!important}}";
  function cssFor(t) {
    if (!t.v) return "";
    return `body.hxt{${varsFor(t)};color-scheme:dark}` + (t.under ? `body.hxt::before{${val(t.under)}}` : "") + (t.over ? `body.hxt::after{${val(t.over)}}` : "") + val(t.css) + KEYFRAMES;
  }

  // the picker: a button that opens a grid of themes. Everything is built from DOM nodes and textContent.
  const PICK_CSS = ".hxtp{position:fixed;z-index:80;width:min(560px,calc(100vw - 20px));max-height:min(70vh,640px);overflow:auto;padding:14px;border-radius:18px;background:color-mix(in srgb,var(--hc-bg,#0b1118) 92%,transparent);" +
    "border:1px solid var(--hc-edge,rgba(255,255,255,.2));box-shadow:0 30px 80px rgba(0,0,0,.55);-webkit-backdrop-filter:blur(24px) saturate(170%);backdrop-filter:blur(24px) saturate(170%);color:var(--text)}" +
    ".hxtp h4{margin:0 0 2px;font-size:15px}.hxtp p{margin:0 0 12px;font-size:12px;color:var(--hc-ink3,#888)}.hxtp-g{display:grid;grid-template-columns:repeat(auto-fill,minmax(160px,1fr));gap:10px}" +
    ".hxtp-o{display:flex;flex-direction:column;gap:6px;text-align:left;padding:8px;border-radius:14px;border:1px solid var(--hc-edge,rgba(255,255,255,.2));background:transparent;color:inherit;font:inherit;cursor:pointer;transition:transform .15s,border-color .15s}" +
    ".hxtp-o:hover{transform:translateY(-2px)}.hxtp-o.on{border-color:var(--cyan);box-shadow:0 0 0 2px color-mix(in srgb,var(--cyan) 40%,transparent)}" +
    ".hxtp-sw{position:relative;display:block;height:58px;border-radius:10px;overflow:hidden;border:1px solid rgba(255,255,255,.12)}.hxtp-sw i{position:absolute;bottom:8px;width:12px;height:12px;border-radius:50%;box-shadow:0 0 8px currentColor}" +
    ".hxtp-o b{font-size:13px}.hxtp-o small{font-size:11.5px;line-height:1.3;color:var(--hc-ink2,#aaa)}" +
    ".hxtp-b svg{width:16px;height:16px;display:block}";
  let pop = null;
  const closePop = () => { if (pop) { pop.remove(); pop = null; } };
  function openPop(btn) {
    if (pop) { closePop(); return; }
    pop = document.createElement("div"); pop.className = "hxtp"; pop.setAttribute("role", "dialog"); pop.setAttribute("aria-label", "Themes");
    const h4 = document.createElement("h4"); h4.textContent = "Theme";
    const p = document.createElement("p"); p.textContent = "Saved in this browser only. Everyone who opens this page picks their own.";
    const g = document.createElement("div"); g.className = "hxtp-g";
    for (const t of THEMES) {
      const o = document.createElement("button"); o.type = "button"; o.className = "hxtp-o" + (t.id === cur ? " on" : ""); o.setAttribute("aria-pressed", t.id === cur);
      const sw = document.createElement("span"); sw.className = "hxtp-sw"; sw.style.background = t.prev;
      t.dot.forEach((c, i) => { const d = document.createElement("i"); d.style.background = c; d.style.color = c; d.style.left = 8 + i * 16 + "px"; sw.append(d); });
      const b = document.createElement("b"); b.textContent = t.name;
      const s = document.createElement("small"); s.textContent = t.tag;
      o.append(sw, b, s);
      o.onclick = () => { set(t.id); closePop(); btn.focus(); };
      g.append(o);
    }
    pop.append(h4, p, g); document.body.append(pop);
    const r = btn.getBoundingClientRect(), w = pop.offsetWidth;
    pop.style.top = Math.min(r.bottom + 8, innerHeight - pop.offsetHeight - 10) + "px";
    pop.style.left = Math.max(10, Math.min(r.right - w, innerWidth - w - 10)) + "px";
    (pop.querySelector(".hxtp-o.on") || pop.querySelector(".hxtp-o")).focus({ preventScroll: true });
  }
  document.addEventListener("keydown", (e) => { if (e.key === "Escape") closePop(); });
  document.addEventListener("pointerdown", (e) => { if (pop && !pop.contains(e.target) && !e.target.closest(".hxtp-b")) closePop(); });
  addEventListener("resize", closePop);
  function button(btn) { // turns a button into the theme picker
    btn.classList.add("hxtp-b"); btn.title = "Theme"; btn.setAttribute("aria-label", "Theme"); btn.setAttribute("aria-haspopup", "dialog");
    const s = document.createElementNS("http://www.w3.org/2000/svg", "svg"); s.setAttribute("viewBox", "0 0 24 24"); s.setAttribute("fill", "none"); s.setAttribute("stroke", "currentColor"); s.setAttribute("stroke-width", "1.8");
    const pth = document.createElementNS("http://www.w3.org/2000/svg", "path");
    pth.setAttribute("d", "M12 3a9 9 0 1 0 0 18c1.1 0 1.6-.8 1.3-1.7-.3-.9-.1-1.8.9-2.1.6-.2 1.3-.2 2-.2A4.8 4.8 0 0 0 21 12a9 9 0 0 0-9-9zM7.5 12a1.2 1.2 0 1 1 0-2.4 1.2 1.2 0 0 1 0 2.4zm3-4a1.2 1.2 0 1 1 0-2.4 1.2 1.2 0 0 1 0 2.4zm5 0a1.2 1.2 0 1 1 0-2.4 1.2 1.2 0 0 1 0 2.4z");
    s.append(pth); btn.replaceChildren(s);
    btn.addEventListener("click", (e) => { e.stopPropagation(); openPop(btn); });
  }

  let styleEl = null;
  function set(id, quiet) {
    const t = byId(id) || THEMES[0];
    cur = t.id;
    if (!quiet) try { localStorage.setItem(KEY, cur); } catch (e) { /* storage blocked: still applies for this visit */ }
    styleEl.textContent = cssFor(t);
    document.body.classList.toggle("hxt", !!t.v);
    document.documentElement.dataset.hxTheme = cur;
    const meta = document.querySelector('meta[name="theme-color"]');
    if (meta) meta.setAttribute("content", t.v ? t.v.bg : page === "m7" ? "#071016" : "#070a14");
    document.dispatchEvent(new CustomEvent("hxtheme", { detail: { id: cur } }));
  }
  // init({page: "m7" | "mc"}): call once the body exists
  function init(o) {
    page = o && o.page === "m7" ? "m7" : "mc";
    const base = document.createElement("style"); base.textContent = PICK_CSS; document.head.append(base);
    styleEl = document.createElement("style"); styleEl.id = "hx-theme-css"; document.head.append(styleEl); // after the page's own CSS, so it wins
    let saved = null; try { saved = localStorage.getItem(KEY); } catch (e) { saved = null; }
    set(byId(saved) ? saved : "hoptics", true);
  }
  // colours for the 3D valley and the header mark: the theme's, or the page's own (fallback) for Hoptics
  const scene = (fallback) => { const t = byId(cur); return t && t.scene ? t.scene : fallback(); };
  return { init, set, button, scene, list: () => THEMES.map((t) => ({ id: t.id, name: t.name })), get current() { return cur; }, _cssFor: (id) => cssFor(byId(id)) };
})();
