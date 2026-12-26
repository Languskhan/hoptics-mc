#!/usr/bin/env python3
"""Makes the observer firmware's certificate download survive a busy server (MIT licence).

  python tools/cert_retry.py mc

Its scripts/generate_cert_bundle.py asks GitHub for the root certificates once per PlatformIO run, with no second try:
a dozen builds start together, GitHub turns one away, and that build fails with "No such file: ssl_certs/cacert.pem".
This edits the fetched copy so it tries again with growing waits, and downloads only once per checkout. What is
downloaded, and from where, stays the same. A source without that script (stock MeshCore) is left alone; one whose
script has changed fails here, so it gets looked at.
"""
import sys
from pathlib import Path

HELPER = '''
def fetch_retry(url, tries=7):
    """ added by the Hoptics build (tools/cert_retry.py) """
    import time
    for i in range(tries):
        wait = min(60, 5 * 2 ** i)
        try:
            r = requests.get(url, timeout=30)
            whole = r.text.count('-----BEGIN CERTIFICATE-----') if r.status_code == 200 else 0
            if whole and whole == r.text.count('-----END CERTIFICATE-----'):
                return r
            why = 'HTTP %d' % r.status_code if r.status_code != 200 else 'not a whole certificate list'
            after = r.headers.get('Retry-After', '')
            if after.isdigit():
                wait = min(120, max(wait, int(after)))
        except requests.RequestException as e:
            why = type(e).__name__
        critical('Download failed (%s), try %d of %d' % (why, i + 1, tries))
        if i + 1 < tries:
            time.sleep(wait)
    raise InputError('Could not download the root certificates from %s' % url)


def download_cacert_file(source):
    if os.path.isfile(os.path.join(certs_dir, "cacert.pem")): # this checkout has it: written only when whole
        return
'''


def patch(text):
    start = "\ndef download_cacert_file(source):\n"
    if text.count(start) != 1 or text.count("requests.get(") != 3:
        raise SystemExit("cert_retry: generate_cert_bundle.py has changed, check tools/cert_retry.py")
    return text.replace("requests.get(", "fetch_retry(").replace(start, HELPER)


if __name__ == "__main__":
    f = Path(sys.argv[1]) / "scripts" / "generate_cert_bundle.py"
    if f.is_file():
        f.write_text(patch(f.read_text(encoding="utf-8")), encoding="utf-8")
        print("certificate download: tries again when it fails")
    else:
        print("no certificate download in this source")
