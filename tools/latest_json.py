#!/usr/bin/env python3
"""Describe a firmware update image for the Hoptics pages' "Check for updates" (MIT licence).

    latest_json.py <image.update.bin> <version> <out.json> [build]

Writes {"version", "build", "built", "file", "size", "sha256", "app"}: build is the stamp from tools/build_stamp.sh
(the time of the last change to the firmware's sources), which the node reports too: a higher version, or the same
version with a higher build, is an update; the same version and build is the same firmware even if it was rebuilt. sha256 is the whole file's (checked by the page before
it sends the file on), app is the SHA-256 the ESP32's image tool appends to the image, which the running node reports
for itself (esp_partition_get_sha256): the same value means the node already runs this build. The appended hash is
checked here, so a build without one (which the page could never match) fails the build instead.
"""
import hashlib, json, os, re, sys, time

if len(sys.argv) not in (4, 5):
    sys.exit("usage: latest_json.py <image.update.bin> <version> <out.json> [build]")
img, ver, out = sys.argv[1], sys.argv[2], sys.argv[3]
build = sys.argv[4] if len(sys.argv) == 5 else "0"
if not re.fullmatch(r"[0-9]{1,11}", build):
    sys.exit(f"bad build {build!r}")
data = open(img, "rb").read()
if len(data) < 64 or data[0] != 0xE9:
    sys.exit(f"{img}: not an ESP32 app image")
if data[23] != 1:  # esp_image_header_t.hash_appended
    sys.exit(f"{img}: no SHA-256 appended to the image")
if hashlib.sha256(data[:-32]).digest() != data[-32:]:
    sys.exit(f"{img}: the appended SHA-256 doesn't match the image")
if not re.fullmatch(r"[0-9A-Za-z.+-]{1,32}", ver):
    sys.exit(f"bad version {ver!r}")
name = os.path.basename(img)
if not re.fullmatch(r"[A-Za-z0-9._-]+\.update\.bin", name):
    sys.exit(f"bad file name {name!r}")
info = {
    "version": ver,
    "build": int(build),
    "built": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
    "file": name,
    "size": len(data),
    "sha256": hashlib.sha256(data).hexdigest(),
    "app": data[-32:].hex(),
}
with open(out, "w") as f:
    json.dump(info, f, separators=(",", ":"))
print(out, info)
