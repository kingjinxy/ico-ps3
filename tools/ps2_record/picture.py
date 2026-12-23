#!/usr/bin/env python3
"""Pictures of a game frame as PNG, 512x448 as drawn or 512x224 as shown on the TV, to compare the PS2 game with the port.

    picture.py STATE.p2s OUT.png     from a PCSX2 save state (record.py --shot); prints the game's frame number
    picture.py PICTURE.raw OUT.png   from the PS3 (ps3/tests/console.sh, SHOT=N), also .tv
    picture.py PICTURE.png OUT.raw   the other way round, to test the port's shrinking
    picture.py A.png B.png [OUT.png] compares: mean and largest difference; OUT shows them, 8 times as strong
"""
import struct, subprocess, sys
from PIL import Image, ImageChops, ImageStat

WIDTH, FRAME = 512, 0x639D90
DRAWN, SHOWN = (64, 448), (0, 224)  # where in the PS2's video memory, in pages of 8 KB, and how many lines
# where a 32-bit pixel lies: 64x32 pages of 8x4 blocks of 8x8 pixels
BLOCK = [[0, 1, 4, 5, 16, 17, 20, 21], [2, 3, 6, 7, 18, 19, 22, 23], [8, 9, 12, 13, 24, 25, 28, 29], [10, 11, 14, 15, 26, 27, 30, 31]]
PIXEL = [[0, 1, 4, 5, 8, 9, 12, 13], [2, 3, 6, 7, 10, 11, 14, 15]]


def entry(path, name):
    """a file out of a save state: a zip with zstd inside, which Python cannot open"""
    d = open(path, "rb").read()
    end = d.rindex(b"PK\5\6")
    n, _, at = struct.unpack_from("<HII", d, end + 10)
    for _ in range(n):
        method, = struct.unpack_from("<H", d, at + 10)
        size, _, ln, lx, lc = struct.unpack_from("<IIHHH", d, at + 20)
        head, = struct.unpack_from("<I", d, at + 42)
        if d[at + 46:at + 46 + ln].decode() == name:
            a, b = struct.unpack_from("<HH", d, head + 26)
            data = d[head + 30 + a + b:][:size]
            return subprocess.run(["zstd", "-dcq"], input=data, stdout=subprocess.PIPE, check=True).stdout if method else data
        at += 46 + ln + lx + lc
    sys.exit(f"no {name} in {path}")


def from_state(path, part=DRAWN):
    gs = entry(path, "GS.bin")
    vram = len(gs) - 84 - (4 << 20)
    w, (first, h) = WIDTH, part
    out = bytearray()
    for y in range(h):
        for x in range(w):
            page = first + y // 32 * (w // 64) + x // 64
            i = vram + page * 8192 + BLOCK[y // 8 % 4][x // 8 % 8] * 256 + ((y % 8 // 2) * 16 + PIXEL[y % 2][x % 8]) * 4
            out += gs[i:i + 3]
    return Image.frombytes("RGB", (w, h), bytes(out)), struct.unpack_from("<I", entry(path, "eeMemory.bin"), FRAME)[0]


if __name__ == "__main__":
    a = sys.argv[1:]
    if len(a) < 2:
        sys.exit(__doc__)
    if a[0].endswith(".p2s"):
        image, frame = from_state(a[0])
        image.save(a[1])
        print(frame)
    elif a[0].endswith((".raw", ".tv")):
        d = open(a[0], "rb").read()
        Image.frombytes("RGB", (WIDTH, len(d) // WIDTH // 4), d, "raw", "XRGB").save(a[1])
    elif a[1].endswith(".raw"):
        i = Image.open(a[0]).convert("RGB")
        open(a[1], "wb").write(i.tobytes("raw", "XRGB"))
    else:
        d = ImageChops.difference(*[Image.open(p).convert("RGB") for p in a[:2]])
        s = ImageStat.Stat(d)
        print("mean %.2f, largest %d of 255" % (sum(s.mean) / 3, max(x[1] for x in s.extrema)))
        if len(a) > 2:
            d.point(lambda v: min(255, v * 8)).save(a[2])
