#!/usr/bin/env python3
# Hoptics Zero #alerts helper: active weather alerts (US National Weather Service) for a point, and recent
# earthquakes (USGS) within a radius. Prints one line per alert: ALERT<TAB>id<TAB>text (text short enough for the
# mesh). Hoptics Zero decides what gets posted, how often, and never posts the same id twice. Python standard
# library only; HTTPS with certificate checks; every reply size-capped and treated as untrusted. MIT licence.
import argparse, json, math, re, ssl, sys, time, urllib.request
from datetime import datetime

UA = "HopticsZero/0.7 alerts (MeshCore handheld; https://github.com/Languskhan/hoptics-mc)"
MAX = 2 * 1024 * 1024


def get(url):
    req = urllib.request.Request(url, headers={"User-Agent": UA, "Accept": "application/geo+json, application/json"})
    with urllib.request.urlopen(req, timeout=20, context=ssl.create_default_context()) as r:
        data = r.read(MAX + 1)
    if len(data) > MAX:
        raise ValueError("reply too big")
    return json.loads(data)


def clean(s, n):
    s = " ".join(str(s or "").split())
    s = "".join(c for c in s if c.isprintable())
    return s[:n]


def zone(lat, lon):
    """the forecast zone the point is in, by name; "" when it can't be had"""
    try:
        z = str(get(f"https://api.weather.gov/points/{lat:.4f},{lon:.4f}")["properties"]["forecastZone"])
        z = re.fullmatch(r"https://api\.weather\.gov/zones/forecast/([A-Z]{3}[0-9]{3})", z)
        return clean(get(f"https://api.weather.gov/zones/forecast/{z[1]}")["properties"]["name"], 60) if z else ""
    except Exception:
        return ""


def weather(lat, lon):
    d = get(f"https://api.weather.gov/alerts/active?point={lat:.4f},{lon:.4f}")
    out, here = [], None
    for f in (d.get("features") or [])[:50]:
        p = f.get("properties") or {}
        if p.get("status") != "Actual" or p.get("messageType") not in ("Alert", "Update"):
            continue
        if p.get("severity") not in ("Extreme", "Severe", "Moderate"):
            continue
        ends = p.get("ends") or p.get("expires") or ""
        until = ""
        try:
            until = " until " + datetime.fromisoformat(ends).strftime("%a %H:%M")
        except ValueError:
            pass
        # an alert lists every area it covers, often far away ones first: name the one this point is in
        if here is None:
            here = zone(lat, lon)
        areas = [a.strip() for a in str(p.get("areaDesc") or "").split(";") if a.strip()]
        area = here or (clean(areas[0], 60) + (f" and {len(areas) - 1} more" if len(areas) > 1 else "") if areas else "")
        text = clean(f"WX {p.get('event', 'Alert')}{until}" + (f" - {area}" if area else ""), 130)
        # NWS gives every update of an alert a new id: it's the same alert until its kind or its end changes
        out.append((clean(f"wx {clean(ends, 40)} {p.get('event', '')}", 200), text))
    return out


def quakes(lat, lon, km):
    d = get("https://earthquake.usgs.gov/earthquakes/feed/v1.0/summary/2.5_hour.geojson")
    out = []
    for f in (d.get("features") or [])[:200]:
        try:
            qlon, qlat = float(f["geometry"]["coordinates"][0]), float(f["geometry"]["coordinates"][1])
            mag = float(f["properties"]["mag"])
        except (KeyError, TypeError, ValueError, IndexError):
            continue
        r = math.radians
        a = math.sin(r(qlat - lat) / 2) ** 2 + math.cos(r(lat)) * math.cos(r(qlat)) * math.sin(r(qlon - lon) / 2) ** 2
        dist = 6371 * 2 * math.asin(min(1.0, math.sqrt(a)))
        if dist > km:
            continue
        t = time.strftime("%H:%M", time.localtime(float(f["properties"].get("time", 0)) / 1000))
        text = clean(f"EQ M{mag:.1f} {f['properties'].get('place', '')} at {t} ({dist:.0f} km away)", 130)
        out.append((clean(f.get("id", ""), 200), text))
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--lat", type=float, required=True)
    ap.add_argument("--lon", type=float, required=True)
    ap.add_argument("--quake-km", type=int, default=150)
    ap.add_argument("--no-weather", action="store_true")
    ap.add_argument("--no-quakes", action="store_true")
    ap.add_argument("--test", action="store_true", help="one test alert, nothing fetched (to check the bot can post)")
    a = ap.parse_args()
    if a.test:
        print(f"ALERT\ttest-{int(time.time())}\tHoptics #alerts test: the bot can post here. Real alerts are NWS and USGS.")
        return
    if not (-90 <= a.lat <= 90 and -180 <= a.lon <= 180 and 1 <= a.quake_km <= 1000):
        sys.exit("bad position")
    found = []
    for on, fn in ((not a.no_weather, lambda: weather(a.lat, a.lon)), (not a.no_quakes, lambda: quakes(a.lat, a.lon, a.quake_km))):
        if not on:
            continue
        try:
            found += fn()
        except Exception as e:  # one source down: the other still reports
            print(f"source failed: {clean(e, 100)}")
    for i, t in found:
        if i and t:
            print(f"ALERT\t{i}\t{t}")


if __name__ == "__main__":
    main()
