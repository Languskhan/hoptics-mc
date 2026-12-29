#!/usr/bin/env python3
"""Make the image for bmorcelli's Launcher (github.com/bmorcelli/Launcher) from a full Hoptics-MC image (MIT licence).

    make_launcher.py <firmware-merged.bin> <out.launcher.bin>

The firmware is the same, byte for byte. Only the name of its data partition changes, from "spiffs" to "hoptics_mc":
Launcher gives every firmware that asks for "spiffs" the same one, and MeshCore and Meshtastic firmwares format it when
they find each other's files there, which loses the node's keys. At start the firmware uses "hoptics_mc" when there is
one (hxhal::fsLabel). The partition must stay empty here: Launcher copies whatever an image holds for it at every
install, so an image with data in it would erase the owner's settings with each update.
"""
import hashlib, struct, sys

TABLE, TABLE_LEN, ENTRY = 0x8000, 0xC00, 32
OLD, NEW = b"spiffs", b"hoptics_mc"


def make(img):
    """The Launcher image for a full image; ValueError if it isn't one this tool understands."""
    img = bytearray(img)
    if len(img) < TABLE + 0x1000 or img[0] != 0xE9:
        raise ValueError("not a full ESP32 image (bootloader, partition table and app)")
    found, end = 0, None
    for at in range(TABLE, TABLE + TABLE_LEN, ENTRY):
        magic, kind, sub, off, size = struct.unpack_from("<HBBII", img, at)
        if magic == 0xEBEB:  # the MD5 of the entries before it
            end = at
            break
        if magic != 0x50AA:
            raise ValueError("no MD5 at the end of the partition table")
        label = bytes(img[at + 12 : at + 28]).rstrip(b"\0")
        if kind == 1 and sub == 0x82:
            if label != OLD:
                raise ValueError(f"unexpected data partition {label!r}")
            if off < len(img):
                raise ValueError("the image holds data for the data partition: an update would erase the owner's")
            img[at + 12 : at + 28] = NEW.ljust(16, b"\0")
            found += 1
    if found != 1 or end is None:
        raise ValueError(f"{found} data partitions, expected 1")
    if bytes(img[end + 16 : end + 32]) == b"\xff" * 16:
        raise ValueError("no MD5 at the end of the partition table")
    img[end + 16 : end + 32] = hashlib.md5(img[TABLE:end]).digest()
    return bytes(img)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit("usage: make_launcher.py <firmware-merged.bin> <out.launcher.bin>")
    try:
        out = make(open(sys.argv[1], "rb").read())
    except ValueError as e:
        sys.exit(f"{sys.argv[1]}: {e}")
    open(sys.argv[2], "wb").write(out)
    print(f"{sys.argv[2]}: {len(out)} bytes, data partition {NEW.decode()}")
