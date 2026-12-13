#!/bin/bash
# tools/sitecheck_reports.py against made-up test reports (built from the PC harness's site.json when it exists, or a
# small built-in one) and files no tester should send: broken JSON, wrong types, NaN, huge, a formula in a text box.
# Run from anywhere.
set -e
cd "$(dirname "$0")/../.."
D=$(mktemp -d)
python3 - "$D" <<'EOF'
import json, os, sys, copy
d = sys.argv[1]
src = "harness/shots/site.json"
if os.path.exists(src):
    check = json.load(open(src))
else:
    check = {"rev": 2, "done": True, "verdict": "cavity", "conf": "medium",
             "noise": {"median": -101, "p95": -98, "n": 288, "quiet": -112},
             "gain": {"has": True, "delta": -6, "counts": True}, "amp": {"has": False},
             "im": {"hit": False}, "scan": {"sweeps": 3, "start": 860.0, "step": 0.25, "strong": -50, "peak": 891.0,
             "dbm": -32, "pts": [-108] * 120 + [-45] * 40 + [-108] * 241, "hist": [-101] * 288}}
def rep(name, board, filt, median, amp=None, setup="roof mast"):
    c = copy.deepcopy(check)
    c["noise"]["median"] = median
    if amp is not None:
        c["amp"] = {"has": True, "off": -116, "on": -87, "over": amp, "kind": "overload" if amp >= 4 else "clean"}
    r = {"format": "hoptics-sitecheck-report", "v": 1, "saved": "2026-12-13T10:00:00Z", "fw": "0.3.1-beta", "board": board,
         "radio": {"freq": 910.525, "bw": 62.5, "sf": 7, "cr": 5, "tx": 22}, "tester": {"setup": setup, "filter": filt,
         "filterModel": "JMT 915" if filt != "none" else ""}, "check": c}
    json.dump(r, open(os.path.join(d, name), "w"))
rep("a.json", "Heltec V4.3", "none", -100, amp=7)
rep("b.json", "Heltec V4.3", "wideband", -109, amp=1)
rep("c.json", "Station G2", "none", -104, setup="=HYPERLINK(\"x\")")
rep("d.json", "Heltec V4 kit", "none", -125)  # reads under physics: flagged
# files that aren't reports
open(os.path.join(d, "broken.json"), "w").write("{not json")
open(os.path.join(d, "wrongtype.json"), "w").write(json.dumps({"format": "hoptics-sitecheck-report", "check": [1, 2]}))
open(os.path.join(d, "other.json"), "w").write(json.dumps({"hello": "world"}))
open(os.path.join(d, "huge.json"), "w").write("[" + "1," * 200000 + "1]")
open(os.path.join(d, "binary.json"), "wb").write(bytes(range(256)) * 4)
open(os.path.join(d, "deep.json"), "w").write("[" * 100000 + "]" * 100000)
# a report with nonsense values in every field: must be read without a crash
bad = {"format": "hoptics-sitecheck-report", "board": 7, "fw": None, "radio": "x", "tester": {"setup": ["a"], "filter": 5},
       "check": {"rev": "2", "noise": {"median": "NaN", "p95": 1e999, "n": -5, "quiet": True}, "gain": [], "amp": {"has": True, "over": 1e300},
                 "im": {"hit": True, "f1": "x"}, "scan": {"pts": "nope", "hist": [None, "a", 1e9, -100], "start": -1, "step": 0}}}
open(os.path.join(d, "nonsense.json"), "w").write(json.dumps(bad).replace("Infinity", "1e999"))
EOF
OUT=$(python3 tools/sitecheck_reports.py "$D" --csv "$D/out.csv")
echo "$OUT"
fail() { echo "FAIL: $1"; exit 1; }
echo "$OUT" | grep -q "^5 reports read, 6 files skipped" || fail "counts"
echo "$OUT" | grep -q "reads more than 3 dB under physics: d.json" || fail "low board flagged"
echo "$OUT" | grep -q "overloaded 1 of 2" || fail "amplifier summary"
echo "$OUT" | grep -q "intermod hits" && fail "an intermod hit with no frequencies was listed"
echo "$OUT" | grep -q 'Heltec V4.3, "roof mast": floor -100 -> -109 dBm with JMT 915' || fail "before/after pair"
grep -q "'=HYPERLINK" "$D/out.csv" || fail "spreadsheet formula not defused"
[ "$(wc -l < "$D/out.csv")" -eq 6 ] || fail "csv rows"
python3 tools/sitecheck_reports.py /nonexistent >/dev/null 2>&1 && fail "missing folder should fail"
echo "site check reports: all passed"
