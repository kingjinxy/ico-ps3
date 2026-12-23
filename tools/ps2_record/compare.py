#!/usr/bin/env python3
"""Compares two state logs (record.py, ps3/tests/console.sh with STATE=1), frame by frame from the moment the boy first moves in a room.
usage: compare.py A B [LAYOUT] [LIMIT]    LAYOUT: the screen layout that starts the room (54); LIMIT: distance that counts (1.0)"""
import sys

layout, limit = (sys.argv[3] if len(sys.argv) > 3 else "54"), float(sys.argv[4]) if len(sys.argv) > 4 else 1.0


def read(path):
    rows = [l.split() for l in open(path, errors="replace") if l[0].isdigit() and l.count("|") == 3]
    i = next(i for i, r in enumerate(rows) if r[3] == layout and r[6] != "-")
    return rows[next(j for j in range(i + 1, len(rows)) if rows[j][6:9] != rows[i][6:9]):]  # the PS3's log shows a room one frame sooner


a, b = read(sys.argv[1]), read(sys.argv[2])
n = min(len(a), len(b))
print(f"{n} frames")
for name, i in ("boy", 6), ("girl", 11):
    first, worst = None, (0, 0)
    for k in range(n):
        p, q = a[k][i:i + 3], b[k][i:i + 3]
        d = 0 if p == q else 1e9 if "-" in (p[0], q[0]) else max(abs(float(x) - float(y)) for x, y in zip(p, q))
        worst = max(worst, (d, k))
        if d > limit and first is None:
            first = k
    print(f"{name}: largest distance {worst[0]:.3f} at frame {worst[1]}; first above {limit}: {first}")
    if first is not None:
        for k in range(max(0, first - 2), min(n, first + 3)):
            print("  %d  A %s  B %s" % (k, " ".join(a[k][i:i + 4]), " ".join(b[k][i:i + 4])))
for name, i in ("seed", 4), ("boy's motion", 9), ("girl's motion", 14), ("input", 16):
    e = 21 if name == "input" else i + 1
    print(f"{name}: first difference at frame", next((k for k in range(n) if a[k][i:e] != b[k][i:e]), None))
