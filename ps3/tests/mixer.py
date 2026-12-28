#!/usr/bin/python3
"""The game's sound through the port's mixer, on the PC (gcc with 32-bit support).

mixer.py OUT                              builds the program and checks the mixer
mixer.py OUT list                         the disc's streams and sound banks
mixer.py OUT stream NAME SECONDS          writes OUT/NAME.wav
mixer.py OUT bank NAME PROGRAM:TONE...    writes OUT/NAME.wav, one sound every two seconds
OUT is a folder outside the repository: it gets files from the disc.
REVERB=percent sets the reverb (10), COMMANDS=1 prints what the library sends the driver."""
import os, re, struct, subprocess, sys, wave, zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
DISC = ROOT / 'baserom/pal/disc'
OUT = Path(sys.argv[1]).resolve()


def packs():
    with open(DISC / 'DFDATAS/DATA.DF', 'rb') as f:
        n, = struct.unpack('<I', f.read(4))
        table = [struct.unpack('<32sII', f.read(40)) for _ in range(n)]
        for name, at, size in table:
            f.seek(at)
            yield name.split(b'\0')[0].decode(), f, size


def streams():
    e = (DISC / 'SCES_507.60').read_bytes()
    for m in re.finditer(rb'(?i)sound/ico_adpcm/([^\0]+)\.int\0', e):
        yield m[1].decode(), e[m.start():m.end() - 1].decode(), struct.unpack_from('<4i', e, m.start() + 48)


def raw_file(path):
    """a file that lies in DATA.DF as it is"""
    for name, f, size in packs():
        if name.lower() == path.lower().split('/')[-1]:
            return f.read(size)
    sys.exit(path + ' not found')


def banks():
    """the banks in the packs: name, header, samples"""
    seen = set()
    for name, f, size in packs():
        if not name.endswith('.DF'):
            continue
        d = zlib.decompressobj(-15).decompress(f.read(size))
        files = {}
        for i in range(struct.unpack_from('<I', d)[0]): # 0x1C size, 0x20 name, 0x224 place, then the next, 0x224 further
            size, path, at = struct.unpack_from('<I516sI', d, 0x1C + i * 0x224)
            m = re.match(rb'sound/ICO_SE/(?:stage/)?([\w-]+)\.([bh]d)', path)
            if m:
                files[m[1].decode(), m[2].decode()] = d[at:at + size]
        for (bank, kind), data in files.items():
            if kind == 'hd' and (bank, data) not in seen:
                seen.add((bank, data))
                yield bank, data, files[bank, 'bd']


def sounds(hd):
    at, = struct.unpack_from('<I', hd, 0x1C)
    half = lambda n: struct.unpack_from('<H', hd, at + n * 2)[0]
    for program in range(half(0) + 1 if at != 0xFFFFFFFF else 0):
        if half(program + 1) != 0xFFFF:
            for tone in range(half(half(program + 1) // 2) + 1):
                yield '%d:%d' % (program, tone)


def run(name, seconds, reverb, *args):
    r = subprocess.run([OUT / 'mixer', DISC / 'SNDN2DRV.IRX', str(seconds), str(reverb), *map(str, args)], stdout=subprocess.PIPE, check=True)
    if name:
        with wave.open(str(OUT / (name.replace('/', '_') + '.wav')), 'wb') as w:
            w.setparams((2, 2, 48000, 0, 'NONE', ''))
            w.writeframes(r.stdout)
    s = struct.unpack('<%dh' % (len(r.stdout) // 2), r.stdout)
    print(name or 'check', seconds, 's, loudest', max(map(abs, s)))
    return s


def decode(blocks):
    out, old, older = [], 0, 0
    for k in range(0, len(blocks), 16):
        shift, f = blocks[k] & 15, blocks[k] >> 4
        for i in range(28):
            x = (blocks[k + 2 + i // 2] >> i % 2 * 4 & 15 ^ 8) - 8
            x = (x * 4096 >> shift) + (((0, 60, 115, 98, 122)[f] * old + (0, 0, -52, -55, -60)[f] * older + 32) >> 6)
            old, older = max(-32768, min(32767, x)), old
            out.append(old)
    return out


def check():
    """A stream at 48000 Hz without reverb must be exactly its samples, put through the chip's smoothing and volumes."""
    path = next(p for n, p, r in streams() if n == 'battle')
    data = raw_file(path)[:0x5C000 * 3]
    (OUT / 'check.int').write_bytes(data)
    g = [int(x) for x in re.search(r'gauss\[512\] = \{(.*?)\}', (ROOT / 'ps3/src/mixer.c').read_text(), re.S)[1].replace('\n', '').strip(' ,').split(',')]
    have = run('', 20, 0, 'stream', OUT / 'check.int', 48000, 0, len(data) // 2048)
    for side in range(2):
        x = [0] * 3 + decode(b''.join(data[i:i + 1024] for i in range(side * 1024, len(data), 2048)))
        want = []
        for i in range(48000 * 19):
            v = sum(g[k] * x[(i + j) % (len(x) - 3) if i + j >= len(x) else i + j] >> 15 for j, k in enumerate((255, 511, 256, 0)))
            for level in 0x7FFF, 0x7FFE, 0x7FFE, 0x7FFF, 0x7FFE: # envelope, voice, first core, into the second, second core
                v = v * level >> 15
            want.append(v)
        mine = have[side::2]
        start = next((i for i in range(4000) if mine[i + 200000:i + 200400] == tuple(want[200000:200400])), None)
        if start is None:
            sys.exit('WRONG: nothing like the stream')
        wrong = [i for i in range(len(want)) if mine[start + i] != want[i]]
        print(('left', 'right')[side], 'starts at sample', start, '- different:', len(wrong), 'of', len(want), wrong and 'from %d to %d' % (wrong[0], wrong[-1]))


OUT.mkdir(parents=True, exist_ok=True)
if ROOT in OUT.parents:
    sys.exit('OUT must lie outside the repository')
subprocess.run(['gcc', '-m32', '-std=gnu99', '-O2', '-fwrapv', '-fno-strict-aliasing', '-fcommon', '-fsigned-char', '-static', '-no-pie',
                '-Wl,-Ttext-segment=0x20000000', # the library sets this bit in addresses
                '-DVERSION_PAL', '-w', '-Isce/libsndn2', '-Isce/libkernl', 'ps3/tests/mixer.c', 'ps3/src/mixer.c', 'sce/libsndn2/sound.c',
                '-o', OUT / 'mixer'], cwd=ROOT, check=True)
what, reverb = sys.argv[2:3], os.environ.get('REVERB', 10)
if not what:
    check()
elif what == ['list']:
    print(*('%s: %d Hz, from sector %d of %d' % (n, r[2], r[0], r[1]) for n, p, r in streams()), sep='\n')
    for name, hd, bd in banks():
        print(name + ':', *sounds(hd))
elif what == ['stream']:
    path, r = next((p, r) for n, p, r in streams() if n == sys.argv[3])
    (OUT / 'stream.int').write_bytes(raw_file(path))
    run(sys.argv[3], int(sys.argv[4]), reverb, 'stream', OUT / 'stream.int', r[2], r[0], r[1])
else:
    hd, bd = next((h, b) for n, h, b in banks() if n == sys.argv[3])
    (OUT / 'bank.hd').write_bytes(hd)
    (OUT / 'bank.bd').write_bytes(bd)
    plays = [x for i, t in enumerate(sys.argv[4:]) for x in ('play', 10 + i * 120, *t.split(':'))]
    run(sys.argv[3], 2 * len(sys.argv[4:]) + 1, reverb, 'bank', OUT / 'bank.hd', OUT / 'bank.bd', *plays)
