#!/usr/bin/env python3
"""Adds up site check test reports ("Save test report" on the node's web page) into one summary.

    python3 tools/sitecheck_reports.py REPORTS_FOLDER [--csv out.csv]

Reads every *.json in the folder (testers' files, e.g. downloaded from the Discord channel), skips anything that isn't
a report, and prints a Markdown summary: per board, how far the noise floor sits above the quiet level the check
expects (does the physics hold on real boards?), the amplifier test, the gain step, the verdicts, which outside
signals turn up, and before/after pairs where a tester fitted a filter. --csv also writes one row per report.

The files come from other people: every field is checked and clipped, sizes are capped, nothing is executed.
MIT licence, see LICENSE.
"""
import csv
import json
import math
import os
import statistics
import sys
from collections import Counter, defaultdict

MAX_FILE = 256 * 1024  # a report is ~10 KB; anything much bigger isn't one
MAX_FILES = 5000

# US services next to 902-928 MHz (FCC rules; see the site check doc), to name what testers' scans find
BANDS = [
    (851.0, 869.0, "land mobile / public safety (851-869)"),
    (869.0, 894.0, "cellular downlink (869-894)"),
    (894.0, 902.0, "900 MHz land mobile / NB PCS (896-902)"),
    (928.0, 929.0, "928-929"),
    (929.0, 932.0, "paging / NB PCS (929-932)"),
    (932.0, 941.0, "900 MHz land mobile / broadband (935-941)"),
    (941.0, 960.0, "941-960"),
]


def num(v, lo, hi):
    """a finite number in [lo, hi], else None (JSON true/false are not numbers here)"""
    if isinstance(v, bool) or not isinstance(v, (int, float)):
        return None
    v = float(v)
    return v if math.isfinite(v) and lo <= v <= hi else None


def text(v, n):
    if not isinstance(v, str):
        return ""
    return "".join(c if c.isprintable() else " " for c in v)[:n]


def nums(v, lo, hi, n):
    """a list of up to n numbers in range; None where a value isn't one"""
    if not isinstance(v, list):
        return []
    return [num(x, lo, hi) for x in v[:n]]


def load(path):
    """one report as a clean dict, or None"""
    try:
        if os.path.getsize(path) > MAX_FILE:
            return None
        with open(path, "rb") as f:
            raw = f.read(MAX_FILE + 1)
        d = json.loads(raw.decode("utf-8"))
    except (OSError, ValueError, UnicodeDecodeError, RecursionError):
        return None
    if not isinstance(d, dict) or d.get("format") != "hoptics-sitecheck-report" or not isinstance(d.get("check"), dict):
        return None
    c = d["check"]
    g = lambda k: c.get(k) if isinstance(c.get(k), dict) else {}
    noise, gain, amp, im, scan = g("noise"), g("gain"), g("amp"), g("im"), g("scan")
    radio = d.get("radio") if isinstance(d.get("radio"), dict) else {}
    tester = d.get("tester") if isinstance(d.get("tester"), dict) else {}
    r = {
        "file": os.path.basename(path)[:80],
        "saved": text(d.get("saved"), 32),
        "fw": text(d.get("fw"), 64),
        "board": text(d.get("board"), 64) or "unknown",
        "rev": num(c.get("rev"), 0, 1000) or 1,
        "freq": num(radio.get("freq"), 100, 3000),
        "bw": num(radio.get("bw"), 1, 2000),
        "tx": num(radio.get("tx"), -20, 40),
        "setup": text(tester.get("setup"), 60),
        "filter": text(tester.get("filter"), 12) or "none",
        "model": text(tester.get("filterModel"), 40),
        "verdict": text(c.get("verdict"), 16) or "needdata",
        "conf": text(c.get("conf"), 8),
        "median": num(noise.get("median"), -150, 20),
        "p95": num(noise.get("p95"), -150, 20),
        "samples": num(noise.get("n"), 0, 100000) or 0,
        "quiet": num(noise.get("quiet"), -150, 20),
        "gainHas": gain.get("has") is True,
        "gainDelta": num(gain.get("delta"), -60, 60),
        "gainCounts": gain.get("counts") is not False,
        "ampHas": amp.get("has") is True,
        "ampOver": num(amp.get("over"), -99, 99),
        "ampKind": text(amp.get("kind"), 10),
        "imHit": im.get("hit") is True,
        "imF1": num(im.get("f1"), 100, 3000),
        "imF2": num(im.get("f2"), 100, 3000),
        "peak": num(scan.get("peak"), 100, 3000),
        "peakDbm": num(scan.get("dbm"), -150, 20),
        "strong": num(scan.get("strong"), -150, 20) or -50,
        "sweeps": num(scan.get("sweeps"), 0, 100000) or 0,
        "start": num(scan.get("start"), 100, 3000),
        "step": num(scan.get("step"), 0.01, 50),
        "pts": nums(scan.get("pts"), -150, 20, 1024),
        "hist": [x for x in nums(scan.get("hist"), -150, 20, 1024) if x not in (None, 0)],
    }
    # the quiet level the check expected: its "quiet" band is that level + 8 dB
    r["expect"] = r["quiet"] - 8 if r["quiet"] is not None else None
    r["offset"] = r["median"] - r["expect"] if r["median"] not in (None, 0) and r["expect"] is not None else None
    return r


def band_of(f):
    for lo, hi, name in BANDS:
        if name and lo <= f < hi:
            return name
    return "%.0f MHz" % f


def stats(v):
    v = [x for x in v if x is not None]
    if not v:
        return "-"
    if len(v) == 1:
        return "%.1f (1)" % v[0]
    q = statistics.quantiles(v, n=4) if len(v) >= 4 else [min(v), statistics.median(v), max(v)]
    return "median %.1f, middle half %.1f to %.1f, range %.1f to %.1f (%d)" % (statistics.median(v), q[0], q[-1], min(v), max(v), len(v))


def strong_signals(r):
    """outside-band points at or over the check's strong level, grouped into named bands"""
    found = set()
    if r["start"] is None or r["step"] is None:
        return found
    for i, y in enumerate(r["pts"]):
        if y is None or y == 0 or y < r["strong"]:
            continue
        f = r["start"] + r["step"] * i
        if not (902.0 <= f <= 928.0):
            found.add(band_of(f))
    return found


def main(argv):
    if len(argv) < 2 or argv[1] in ("-h", "--help"):
        print(__doc__)
        return 2
    folder, out_csv = argv[1], None
    if "--csv" in argv[2:]:
        i = argv.index("--csv")
        out_csv = argv[i + 1] if i + 1 < len(argv) else None
    try:
        names = sorted(n for n in os.listdir(folder) if n.lower().endswith(".json"))[:MAX_FILES]
    except OSError as e:
        print("can't read %s: %s" % (folder, e), file=sys.stderr)
        return 1
    reps, skipped = [], 0
    for n in names:
        r = load(os.path.join(folder, n))
        if r:
            reps.append(r)
        else:
            skipped += 1

    p = print
    p("# Site check test reports\n")
    p("%d reports read, %d files skipped (not reports, too big or broken)." % (len(reps), skipped))
    old = sum(1 for r in reps if r["rev"] < 2)
    if old:
        p("%d come from firmware before the reliability update (no amplifier test, MeshCore's floor): read them apart." % old)
    if not reps:
        return 0
    p("\n## Boards and firmware\n")
    for (b, fw), k in sorted(Counter((r["board"], r["fw"]) for r in reps).items()):
        p("- %s, %s: %d" % (b, fw or "?", k))

    p("\n## Noise floor against the quiet level the check expects\n")
    p("Offset = the day's median minus thermal noise + the board's noise figure (and amplifier gain). Near 0 at a quiet")
    p("site means the physics holds on that board; well below 0 means the board reads low (an RSSI offset to correct).\n")
    by = defaultdict(list)
    for r in reps:
        by[r["board"]].append(r)
    for b, rs in sorted(by.items()):
        p("- **%s**: %s dB" % (b, stats([r["offset"] for r in rs])))
        low = [r for r in rs if r["offset"] is not None and r["offset"] < -3]
        if low:
            p("  - reads more than 3 dB under physics: %s" % ", ".join(r["file"] for r in low))
    swing = [max(r["hist"]) - min(r["hist"]) for r in reps if len(r["hist"]) >= 24]
    if swing:
        p("- How much the floor moves over a day (max - min of the 5-minute values): %s dB" % stats(swing))

    p("\n## Amplifier test (Heltec V4.3 / V4-R8)\n")
    p("dB over what a clean amplifier gives; 4 or more is called overloaded. Clean boards should sit within about +-2.\n")
    for b, rs in sorted(by.items()):
        a = [r["ampOver"] for r in rs if r["ampHas"]]
        if a:
            p("- **%s**: %s; overloaded %d of %d" % (b, stats(a), sum(1 for x in a if x is not None and x >= 4), len(a)))
    if not any(r["ampHas"] for r in reps):
        p("- none yet")

    p("\n## Gain step (boards with no amplifier ahead of the chip)\n")
    g = [(r["board"], r["gainDelta"]) for r in reps if r["gainHas"] and r["gainCounts"]]
    for b in sorted({x for x, _ in g}):
        p("- **%s**: %s dB (saving - boosted)" % (b, stats([d for x, d in g if x == b])))
    if not g:
        p("- none yet")

    p("\n## Verdicts\n")
    for (v, c), k in sorted(Counter((r["verdict"], r["conf"]) for r in reps).items()):
        p("- %s (%s confidence): %d" % (v, c or "?", k))
    p("- with at least one full 24 h watch sweep: %d of %d" % (sum(1 for r in reps if r["sweeps"] >= 1), len(reps)))

    p("\n## Strong signals outside the band (at or over the check's strong level)\n")
    seen = Counter()
    for r in reps:
        seen.update(strong_signals(r))
    for name, k in seen.most_common():
        p("- %s: in %d reports" % (name, k))
    if not seen:
        p("- none")
    ims = [r for r in reps if r["imHit"] and r["imF1"] and r["imF2"]]
    if ims:
        p("- intermod hits: " + "; ".join("%s (%.2f / %.2f MHz)" % (r["file"], r["imF1"], r["imF2"]) for r in ims))

    p("\n## Before and after a filter\n")
    p("Same board and setup text, one report with no filter and one with. The receive answer is the SNR to the same")
    p("repeaters at the same hours (testers note it); the floor is shown here.\n")
    pairs = defaultdict(lambda: {"none": [], "filter": []})
    for r in reps:
        key = (r["board"], r["setup"].strip().lower())
        pairs[key]["none" if r["filter"] == "none" else "filter"].append(r)
    any_pair = False
    for (b, s), d in sorted(pairs.items()):
        if d["none"] and d["filter"]:
            any_pair = True
            a = statistics.median([r["median"] for r in d["none"] if r["median"]] or [0])
            f = statistics.median([r["median"] for r in d["filter"] if r["median"]] or [0])
            models = ", ".join(sorted({r["model"] or r["filter"] for r in d["filter"]}))
            verdicts = "%s -> %s" % ("/".join(sorted({r["verdict"] for r in d["none"]})), "/".join(sorted({r["verdict"] for r in d["filter"]})))
            p("- %s, \"%s\": floor %.0f -> %.0f dBm with %s; verdict %s" % (b, s or "-", a, f, models or "?", verdicts))
    if not any_pair:
        p("- none yet")

    if out_csv:
        cols = ["file", "saved", "board", "fw", "rev", "freq", "bw", "tx", "setup", "filter", "model", "verdict", "conf", "median",
                "p95", "samples", "expect", "offset", "gainDelta", "gainCounts", "ampOver", "ampKind", "imHit", "peak", "peakDbm", "sweeps"]
        with open(out_csv, "w", newline="") as f:
            w = csv.writer(f)
            w.writerow(cols)
            for r in reps:
                # a cell starting with = + - @ is a formula to a spreadsheet: text from testers gets a ' in front
                row = []
                for k in cols:
                    v = r[k]
                    if isinstance(v, str) and v[:1] in ("=", "+", "-", "@", "\t", "\r"):
                        v = "'" + v
                    row.append(v)
                w.writerow(row)
        p("\nOne row per report written to %s" % out_csv)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
