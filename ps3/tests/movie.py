#!/usr/bin/python3
"""The PS3's own MPEG-2 decoder on the title's trailer (movie.c).

movie.py OUT build [SPUS]      builds OUT/movie.self (needs ~/ps3dev)
movie.py OUT compare FILE      FILE is the program's ico_movie.yuv: compares its pictures with ffmpeg's
OUT is a folder outside the repository: it gets files from the disc. Needs numpy for comparing."""
import os, re, struct, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
OUT = Path(sys.argv[1]).resolve() if len(sys.argv) > 2 else sys.exit(__doc__)
if ROOT in [OUT, *OUT.parents]:
    sys.exit('OUT must lie outside the repository')
OUT.mkdir(parents=True, exist_ok=True)
SOURCE = (ROOT / 'ps3/tests/movie.c').read_text()

if sys.argv[2] == 'build':
    dev = Path(os.environ.get('PS3DEV', Path.home() / 'ps3dev'))
    env = {**os.environ, 'PSL1GHT': str(dev), 'PS3DEV': str(dev), 'PATH': '%s/bin:%s/ppu/bin:%s' % (dev, dev, os.environ['PATH'])}
    elf = OUT / 'movie.elf'
    for c in (['powerpc64-ps3-elf-gcc', '-std=gnu99', '-O2', '-mcpu=cell', '-Wall', '-DSPUS=' + (sys.argv[3:] or ['1'])[0], '-I%s/ppu/include' % dev,
               ROOT / 'ps3/tests/movie.c', '-o', elf, '-L%s/ppu/lib' % dev, '-lvdec', '-lsysmodule', '-lsysfs', '-lrt', '-llv2'],
              ['ppu-strip', elf], ['sprxlinker', elf], ['make_self', elf, OUT / 'movie.self']):
        subprocess.run(c, env=env, check=True, stdout=subprocess.DEVNULL)
else:
    import numpy as np
    every, first, run = (int(re.search(name + r' = (\d+)', SOURCE)[1]) for name in ('EVERY', 'RUN_AT', 'RUN'))
    movie = OUT / 'advertise.pss'
    if not movie.exists():
        with open(ROOT / 'baserom/pal/disc/DFDATAS/DATA.DF', 'rb') as f:
            for _ in range(struct.unpack('<I', f.read(4))[0]):
                name, at, size = struct.unpack('<32sII', f.read(40))
                if name.split(b'\0')[0] == b'advertise.pss':
                    f.seek(at)
                    movie.write_bytes(f.read(size))
                    break
    size = 720 * 480 * 3 // 2
    have = np.memmap(sys.argv[3], np.uint8, 'r')
    have = have[:len(have) // size * size].reshape(-1, size)
    p = subprocess.Popen(['ffmpeg', '-v', 'error', '-i', movie, '-an', '-fps_mode', 'passthrough', '-f', 'rawvideo', '-pix_fmt', 'yuv420p', '-'], stdout=subprocess.PIPE)
    k = n = 0
    while k < len(have) and len(d := p.stdout.read(size)) == size:
        if n % every == 0 or first <= n < first + run:
            x = np.abs(have[k].astype(np.int16) - np.frombuffer(d, np.uint8))
            y, c = x[:720 * 480], x[720 * 480:]
            print('picture %4d: Y differs in %5.2f%%, at most %d, mean %.3f; colour in %5.2f%%, at most %d' % (n, (y > 0).mean() * 100, y.max(), y.mean(), (c > 0).mean() * 100, c.max()))
            k += 1
        n += 1
    p.kill()
    print(k, 'of', len(have), 'compared')
