#!/usr/bin/python3
"""What the game told the graphics chip in one frame: reads the drawing list out of a PCSX2 save state (scenes.py --shot), or the PS3's ico_list.N.raw
(ps3/tests/console.sh with SHOT=N).

    lists.py STATE.p2s|LIST.raw [--all]     counts; --all: each command instead, a line each, to compare with diff
    lists.py STATE.p2s LIST.raw [...]       compares each LIST.raw with the first"""
import array, collections, struct, sys

import picture

BANK, HEADS = 0x63C4BC, 0x728518  # DisplayList.c: which of the two lists is being made; where each priority of both begins
GS = {0: "PRIM", 1: "RGBAQ", 2: "ST", 3: "UV", 4: "XYZF2", 5: "XYZ2", 6: "TEX0", 8: "CLAMP", 0xA: "FOG", 0xC: "XYZF3", 0xD: "XYZ3", 0x14: "TEX1", 0x18: "XYOFFSET",
      0x34: "MIPTBP1", 0x36: "MIPTBP2", 0x3B: "TEXA", 0x3D: "FOGCOL", 0x3F: "TEXFLUSH", 0x40: "SCISSOR", 0x42: "ALPHA", 0x46: "COLCLAMP", 0x47: "TEST", 0x49: "PABE",
      0x4A: "FBA", 0x4C: "FRAME", 0x4E: "ZBUF", 0x50: "BITBLTBUF", 0x51: "TRXPOS", 0x52: "TRXREG", 0x53: "TRXDIR"}
IDS = "refe cnt next ref refs call ret end".split()


def walk(m, at):
    """(tag's name, its address, its data's address, quadwords, its two VIF words), as the DMA goes"""
    back = []
    for _ in range(200000):
        w = struct.unpack_from("<4I", m, at)
        n, kind, address = w[0] & 0xFFFF, w[0] >> 28 & 7, w[1] & 0x1FFFFF0
        data, after = at + 16, at + 16 + 16 * n
        if kind in (0, 3, 4):
            data, after = address, at + 16
        yield IDS[kind], at, data, n, w[2:]
        if kind == 2:
            after = address
        elif kind == 5:
            back.append(after)
            after = address
        elif kind == 6 and back:
            after = back.pop()
        elif kind in (0, 6, 7):
            return
        at = after
    raise SystemExit("the list does not end")


class Packets:
    """what goes to the GS, over all DIRECT codes of a list; and what goes to the vector unit"""

    def __init__(self, say, pixels=lambda b: b):
        self.say, self.pixels, self.left, self.count = say, pixels, 0, collections.Counter()
        self.sent = []  # the data of each image and unpack

    def gif(self, q):
        c = self.count
        while q:
            if not self.left:
                lo, self.regs = struct.unpack_from("<2Q", q)
                q = q[16:]
                self.loops, self.kind, self.n = lo & 0x7FFF, lo >> 58 & 3, lo >> 60 or 16
                self.left = self.loops * self.n if self.kind == 0 else (self.loops * self.n + 1) // 2 if self.kind == 1 else self.loops
                self.at = 0
                c["GS packets"] += 1
                if lo >> 46 & 1 and self.left and self.kind != 2:
                    self.register(0, lo >> 47 & 0x7FF)
                continue
            if self.kind >= 2:
                n = min(self.left, len(q) // 16)
                c["bytes of textures"] += 16 * n
                self.sent.append(self.pixels(q[:16 * n]))
                self.say(f"  image {n} quadwords, sum {sum(struct.unpack(f'<{4 * n}I', self.pixels(q[:16 * n]))) & 0xFFFFFFFF:08x}")
                q, self.left = q[16 * n:], self.left - n
                continue
            if self.kind == 1:
                for v in struct.unpack_from("<2Q", q):
                    r = self.regs >> 4 * (self.at % self.n) & 15
                    self.at += 1
                    if self.at <= self.loops * self.n:
                        self.register(r, v)
            else:
                r = self.regs >> 4 * (self.at % self.n) & 15
                self.at += 1
                lo, hi = struct.unpack_from("<2Q", q)
                if r == 14:
                    self.register(hi & 0xFF, lo)
                else:
                    self.register(r, lo, hi)
            q, self.left = q[16:], self.left - 1

    def register(self, r, *v):
        name = GS.get(r, GS.get(r - 1, hex(r)) + "_2" if r - 1 in GS else hex(r))
        self.count[name] += 1
        self.say(f"  {name} " + " ".join("%x" % x for x in v))

    def vif(self, d):
        at = 0
        while at < len(d):
            w, = struct.unpack_from("<I", d, at)
            at += 4
            code, n, low = w >> 24 & 0x7F, w >> 16 & 0xFF, w & 0xFFFF
            if code & 0x60 == 0x60:  # UNPACK
                size = (((32 >> (code & 3)) * ((code >> 2 & 3) + 1) * (n or 256) + 31) // 32) * 4
                self.count["numbers for the vector unit (quadwords)"] += n or 256
                self.say(f"  unpack {code:x} to {low & 0x3FF:x}, {n or 256}")
                self.sent.append(d[at:at + size])
                at += size
            elif code in (0x50, 0x51):
                size = (low or 65536) * 16
                self.gif(d[at:at + size])
                at += size
            elif code in (0x14, 0x15, 0x17):
                self.count["vector programs started"] += 1
                self.say(f"  start {code:x} {low}")
            elif code == 0x4A:
                at += (n or 256) * 8
            elif code in (0x30, 0x31):
                at += 16
            elif code == 0x20:
                at += 4
            elif code not in (0, 1, 2, 3, 4, 5, 6, 7, 0x10, 0x11, 0x13):
                self.count[f"unknown code {code:x}"] += 1


def turned(b):
    a = array.array("I", b)
    a.byteswap()
    return a.tobytes()


def read(name):
    """(the commands, the packets) of one list"""
    lines = []
    if name.endswith(".raw"):  # the PS3's: each 32-bit number the other way round, but not the textures
        p, stream = Packets(lines.append, turned), turned(open(name, "rb").read())
    else:
        m = picture.entry(name, "eeMemory.bin")
        bank, = struct.unpack_from("<I", m, BANK)
        p = Packets(lines.append)
        start, = struct.unpack_from("<I", m, HEADS + 52 * (1 - bank))
        stream = b""  # a packet can go on in the next piece
        for _, _, data, n, words in walk(m, start & 0x1FFFFF0):
            stream += struct.pack("<2I", *words) + m[data:data + 16 * n]
    p.vif(stream)
    return lines, p


def compare(a, b):
    (la, pa), (lb, pb) = a, b
    kind = lambda l: l.split(",")[0] if "sum" in l else l if "unpack" in l else l.split()[0]
    if [kind(l) for l in la] != [kind(l) for l in lb]:
        print(f"  {len(la)} and {len(lb)} commands, not the same ones:")
        for k in sorted(set(pa.count) | set(pb.count)):
            if pa.count[k] != pb.count[k]:
                print(f"    {k}: {pa.count[k]} and {pb.count[k]}")
        return
    other = collections.Counter(x.split()[0] for x, y in zip(la, lb) if x != y and "sum" not in x)
    depth = sum(x != y and x.split()[0] == y.split()[0] == "XYZ2" and abs(int(x.split()[1], 16) - int(y.split()[1], 16)) in (1 << 32, 2 << 32) for x, y in zip(la, lb))
    print(f"  the same {len(la)} commands in the same order; other values: {dict(other)}, of these {depth} only in the depth's last digit")
    numbers = close = far = images = 0
    unpacks = [l.startswith("  unpack") for l in la if l.startswith(("  unpack", "  image"))]
    for x, y, u in zip(pa.sent, pb.sent, unpacks):
        if not u:
            images += x != y and x != turned(y)  # some are written as numbers
            continue
        numbers += len(x) // 4
        if x != y:
            f = "<%d" % (len(x) // 4)
            for i, j, v, w in zip(struct.unpack(f + "I", x), struct.unpack(f + "I", y), struct.unpack(f + "f", x), struct.unpack(f + "f", y)):
                if i != j:
                    near = abs(i - j) <= 64 or abs(v - w) < 1e-4 * max(abs(v), abs(w), 1e-3)
                    close, far = close + near, far + (not near)
    print(f"  pictures that differ: {images}; numbers for the vector unit: {numbers}, {close} differ by less than 1/10000, {far} by more")


def main():
    names = [x for x in sys.argv[1:] if x != "--all"]
    if not names:
        sys.exit(__doc__)
    lines, p = first = read(names[0])
    if len(names) > 1:
        for n in names[1:]:
            print(n)
            compare(first, read(n))
    elif "--all" in sys.argv:
        print("\n".join(lines))
    else:
        for k, v in p.count.most_common():
            print(f"{v:9} {k}")


if __name__ == "__main__":
    main()
