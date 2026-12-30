#!/usr/bin/env python3
"""Which of the game's functions took the time: profile.py ico_profile.N.raw [LINES], from a build with PROFILE=1 (console.sh). Its own time only, not that of functions it calls."""
import array, bisect, collections, os, struct, subprocess, sys

ELF = os.path.dirname(os.path.abspath(__file__)) + "/../build/profile/ico.elf"
seen = array.array("I", open(sys.argv[1], "rb").read())
seen.byteswap()
elf = open(ELF, "rb").read()
sections = subprocess.run(["readelf", "-SW", ELF], capture_output=True, text=True).stdout
at, off, size = (int(x, 16) for x in next(l for l in sections.splitlines() if " .opd " in l).split("PROGBITS")[1].split()[:3])
names = {}
for l in subprocess.run(["nm", ELF], capture_output=True, text=True).stdout.splitlines():
    a, _, n = l.rpartition(" ")[0].partition(" ")[0], 0, l.split()[-1]
    if a.strip() and at <= int(a, 16) < at + size and not n.startswith("."):
        names[int(a, 16)] = n
code = sorted((struct.unpack_from(">Q", elf, a - at + off)[0], n) for a, n in names.items())
time = collections.Counter()
for i, n in enumerate(seen):
    if n and not i:
        time["(outside the counted addresses)"] += n
    elif n:
        k = bisect.bisect(code, (4 * i, "~")) - 1
        time[names.get(4 * i) or (code[k][1] if k >= 0 and 4 * i < at else "?")] += n
total = sum(time.values())
print(total, "looks")
for n, c in time.most_common(int(sys.argv[2]) if len(sys.argv) > 2 else 40):
    print(f"{100 * c / total:5.1f}% {n}")
