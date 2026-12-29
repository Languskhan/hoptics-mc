#!/usr/bin/env python3
"""reach.py against a pretend CoreScope server: good answers, hostile ones, and requests it must refuse. MIT licence."""
import contextlib, io, json, os, random, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "dist"))
import reach

K, K2, H = "ab" * 32, "cd" * 32, "0123456789abcdef"
REPLIES = {
    "/api/packets": {"packets": [{"hash": H, "route_type": 1, "payload_type": 4, "decoded_json": json.dumps({"pubKey": K, "name": "Roof\tTop\n", "lat": 38.7, "lon": -121.2})}]},
    "/api/traces/" + H: {"traces": [
        {"observer": K2 + "@g1@SMF", "observer_name": "Ridge\u202e Obs", "snr": 5.25, "path_json": '["a1b2","C3D4"]'},
        {"observer": K2, "observer_name": "x", "snr": "NaN", "path_json": None},
        {"observer": "short", "path_json": "[]"}, {"observer": K, "path_json": '["zz"]'}, {"observer": K, "path_json": "[" * 5000}, 7, None]},
    "/api/observers": {"observers": [{"id": K2, "iata": "smf", "lat": 38.5, "lon": -121.4}, {"id": 5}, "x"]},
    "/api/resolve-hops": {"resolved": {"A1B2": {"confidence": "unique_prefix", "candidates": [{"name": "Oak Hill", "pubkey": "a1b2" + "0" * 60, "lat": 38.6, "lon": -121.3}]},
                                       "C3D4": {"candidates": [{"name": "One", "lat": 0, "lon": 0}, {"name": "Two", "lat": 999, "lon": "x"}]}, "EEEE": {"candidates": [{}]}, "bad": 3}},
    f"/api/nodes/{K}/reach": {"links": [{"name": "Oak Hill", "pubkey": "a1b2" + "0" * 60, "lat": 38.6, "lon": -121.3, "we_hear": 12, "they_hear": 90},
                                        {"name": None, "pubkey": None, "we_hear": -4, "they_hear": True}, {"name": "Ridge Obs", "pubkey": K2, "we_hear": 10 ** 12, "they_hear": 1}]},
}
fails = 0


def run(argv, replies=REPLIES):
    class S(reach.Server):
        def get(self, path, **q):
            r = replies(path) if callable(replies) else replies.get(path)
            if isinstance(r, Exception):
                raise r
            return r
    o = io.StringIO()
    with contextlib.redirect_stdout(o):
        rc = reach.main(argv, S)
    return rc, o.getvalue().splitlines()


def check(name, ok, got=""):
    global fails
    if not ok:
        fails += 1
        print("FAIL", name, got)


rc, o = run(["scope.example.org", "packet", H])
check("packet", rc == 0 and o[0] == "P\t4\t1" and o[1] == "O\tRoof Top\t38.70000\t-121.20000", o)
check("reports", [l for l in o if l[0] == "R"] == ["R\tCDCDCDCDCDCD\tRidge Obs\tSMF\t38.50000\t-121.40000\t5.25\tA1B2,C3D4", "R\tCDCDCDCDCDCD\tx\tSMF\t38.50000\t-121.40000\t\t"], o)
check("places", "H\tA1B2\t1\t1\tOak Hill\t38.60000\t-121.30000\tA1B200000000" in o and "H\tC3D4\t0\t2\tOne\t\t\t" in o and not any("EEEE" in l for l in o), o)
rc, o = run(["scope.example.org", "links", K])
check("links", rc == 0 and o[0] == "D\t3" and o[1] == "L\tOak Hill\tA1B200000000\t38.60000\t-121.30000\t90\t12\t0" and "L\tRidge Obs\tCDCDCDCDCDCD\t\t\t1\t0\t1" in o, o)
rc, o = run(["scope.example.org", "adverts", K])
check("adverts", rc == 0 and o == ["A\t" + H], o)
rc, o = run(["scope.example.org", "packet", "f" * 16])
check("unknown packet", rc == 1 and o == ["E\tThis server hasn't seen that packet."], o)
rc, o = run(["scope.example.org", "links", K], lambda p: reach.Bad("The server is busy. Try again shortly."))
check("busy", rc == 1 and o == ["E\tThe server is busy. Try again shortly."], o)
for bad in (["localhost", "packet", H], ["a.b/../x", "packet", H], ["a.b:80", "packet", H], ["a@b.c", "packet", H], ["A.B", "packet", H], ["a.b", "packet", "zz"],
            ["a.b", "links", K + "/x"], ["a.b", "rm", H], ["a.b", "packet"], []):
    rc, o = run(bad)
    check(f"refused {bad}", rc == 2 and o == ["E\tBad request."], o)
# anything a server can say: never a traceback, never a field that isn't what it should be
rng = random.Random(5)
JUNK = [None, True, -1, 10 ** 30, 1.5, "", "x" * 9000, "\t\n\x00", [], {}, [[]], {"a": []}, "[1,2]", "[]", K, H, float("nan"), "\ud800"]


def junk(d=0):
    r = rng.random()
    if d > 3 or r < .4:
        return rng.choice(JUNK)
    if r < .6:
        return [junk(d + 1) for _ in range(rng.randrange(5))]
    return {rng.choice(["packets", "traces", "observers", "resolved", "links", "hash", "observer", "id", "path_json", "candidates", "A1B2", "lat", "lon", "name", "snr", "payload_type", "decoded_json", "pubkey", "we_hear"]): junk(d + 1) for _ in range(rng.randrange(8))}


def spoil(v, p):
    if rng.random() < p:
        return junk()
    if isinstance(v, dict):
        return {k: spoil(x, p) for k, x in v.items()}
    return [spoil(x, p) for x in v] if isinstance(v, list) else v


for i in range(3000):
    what, arg = rng.choice([("packet", H), ("links", K), ("adverts", K)])
    rc, o = run(["scope.example.org", what, arg], lambda p: spoil(REPLIES.get(p), .12))
    for l in o:
        try:
            l.encode()
        except UnicodeEncodeError:
            check("text that can't be printed", False, ascii(l))
        check("a line's shape", l[:2] in ("P\t", "O\t", "R\t", "H\t", "D\t", "L\t", "A\t", "E\t") and l.count("\t") == {"P": 2, "O": 3, "R": 7, "H": 7, "D": 1, "L": 7, "A": 1, "E": 1}[l[0]], ascii(l)[:200])
print("reach_py_test:", "ok" if not fails else f"{fails} failed")
sys.exit(1 if fails else 0)
