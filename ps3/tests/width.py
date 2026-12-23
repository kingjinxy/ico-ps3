#!/usr/bin/env python3
"""The places width.c printed, with their lines: width.py TTY.log [address...] (after width.sh and a run)."""
import bisect, os, re, subprocess, sys
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
bin = os.path.join(os.environ.get('PS3DEV', os.path.expanduser('~/ps3dev')), 'ppu/bin/powerpc64-ps3-elf-')
elf = os.path.join(root, 'build/width/ico.elf')
run = lambda *a: subprocess.run(a, capture_output=True, text=True, errors='replace').stdout
syms = sorted((int(m[1], 16), m[2]) for m in re.finditer(r'^(\w+) <\.([^>]+)>:', run(bin + 'objdump', '-d', elf), re.M))
# readelf, as addr2line cannot read this line table
lines = sorted((int(m[3], 16), f'{m[1]}:{m[2]}') for m in
               re.finditer(r'^(\S+) +(\d+) +(0x\w+)', run(bin + 'readelf', '-W', '--debug-dump=decodedline', elf), re.M))


def place(pc):
    return lines[bisect.bisect(lines, (pc, '~')) - 1][1] + ' ' + syms[bisect.bisect(syms, (pc, '~')) - 1][1]


seen = set()
for l in open(sys.argv[1], errors='replace'):
    m = re.match(r'WIDTH (\w+) reads (\d+) of (\d+) at \w+: (\w+)', l)
    if n := re.match(r'NULL (\w+) (.*)', l):
        seen.add(f'NULL {place(int(n[1], 16))} {n[2]}')
    if m and not re.search(r' swap(File|Texture)$', p := place(int(m[1], 16))):
        seen.add(f'{p}: {m[2]} of {m[3]}, {m[4]}')
print('\n'.join(sorted(seen)))
for a in sys.argv[2:]:
    print(a, place(int(a, 16)))
