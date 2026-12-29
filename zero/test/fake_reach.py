#!/usr/bin/env python3
"""Stands in for dist/reach.py in screenshots: a made-up server that knows the repeaters of mock_companion.py --reach. MIT licence."""
import sys, time
time.sleep(0.8)
RPT = {"1AC4": ("Oak Ridge", 38.742, -121.135), "4F02": ("Quarry Hill", 38.655, -121.290), "9B7E": ("Water Tower 3", 38.812, -121.301),
       "D315": ("Lookout", 38.905, -121.062), "60AA": ("South Fork", 38.560, -121.010), "E831": ("Levee Road", 38.571, -121.478), "77F0": ("Far Peak", 39.050, -121.420)}
if sys.argv[2] == "packet":
    print("P\t5\t1")
    for k, n, la, lo, snr, path in (("A0" * 6, "Backyard Obs", 38.690, -121.245, "7.5", ""), ("B1" * 6, "Library Obs", 38.600, -121.380, "-3.2", "4F02"),
                                    ("C2" * 6, "Valley Obs", 38.480, -121.520, "2.0", "4F02,E831"), ("D3" * 6, "North Obs", 39.120, -121.560, "-9.8", "1AC4,9B7E,77F0")):
        print(f"R\t{k}\t{n}\tSMF\t{la:.5f}\t{lo:.5f}\t{snr}\t{path}")
    for c, (n, la, lo) in RPT.items():
        print(f"H\t{c}\t{0 if c == '60AA' else 1}\t{2 if c == '60AA' else 1}\t{n}\t{la:.5f}\t{lo:.5f}\t{c}00000000")
elif sys.argv[2] == "links":
    print("D\t3")
    for c, they, we in (("1AC4", 412, 388), ("4F02", 297, 310), ("9B7E", 14, 61), ("D315", 3, 0)):
        print(f"L\t{RPT[c][0]}\t{c}00000000\t{RPT[c][1]:.5f}\t{RPT[c][2]:.5f}\t{they}\t{we}\t0")
