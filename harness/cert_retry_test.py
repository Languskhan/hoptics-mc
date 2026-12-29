"""tools/cert_retry.py: the patched download tries again, keeps nothing partial, and downloads once."""
import os, sys, tempfile, time, types
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent / "tools"))
import cert_retry

# the parts of the observer firmware's script that the patch touches
SRC = '''
def download_cacert_file(source):
    if source == "mozilla":
        response = requests.get("m")
    elif source == "adafruit":
        response = requests.get("a")
    elif source == "adafruit-full":
        response = requests.get("f")
    if response.status_code == 200:
        os.makedirs(certs_dir, exist_ok=True)
        with open(os.path.join(certs_dir, "cacert.pem"), "w", encoding="utf-8") as f:
            f.write(response.text)
'''
PEM = "-----BEGIN CERTIFICATE-----\nx\n-----END CERTIFICATE-----\n"


class Down(Exception):
    pass


def run(answers):
    asked, waits = [], []

    def get(url, timeout):
        asked.append(url)
        a = answers[min(len(asked), len(answers)) - 1]
        if a is Down:
            raise Down()
        return types.SimpleNamespace(status_code=a[0], text=a[1], headers=a[2] if len(a) > 2 else {})

    g = {"os": os, "certs_dir": Path(tempfile.mkdtemp()) / "ssl_certs", "critical": lambda m: None,
         "requests": types.SimpleNamespace(get=get, RequestException=Down), "InputError": type("InputError", (RuntimeError,), {})}
    exec(cert_retry.patch(SRC), g)
    real, time.sleep = time.sleep, waits.append
    ok = True
    try:
        g["download_cacert_file"]("adafruit-full")
        g["download_cacert_file"]("adafruit-full")  # the second PlatformIO run of the same job
    except g["InputError"]:
        ok = False
    finally:
        time.sleep = real
    f = g["certs_dir"] / "cacert.pem"
    return ok, asked, waits, f.read_text() if f.exists() else None


assert run([(200, PEM)]) == (True, ["f"], [], PEM)  # one download for both runs
assert run([(429, "busy"), Down, (200, PEM)]) == (True, ["f"] * 3, [5, 10], PEM)
assert run([(503, "", {"Retry-After": "30"}), (200, PEM)])[2] == [30]
assert run([(429, "", {"Retry-After": "99999"}), (200, PEM)])[2] == [120]
assert run([(200, PEM[:40]), (200, "<html>"), (200, PEM)]) == (True, ["f"] * 3, [5, 10], PEM)  # cut off, or a web page
ok, asked, waits, kept = run([(404, "no")])
assert not ok and len(asked) == 7 and waits == [5, 10, 20, 40, 60, 60] and kept is None
for changed in ("", SRC.replace('requests.get("m")', "None"), SRC + SRC):
    try:
        cert_retry.patch(changed)
    except SystemExit:
        continue
    raise AssertionError("a changed script must be refused")
print("cert_retry_test: passed")
