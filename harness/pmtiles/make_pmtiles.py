#!/usr/bin/env python3
"""Builds the PMTiles archives the reader's tests run against, so none are kept in the repo.

    pip install pmtiles
    python3 make_pmtiles.py                 # test.pmtiles and big.pmtiles, here
    python3 make_pmtiles.py --from ../build/tiles --out sacramento.pmtiles

Without --from it makes two synthetic archives:
  test.pmtiles  zoom 0-3, one directory, every tile unique
  big.pmtiles   zoom 0-8, leaf directories and repeated tiles the writer folds into runs
Both matter: a small archive never exercises the leaf-directory path, and unique tiles never exercise
run-length entries.
"""
import argparse
import os
import sys

try:
    from pmtiles.writer import Writer
    from pmtiles.tile import Compression, TileType, zxy_to_tileid
except ImportError:
    sys.exit("needs the reference writer: pip install pmtiles")

# the smallest valid PNG, so the archives stay small; the reader only cares where the bytes are
PNG = bytes.fromhex(
    "89504e470d0a1a0a0000000d49484452000000010000000108060000001f15c489"
    "0000000a49444154789c6300010000050001" "0d0a2db40000000049454e44ae426082"
)


def world(path, maxz, shared):
    """A whole-world archive up to maxz. With `shared`, many tiles are identical so the writer dedups them."""
    with open(path, "wb") as fh:
        w = Writer(fh)
        for z in range(maxz + 1):
            for x in range(2 ** z):
                for y in range(2 ** z):
                    if shared and (x // 3 + y // 3) % 2 == 0:
                        data = PNG + b"OCEAN"
                    elif shared:
                        data = PNG + bytes([z]) + x.to_bytes(2, "big") + y.to_bytes(2, "big")
                    else:
                        data = PNG + bytes([z, x, y])
                    w.write_tile(zxy_to_tileid(z, x, y), data)
        w.finalize(
            {
                "tile_type": TileType.PNG,
                "tile_compression": Compression.NONE,
                "min_zoom": 0,
                "max_zoom": maxz,
                "min_lon_e7": -1800000000,
                "min_lat_e7": -850000000,
                "max_lon_e7": 1800000000,
                "max_lat_e7": 850000000,
                "center_zoom": 0,
                "center_lon_e7": 0,
                "center_lat_e7": 0,
            },
            {"name": os.path.basename(path)},
        )
    print(f"{path}: {os.path.getsize(path)} bytes")


def fromTree(src, out):
    """Packs an existing z/x/y PNG folder, e.g. the harness's own test tiles."""
    tiles = []
    for z in os.listdir(src):
        if not z.isdigit():
            continue
        for x in os.listdir(f"{src}/{z}"):
            for y in os.listdir(f"{src}/{z}/{x}"):
                if y.endswith(".png"):
                    tiles.append((int(z), int(x), int(y[:-4])))
    if not tiles:
        sys.exit(f"no z/x/y tiles under {src}")
    tiles.sort(key=lambda t: zxy_to_tileid(*t))
    zs = [t[0] for t in tiles]
    with open(out, "wb") as fh:
        w = Writer(fh)
        for z, x, y in tiles:
            with open(f"{src}/{z}/{x}/{y}.png", "rb") as t:
                w.write_tile(zxy_to_tileid(z, x, y), t.read())
        w.finalize(
            {
                "tile_type": TileType.PNG,
                "tile_compression": Compression.NONE,
                "min_zoom": min(zs),
                "max_zoom": max(zs),
                "min_lon_e7": -1216000000,
                "min_lat_e7": 384000000,
                "max_lon_e7": -1212000000,
                "max_lat_e7": 387000000,
                "center_zoom": min(zs),
                "center_lon_e7": -1214000000,
                "center_lat_e7": 385000000,
            },
            {"name": os.path.basename(out)},
        )
    print(f"{out}: {len(tiles)} tiles, zoom {min(zs)}-{max(zs)}, {os.path.getsize(out)} bytes")


if __name__ == "__main__":
    ap = argparse.ArgumentParser()
    ap.add_argument("--from", dest="src", help="a z/x/y folder of PNG tiles to pack")
    ap.add_argument("--out", default="sacramento.pmtiles")
    a = ap.parse_args()
    if a.src:
        fromTree(a.src, a.out)
    else:
        world("test.pmtiles", 3, shared=False)
        world("big.pmtiles", 8, shared=True)
