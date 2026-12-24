#!/usr/bin/env python3
"""A recording made with RECORD=1 (console.sh), played again.
replay.py LOG > pad.txt    the pad script that repeats it (a build with STATE=1 and the same STAGE plays it)
replay.py LOG REPLAY       do two logs agree? Compares everything but the times, frame by frame
Each line of the log shows what the frame before read, so the first line has no input yet."""
import re, sys


def frames(name):
    text = open(name, errors="replace").read().splitlines()
    return [l.split(" | ") for l in text if re.match(r"\d+ \d+ \d+ -?\d+ [0-9a-f]{8} \| ", l) and l.count(" | ") >= 3]


a = frames(sys.argv[1])
if len(sys.argv) == 2:
    last, n = None, 0
    for pad in [f[3] for f in a[1:]] + [None]:
        if pad != last:
            if last:
                print(n, last)
            last, n = pad, 0
        n += 1
else:
    b = frames(sys.argv[2])
    n = min(len(a), len(b))
    print(len(a), "and", len(b), "frames")
    bad = next((i for i in range(n) if a[i][:4] != b[i][:4]), None)
    if bad is None:
        print("equal in all", n)
    else:
        print("first difference in line", bad + 1, *a[bad][:4], "", *b[bad][:4], sep="\n  ")
        sys.exit(1)
