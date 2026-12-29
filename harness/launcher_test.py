#!/usr/bin/env python3
"""tools/make_launcher.py: only the data partition's name and the table's MD5 change; odd images are refused."""
import hashlib, os, struct, sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "tools"))
from make_launcher import make


def entry(kind, sub, off, size, label):
    return struct.pack("<HBBII", 0x50AA, kind, sub, off, size) + label.ljust(16, b"\0") + b"\0" * 4


def image(data_off=0xC90000, label=b"spiffs", md5=True, extra=b""):
    table = (entry(1, 2, 0x9000, 0x5000, b"nvs") + entry(0, 0x10, 0x10000, 0x640000, b"app0")
             + entry(1, 0x82, data_off, 0x360000, label) + extra)
    end = b"\xeb\xeb" + b"\xff" * 14 + hashlib.md5(table).digest() if md5 else b""
    img = bytearray(b"\xff" * 0x20000)
    img[0] = 0xE9
    img[0x8000 : 0x8000 + len(table + end)] = table + end
    return bytes(img)


def refused(img, why):
    try:
        make(img)
    except ValueError as e:
        assert why in str(e), e
        return
    raise AssertionError("accepted: " + why)


src = image()
out = make(src)
assert len(out) == len(src)
assert out[0x8040:0x8060] == entry(1, 0x82, 0xC90000, 0x360000, b"hoptics_mc")
assert out[0x8070:0x8080] == hashlib.md5(out[0x8000:0x8060]).digest()
changed = [i for i in range(len(src)) if src[i] != out[i]]
assert all(0x804C <= i < 0x805C or 0x8070 <= i < 0x8080 for i in changed), "something else changed"
refused(image(data_off=0x18000), "holds data")  # an update would erase the owner's settings
refused(image(label=b"other"), "unexpected")
refused(image(md5=False), "no MD5")
refused(image(extra=entry(1, 0x82, 0xFF0000, 0x1000, b"spiffs")), "2 data partitions")
refused(b"\xe9" * 100, "not a full")
refused(b"\0" * 0x20000, "not a full")
refused(out, "unexpected")  # twice
print("make_launcher: ok")
