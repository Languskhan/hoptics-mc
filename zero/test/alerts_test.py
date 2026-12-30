# alerts.py with the network replaced by canned (and hostile) replies
import importlib.util, io, sys, contextlib, time
spec = importlib.util.spec_from_file_location("alerts", sys.argv[1]); a = importlib.util.module_from_spec(spec); spec.loader.exec_module(a)
NWS = {"features": [
  {"properties": {"id": "urn:1", "status": "Actual", "messageType": "Alert", "severity": "Severe", "event": "Wind Advisory",
                  "ends": "2026-12-05T18:00:00-08:00", "areaDesc": "Far Away County; Sacramento Valley; Foothills"}},
  {"properties": {"id": "urn:1b", "status": "Actual", "messageType": "Update", "severity": "Severe", "event": "Wind Advisory",
                  "ends": "2026-12-05T18:00:00-08:00", "areaDesc": "Foothills"}},
  {"properties": {"id": "urn:2", "status": "Test", "messageType": "Alert", "severity": "Extreme", "event": "TEST"}},
  {"properties": {"id": "urn:3", "status": "Actual", "messageType": "Alert", "severity": "Minor", "event": "Frost"}},
  {"properties": {"id": "urn:4\tX\nALERT\tfake", "status": "Actual", "messageType": "Update", "severity": "Moderate", "ends": "x\nALERT\tfake\tfake", "event": "Flood\nWatch\t" + "x" * 500}},
  {"properties": None}, {}]}
USGS = {"features": [
  {"id": "eq1", "geometry": {"coordinates": [-121.2, 38.7, 5]}, "properties": {"mag": 3.1, "place": "5 km N of Folsom", "time": time.time() * 1000}},
  {"id": "eq2", "geometry": {"coordinates": [-118.2, 34.0, 5]}, "properties": {"mag": 4.5, "place": "Los Angeles", "time": 0}},
  {"id": "eq3", "geometry": {"coordinates": "junk"}, "properties": {"mag": "x"}}]}
POINT, ZONE = {"properties": {"forecastZone": "https://api.weather.gov/zones/forecast/CAZ154"}}, {"properties": {"name": "Sacramento\tValley\n"}}
asked = []
def reply(url):
    asked.append(url)
    r = POINT if "/points/" in url else ZONE if "/zones/" in url else NWS if "/alerts/" in url else USGS
    if isinstance(r, Exception):
        raise r
    return r
a.get = reply
out = io.StringIO()
with contextlib.redirect_stdout(out):
    sys.argv = ["alerts.py", "--lat", "38.66", "--lon", "-121.20"]; a.main()
lines = out.getvalue().splitlines()
print("\n".join(lines))
ids = [l.split("\t")[1] for l in lines if l.startswith("ALERT\t")]
assert len(ids) == 4 and ids[0] == ids[1] == "wx 2026-12-05T18:00:00-08:00 Wind Advisory", ids # an update is the same alert
assert ids[2].startswith("wx x ALERT fake fake Flood Watch x") and len(ids[2]) <= 200 and ids[3] == "eq1", ids
assert lines[0].split("\t")[2] == "WX Wind Advisory until Sat 18:00 - Sacramento Valley", lines[0] # where the point is, not the first area
assert sum("/points/" in u or "/zones/" in u for u in asked) == 2, asked # looked up once, not per alert
# the place can't be had, or isn't what it should be: the alert still goes out, and no other address is ever asked
for POINT in (OSError("down"), None, {}, {"properties": {"forecastZone": "https://evil.example/zones/forecast/CAZ154"}},
              {"properties": {"forecastZone": "https://api.weather.gov/zones/forecast/../../x"}}, {"properties": {"forecastZone": 5}}):
    asked.clear()
    w = a.weather(38.66, -121.20)
    assert w[0] == (ids[0], "WX Wind Advisory until Sat 18:00 - Far Away County and 2 more"), w[0]
    assert not any("/zones/" in u for u in asked), asked
assert all(len(l.split("\t")) == 3 and len(l.split("\t")[2]) <= 130 for l in lines if l.startswith("ALERT")), lines
print("alerts.py tests: ok")
