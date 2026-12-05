# alerts.py with the network replaced by canned (and hostile) replies
import importlib.util, io, sys, contextlib, time
spec = importlib.util.spec_from_file_location("alerts", sys.argv[1]); a = importlib.util.module_from_spec(spec); spec.loader.exec_module(a)
NWS = {"features": [
  {"properties": {"id": "urn:1", "status": "Actual", "messageType": "Alert", "severity": "Severe", "event": "Wind Advisory",
                  "ends": "2026-12-05T18:00:00-08:00", "areaDesc": "Sacramento Valley; Foothills"}},
  {"properties": {"id": "urn:2", "status": "Test", "messageType": "Alert", "severity": "Extreme", "event": "TEST"}},
  {"properties": {"id": "urn:3", "status": "Actual", "messageType": "Alert", "severity": "Minor", "event": "Frost"}},
  {"properties": {"id": "urn:4\tX\nALERT\tfake", "status": "Actual", "messageType": "Update", "severity": "Moderate", "event": "Flood\nWatch\t" + "x" * 500}},
  {"properties": None}, {}]}
USGS = {"features": [
  {"id": "eq1", "geometry": {"coordinates": [-121.2, 38.7, 5]}, "properties": {"mag": 3.1, "place": "5 km N of Folsom", "time": time.time() * 1000}},
  {"id": "eq2", "geometry": {"coordinates": [-118.2, 34.0, 5]}, "properties": {"mag": 4.5, "place": "Los Angeles", "time": 0}},
  {"id": "eq3", "geometry": {"coordinates": "junk"}, "properties": {"mag": "x"}}]}
a.get = lambda url: NWS if "weather.gov" in url else USGS
out = io.StringIO()
with contextlib.redirect_stdout(out):
    sys.argv = ["alerts.py", "--lat", "38.66", "--lon", "-121.20"]; a.main()
lines = out.getvalue().splitlines()
print("\n".join(lines))
ids = [l.split("\t")[1] for l in lines if l.startswith("ALERT\t")]
assert ids == ["urn:1", "urn:4 X ALERT fake", "eq1"], ids
assert all(len(l.split("\t")) == 3 and len(l.split("\t")[2]) <= 130 for l in lines if l.startswith("ALERT")), lines
print("alerts.py tests: ok")
