#!/usr/bin/env python3
# Hoptics Zero's Reach helper: asks a CoreScope server where a packet went and prints the answer, one tab-separated
# line at a time, for zero_reach.cpp. The same questions and checks as Hoptics Scope's hoptics_scope_reach.py.
#   reach.py HOST packet HASH     every observer's report of one packet, and what its path codes could be
#   reach.py HOST links KEY       who hears a node, and whom it hears, over the last days
#   reach.py HOST adverts KEY     the node's newest adverts
# Read-only. HTTPS with certificate checks, no redirects, every reply size-capped and every field checked: a server's
# answer is untrusted. The server sees this Zero's internet address and what was looked up. Standard library only.
# MIT licence.
import json, re, ssl, sys, urllib.error, urllib.parse, urllib.request

UA = "HopticsZero/1.0 reach (MeshCore handheld; https://github.com/Languskhan/hoptics-mc)"
CAP = 1024 * 1024
HOST = re.compile(r"[a-z0-9]([a-z0-9-]{0,62}[a-z0-9])?(\.[a-z0-9]([a-z0-9-]{0,62}[a-z0-9])?)+")
HASH, KEY = re.compile(r"[0-9a-f]{16}"), re.compile(r"[0-9a-f]{64}")
HOP = re.compile(r"(?:[0-9A-F]{2}){1,3}")
REGION = re.compile(r"[A-Za-z0-9.?]{1,12}")
MAX_REPORTS, MAX_HOPS, MAX_PLACES = 300, 160, 4


class Bad(Exception):
    pass


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, *a, **k):
        return None  # a redirect is an error here: never followed anywhere


class Server:
    def __init__(self, host):
        ctx = ssl.create_default_context()
        ctx.minimum_version = ssl.TLSVersion.TLSv1_2
        self.base = "https://" + host
        self.opener = urllib.request.build_opener(NoRedirect, urllib.request.HTTPSHandler(context=ctx))

    def get(self, path, **q):
        url = self.base + path + ("?" + urllib.parse.urlencode(q) if q else "")
        try:
            with self.opener.open(urllib.request.Request(url, headers={"User-Agent": UA, "Accept": "application/json"}), timeout=20) as r:
                body = r.read(CAP + 1)
        except urllib.error.HTTPError as e:
            e.close()
            if e.code == 404:
                return None
            raise Bad("The server is busy. Try again shortly." if e.code in (429, 503) else f"The server answered with an error ({e.code}).") from None
        except OSError as e:
            r = getattr(e, "reason", None)
            r = r if isinstance(r, Exception) else e
            raise Bad("The server's certificate didn't check out." if isinstance(r, ssl.SSLCertVerificationError)
                      else "The server took too long." if isinstance(r, TimeoutError) else "Can't reach the server. Is Wi-Fi on?") from None
        if len(body) > CAP:
            raise Bad("The server's reply was too large.")
        try:
            return json.loads(body.decode("utf-8"))
        except (ValueError, RecursionError):
            raise Bad("The server's reply wasn't understood.") from None


def text(s, n):
    s = "".join(c if c.isprintable() else " " for c in str(s if s is not None else "")[: 4 * n])
    return " ".join(s.split())[:n]


def num(v, lo, hi, places=5):
    try:
        v = float(v)
    except (TypeError, ValueError, OverflowError):
        return ""
    return f"{v:.{places}f}" if lo <= v <= hi else ""


def spot(o):
    la, lo = num(o.get("lat"), -85, 85), num(o.get("lon"), -180, 180)
    return (la, lo) if la and lo and (abs(float(la)) >= 0.01 or abs(float(lo)) >= 0.01) else ("", "")


def rows(v, key, n):
    v = v.get(key) if isinstance(v, dict) and key else v
    return [x for x in v[:n] if isinstance(x, dict)] if isinstance(v, list) else []


def loads(v):
    try:
        return json.loads(v) if isinstance(v, str) and len(v) < 8192 else v
    except (ValueError, RecursionError):
        return None


def observer(v):  # some servers add a group and region: "<key>@g3909@SMF"
    v = v.split("@", 1)[0] if isinstance(v, str) else ""
    return v.upper()[:12] if re.fullmatch(r"[0-9A-Fa-f]{12,64}", v) else ""


def route(v):
    if v in (None, "", "null"):
        return []  # heard straight from the sender
    p = loads(v)
    if not isinstance(p, list) or len(p) > 64:
        return None
    p = [str(x).upper() for x in p]
    return p if all(HOP.fullmatch(x) for x in p) else None


def say(*f):
    print("\t".join(str(x) for x in f))


def packet(s, h):
    info = (rows(s.get("/api/packets", hash=h, limit=1), "packets", 1) or [None])[0]
    if not info or str(info.get("hash")).lower() != h:
        raise Bad("This server hasn't seen that packet.")
    rt, ty = info.get("route_type"), info.get("payload_type")
    ty = ty if isinstance(ty, int) and not isinstance(ty, bool) and 0 <= ty <= 15 else -1
    flood = rt in (0, 1) and ty != 9  # only a flood's path lists the repeaters that carried it
    out = []
    for r in rows(s.get("/api/traces/" + h), "traces", MAX_REPORTS):
        o, p = observer(r.get("observer")), route(r.get("path_json"))
        if o and p is not None:
            out.append((o, text(r.get("observer_name"), 31), num(r.get("snr"), -40, 40, 2), p if flood else []))
    where = {}
    if out:
        try:
            for o in rows(s.get("/api/observers"), "observers", 5000):
                k = observer(o.get("id"))
                if k:
                    g = o.get("iata")
                    where[k] = (g.upper() if isinstance(g, str) and REGION.fullmatch(g) else "", *spot(o))
        except Bad:
            pass  # their places are a nicety: the routes still count
    say("P", ty, 1 if flood else 0)
    d = loads(info.get("decoded_json"))
    if ty == 4 and isinstance(d, dict):
        say("O", text(d.get("name"), 31), *spot(d))
    for o, name, snr, p in out:
        say("R", o, name, *where.get(o, ("", "", "")), snr, ",".join(p))
    hops = list(dict.fromkeys(x for r in out for x in r[3]))[:MAX_HOPS]
    for i in range(0, len(hops), 60):
        res = s.get("/api/resolve-hops", hops=",".join(hops[i:i + 60]))
        res = res.get("resolved") if isinstance(res, dict) else None
        for code, v in list(res.items())[:60] if isinstance(res, dict) else ():
            code = str(code).upper()
            if code not in hops or not isinstance(v, dict):
                continue
            c = rows(v, "candidates", 60)
            sure = len(c) == 1 and v.get("confidence") == "unique_prefix"
            for n in c[:MAX_PLACES]:
                k = str(n.get("pubkey") or "")
                say("H", code, 1 if sure else 0, len(c), text(n.get("name"), 31), *spot(n), k[:12].upper() if re.fullmatch(r"[0-9A-Fa-f]{12,64}", k) else "")


def count(v):
    return v if isinstance(v, int) and not isinstance(v, bool) and 0 <= v < 10 ** 9 else 0


def links(s, key):
    for days in (3, 1):  # a busy server may not add up three days in time: one will do
        try:
            r = s.get(f"/api/nodes/{key}/reach", days=days)
            break
        except Bad:
            if days == 1:
                raise
    if r is None:
        raise Bad("This server doesn't know this radio yet. Send a flood advert first.")
    if not isinstance(r, dict) or not isinstance(r.get("links"), list):
        raise Bad("The server's reply wasn't understood.")
    try:
        obs = {observer(o.get("id")) for o in rows(s.get("/api/observers"), "observers", 5000)}
    except Bad:
        obs = set()
    say("D", days)
    for l in sorted(rows(r, "links", 300), key=lambda l: -(count(l.get("we_hear")) + count(l.get("they_hear"))))[:80]:
        k = str(l.get("pubkey") or "")
        k = k[:12].upper() if re.fullmatch(r"[0-9A-Fa-f]{12,64}", k) else ""
        say("L", text(l.get("name"), 31), k, *spot(l), count(l.get("they_hear")), count(l.get("we_hear")), 1 if k and k in obs else 0)


def adverts(s, key):
    for p in rows(s.get("/api/packets", node=key, type=4, limit=25), "packets", 25):
        d, h = loads(p.get("decoded_json")), str(p.get("hash")).lower()
        if isinstance(d, dict) and str(d.get("pubKey")).lower() == key and HASH.fullmatch(h):
            say("A", h)


def main(argv, server=Server):
    if len(argv) != 3 or not HOST.fullmatch(argv[0]) or len(argv[0]) > 120:
        say("E", "Bad request.")
        return 2
    host, what, arg = argv
    try:
        if what == "packet" and HASH.fullmatch(arg):
            packet(server(host), arg)
        elif what == "links" and KEY.fullmatch(arg):
            links(server(host), arg)
        elif what == "adverts" and KEY.fullmatch(arg):
            adverts(server(host), arg)
        else:
            say("E", "Bad request.")
            return 2
    except Bad as e:
        say("E", e)
        return 1
    except Exception as e:  # one odd reply never becomes a traceback on the screen
        say("E", f"Something in the reply wasn't expected ({type(e).__name__}).")
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
