#!/usr/bin/env python3
"""Draw the header montage as a flat-colour cartoon SVG (dusk scene)."""
OUT = []
def a(s): OUT.append(s)

INK = "#0a0f14"
SKIN = ["#f1c27d", "#c68642", "#e0ac69", "#8d5524", "#ffdbac"]

def limb(d, col, w=7):
    a(f'<path d="{d}" fill="none" stroke="{INK}" stroke-width="{w+2.4}" stroke-linecap="round" stroke-linejoin="round"/>')
    a(f'<path d="{d}" fill="none" stroke="{col}" stroke-width="{w}" stroke-linecap="round" stroke-linejoin="round"/>')

def hand(x, y, skin):
    a(f'<circle cx="{x}" cy="{y}" r="3.6" fill="{skin}" stroke="{INK}" stroke-width="1.2"/>')

def shoe(x, y, d=1):
    a(f'<ellipse cx="{x+2*d}" cy="{y}" rx="5.5" ry="3" fill="#1d232b" stroke="{INK}" stroke-width="1"/>')

def head(x, y, skin, hair, look=1, mood="o", cap=None):
    a(f'<circle cx="{x}" cy="{y}" r="10" fill="{skin}" stroke="{INK}" stroke-width="1.6"/>')
    if cap:
        a(f'<path d="M{x-10} {y-2}a10 10 0 0 1 20 0z" fill="{cap}" stroke="{INK}" stroke-width="1.4"/>')
        a(f'<path d="M{x+(2 if look>0 else -16)} {y-2}h14" stroke="{INK}" stroke-width="3" stroke-linecap="round"/>' if look else "")
    else:
        a(f'<path d="M{x-10} {y-1}q0-12 10-12q11 0 11 10q-6-5-12-3q-4 4-9 5z" fill="{hair}" stroke="{INK}" stroke-width="1.2"/>')
    ex = x + 3.5 * look
    a(f'<circle cx="{ex-3}" cy="{y+1}" r="1.4" fill="{INK}"/><circle cx="{ex+3}" cy="{y+1}" r="1.4" fill="{INK}"/>')
    if mood == "o":   # worried "o"
        a(f'<ellipse cx="{ex}" cy="{y+5.5}" rx="1.8" ry="2.2" fill="{INK}"/>')
    elif mood == "grit":
        a(f'<path d="M{ex-3} {y+5}h6" stroke="{INK}" stroke-width="1.6" stroke-linecap="round"/>')
    elif mood == "smile":
        a(f'<path d="M{ex-3} {y+4.5}q3 3 6 0" fill="none" stroke="{INK}" stroke-width="1.4" stroke-linecap="round"/>')
    elif mood == "huh":
        a(f'<path d="M{ex-3} {y+6}q3-2 6 1" fill="none" stroke="{INK}" stroke-width="1.4" stroke-linecap="round"/>')
        a(f'<path d="M{ex-5} {y-3.5}l3-1M{ex+2} {y-4.5}l3 1.5" stroke="{INK}" stroke-width="1.2" stroke-linecap="round"/>')

def torso(d, col):
    a(f'<path d="{d}" fill="{col}" stroke="{INK}" stroke-width="1.6" stroke-linejoin="round"/>')

def node(x, y, s=1, rot=0, ant=True):
    """a little ThinkNode-style box: x,y is the box centre"""
    g = f'<g transform="translate({x} {y}) rotate({rot}) scale({s})">'
    if ant:
        g += f'<rect x="2.2" y="-19" width="2.6" height="15" rx="1.2" fill="#2a3138" stroke="{INK}" stroke-width=".8"/><rect x="2" y="-5.5" width="3" height="2" fill="#d4b45c"/>'
    g += f'<rect x="-7" y="-4" width="14" height="11" rx="2.5" fill="#1e2329" stroke="#5b6470" stroke-width="1"/><circle cx="4" cy="-0.5" r="1.1" fill="#ff5a5a"/><circle cx="4" cy="2.5" r="1.1" fill="#46e08a"/></g>'
    a(g)

def q(x, y, sz=16, col="#ffd166"):
    a(f'<text x="{x}" y="{y}" font-family="-apple-system,Segoe UI,Arial,sans-serif" font-weight="800" font-size="{sz}" fill="{col}" stroke="{INK}" stroke-width="2.4" paint-order="stroke">?</text>')

def tree(cx, base, h=96, w=120):
    a(f'<path d="M{cx-7} {base}q4-{h*.5} 2-{h*.75}l10 0q-3 {h*.3} 3 {h*.75}z" fill="#5a3d2b" stroke="{INK}" stroke-width="1.6"/>')
    a(f'<path d="M{cx} {base-h*.55}l-26-20M{cx+2} {base-h*.62}l24-16" stroke="#5a3d2b" stroke-width="5" stroke-linecap="round"/>')
    top = base - h
    blobs = [(-w*.32, 20, 26), (w*.3, 18, 26), (-w*.1, 2, 30), (w*.14, 0, 28), (0, 26, 30), (-w*.38, 34, 18), (w*.4, 34, 18)]
    for dx, dy, r in blobs:
        a(f'<circle cx="{cx+dx:.0f}" cy="{top+dy+18:.0f}" r="{r}" fill="#1f5a45" stroke="{INK}" stroke-width="1.6"/>')
    for dx, dy, r in blobs:
        a(f'<circle cx="{cx+dx-4:.0f}" cy="{top+dy+13:.0f}" r="{r*.55:.0f}" fill="#2b7a5c"/>')

def ladder(x1, y1, x2, y2, rungs=6):
    import math
    dx, dy = x2 - x1, y2 - y1; L = math.hypot(dx, dy); nx, ny = -dy / L * 6, dx / L * 6
    for s in (-1, 1):
        a(f'<path d="M{x1+nx*s:.1f} {y1+ny*s:.1f}L{x2+nx*s:.1f} {y2+ny*s:.1f}" stroke="{INK}" stroke-width="4.6" stroke-linecap="round"/>')
        a(f'<path d="M{x1+nx*s:.1f} {y1+ny*s:.1f}L{x2+nx*s:.1f} {y2+ny*s:.1f}" stroke="#c9a46a" stroke-width="2.8" stroke-linecap="round"/>')
    for i in range(1, rungs + 1):
        t = i / (rungs + 1); px, py = x1 + dx * t, y1 + dy * t
        a(f'<path d="M{px-nx:.1f} {py-ny:.1f}L{px+nx:.1f} {py+ny:.1f}" stroke="#c9a46a" stroke-width="2.2"/>')

def motion(d): a(f'<path d="{d}" fill="none" stroke="#ffd166" stroke-width="1.8" stroke-linecap="round"/>')

W, H, G = 1400, 170, 158
a(f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" preserveAspectRatio="xMidYMax slice" class="montage" aria-hidden="true">')
# dusk sky details: moon and a few stars
a(f'<circle cx="760" cy="26" r="11" fill="#f4ecd0" opacity=".9"/><circle cx="765" cy="22" r="10" fill="#14232d" opacity=".9"/>')
for x, y in [(600, 18), (690, 44), (880, 14), (930, 50), (1120, 30), (1340, 16), (560, 60), (1000, 40)]:
    a(f'<circle cx="{x}" cy="{y}" r="1.2" fill="#e8f4ff" opacity=".7"/>')
# rolling ground
a(f'<path d="M0 {G}q120-10 260-4t300 2t320-6t300 4t220-2V{H}H0z" fill="#10261f" stroke="#2b7a5c" stroke-width="1.5"/>')

# 1. ladder against a tree, reaching up, ladder wobbling
tree(160, G, 104, 130)
ladder(96, G, 138, 72, 6)
motion("M84 120l-7-3M82 132l-8 0M86 108l-6-5")
limb("M118 104l-4 14l-8 6", "#2b3a55"); limb("M120 104l6 12l-2 10", "#2b3a55")
shoe(104, 125, -1); shoe(124, 127)
torso("M113 84q8-4 14 0l-2 22h-12z", "#2bb3a8")
limb("M125 88l9-16l4-8", "#2bb3a8", 6); hand(139, 63, SKIN[0])
limb("M115 90l-8 8", "#2bb3a8", 6); hand(106, 99, SKIN[0])
head(122, 74, SKIN[0], "#4a2c1d", look=1, mood="o", cap="#e85d4a")
node(142, 52, 1, -12)

# 2. on the roof with a mast; helper holds the ladder and looks up
a(f'<path d="M322 98l92-54l92 54z" fill="#6b3b3b" stroke="{INK}" stroke-width="1.8" stroke-linejoin="round"/>')
a(f'<path d="M334 96h160v{G-96}h-160z" fill="#2c3e57" stroke="{INK}" stroke-width="1.8"/>')
a(f'<rect x="352" y="112" width="30" height="22" rx="2" fill="#ffd98a" stroke="{INK}" stroke-width="1.5"/><path d="M367 112v22M352 123h30" stroke="{INK}" stroke-width="1.2"/>')
a(f'<rect x="420" y="118" width="22" height="{G-118}" rx="2" fill="#5a3d2b" stroke="{INK}" stroke-width="1.5"/>')
ladder(500, G, 486, 92, 5)
# roof person kneeling, gritting teeth
limb("M432 74l6 12l-10 4", "#38405a"); limb("M436 74l10 6l6 10", "#38405a")
torso("M426 56q8-4 14 1l-2 19h-12z", "#f08a4b")
limb("M438 60l10-6", "#f08a4b", 6); hand(450, 53, SKIN[1])
limb("M429 62l10 6", "#f08a4b", 6); hand(441, 70, SKIN[1])
head(434, 46, SKIN[1], "#1b1b1b", look=1, mood="grit")
a(f'<path d="M452 76V16" stroke="{INK}" stroke-width="4.2" stroke-linecap="round"/><path d="M452 76V16" stroke="#aeb8c2" stroke-width="2.4" stroke-linecap="round"/>')
node(452, 16, 1)
a('<path d="M466 4a10 10 0 0 1 10 10M470-2a16 16 0 0 1 14 16" fill="none" stroke="#3fd6e0" stroke-width="1.8" stroke-linecap="round"/>')
# helper at the ladder
limb("M520 136l-4 20", "#2b3a55"); limb("M524 136l4 20", "#2b3a55"); shoe(514, 157, -1); shoe(529, 157)
torso("M514 112q8-4 15 0l-2 25h-12z", "#8a6cf0")
limb("M516 118l-16 2", "#8a6cf0", 6); hand(498, 120, SKIN[2])
limb("M526 118l8 -10", "#8a6cf0", 6); hand(535, 106, SKIN[2])
head(522, 101, SKIN[2], "#7a4a2a", look=-1, mood="huh")
q(540, 92, 17)

# 3. yard: node held high, no repeaters
limb("M664 132l-6 24", "#2b3a55"); limb("M670 132l6 24", "#2b3a55"); shoe(656, 157, -1); shoe(678, 157)
torso("M658 106q9-4 16 0l-2 27h-12z", "#e85d8a")
limb("M661 110l-8-16l2-14", "#e85d8a", 6); hand(655, 79, SKIN[3])
limb("M672 110l8-16l-2-14", "#e85d8a", 6); hand(678, 79, SKIN[3])
head(666, 95, SKIN[3], "#111", look=0, mood="huh")
node(666, 76, 1.15)
q(632, 70, 16); q(694, 62, 21); q(706, 92, 14)
a(f'<g transform="translate(620 120)"><rect x="0" y="10" width="4" height="6" fill="#55606c"/><rect x="6" y="6" width="4" height="10" fill="#55606c"/><rect x="12" y="2" width="4" height="14" fill="#55606c"/>'
  f'<path d="M-2 0l20 18M18 0l-20 18" stroke="#ff5a5a" stroke-width="3" stroke-linecap="round"/></g>')

# 4. the hiker: five nodes on the pack and belt
a(f'<path d="M808 96q14-6 24 2l-2 40q-12 4-24-2z" fill="#3f6b4a" stroke="{INK}" stroke-width="1.8"/>')
a(f'<path d="M810 106h20M812 120h18" stroke="{INK}" stroke-width="1.2" opacity=".6"/>')
for x, y, r in [(806, 110, -8), (818, 128, 4), (800, 128, -14), (830, 134, 10)]:
    a(f'<path d="M{x} {y-14}v6" stroke="#c9a46a" stroke-width="1.6"/>'); node(x, y, .85, r, ant=True)
limb("M848 128l-10 28", "#6b5a3a"); limb("M852 128l8 14l4 14", "#6b5a3a"); shoe(836, 157, -1); shoe(866, 157)
torso("M838 100q9-5 17 0l-1 30h-15z", "#d9a441")
a(f'<path d="M838 124h17" stroke="{INK}" stroke-width="3"/>')
a(f'<path d="M851 126v6" stroke="#c9a46a" stroke-width="1.6"/>'); node(852, 140, .8, 8)
limb("M852 106l12 14", "#d9a441", 6); hand(865, 121, SKIN[4])
a(f'<path d="M866 150L876 70" stroke="{INK}" stroke-width="4" stroke-linecap="round"/><path d="M866 150L876 70" stroke="#a07a50" stroke-width="2.2" stroke-linecap="round"/>')
head(848, 89, SKIN[4], "#c9b48a", look=1, mood="smile", cap="#3fa7d6")
motion("M790 116l-7 1M792 132l-7 3")

# 5. painter's pole, and a bird on the node
limb("M1004 132l-6 24", "#2b3a55"); limb("M1010 132l6 24", "#2b3a55"); shoe(996, 157, -1); shoe(1018, 157)
torso("M998 106q9-4 16 0l-2 27h-12z", "#4bb3e8")
a(f'<path d="M1010 128L1046 20" stroke="{INK}" stroke-width="4.4" stroke-linecap="round"/><path d="M1010 128L1046 20" stroke="#e8e2d0" stroke-width="2.6" stroke-linecap="round"/>')
limb("M1001 111l14 4", "#4bb3e8", 6); hand(1017, 116, SKIN[1])
limb("M1011 110l10-8", "#4bb3e8", 6); hand(1023, 101, SKIN[1])
head(1006, 95, SKIN[1], "#2a1a10", look=1, mood="o")
motion("M1036 26q5-6 10-3M1054 22q3-4 8-1")
node(1047, 18, 1)
a(f'<g transform="translate(1046 0)"><path d="M-8 6q2-8 10-7q6 0 8 6l6 1l-6 3q-4 6-12 4q-6-1-6-7z" fill="#e8a33d" stroke="{INK}" stroke-width="1.2"/><circle cx="2" cy="2" r="1" fill="{INK}"/><path d="M-4 5q4-4 8 0" fill="none" stroke="{INK}" stroke-width="1"/></g>')

# 6. throw line over a branch, third try
tree(1262, G, 100, 120)
limb("M1172 132l-6 24", "#2b3a55"); limb("M1178 132l6 24", "#2b3a55"); shoe(1164, 157, -1); shoe(1186, 157)
torso("M1166 106q9-4 16 0l-2 27h-12z", "#a3d65c")
limb("M1179 110l8-16l2-8", "#a3d65c", 6); hand(1189, 84, SKIN[0])
limb("M1169 112l-8 10", "#a3d65c", 6); hand(1160, 123, SKIN[0])
head(1174, 95, SKIN[0], "#d9a441", look=1, mood="grit")
a('<path d="M1190 82Q1222 -6 1276 80" fill="none" stroke="#ffd166" stroke-width="1.8" stroke-dasharray="4 4"/>')
a(f'<circle cx="1276" cy="82" r="3.4" fill="#ffd166" stroke="{INK}" stroke-width="1"/>')
node(1214, 148, 1, -70)
a(f'<text x="1132" y="78" font-family="-apple-system,Segoe UI,Arial,sans-serif" font-weight="800" font-size="12" fill="#ffd166" stroke="{INK}" stroke-width="2.4" paint-order="stroke">try #3</text>')

# the mesh linking every node, packets running along it
a('<g fill="none" stroke="#3fd6e0" stroke-width="1.4" stroke-dasharray="2 7" stroke-opacity=".6" class="mlinks">'
  '<path d="M142 40Q300-6 452 6"/><path d="M452 6Q560 40 666 62"/><path d="M666 62Q760 70 852 128"/><path d="M852 128Q940 30 1047 8"/><path d="M1047 8Q1150 60 1214 140"/></g>')
a('</svg>')
open('cartoon.svg', 'w').write('\n'.join(x for x in OUT if x))
print(len('\n'.join(OUT)), 'bytes')
