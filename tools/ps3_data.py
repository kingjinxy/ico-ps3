#!/usr/bin/env python3
"""Make the PS3 port's DATA.DF from your own PAL disc's: all of it but the trailer's two 25 fps copies (261 MB), which the
60 Hz mode never plays.  usage: ps3_data.py DISC/DFDATAS/DATA.DF OUT
The archive: a count, then for each file 32 bytes of name, its place and its size; the files start at sectors (2048 bytes)."""
import struct, sys

DROP = {b'pal_advertise.pss', b'pal_advertise576.pss'}
src, out = open(sys.argv[1], 'rb'), open(sys.argv[2], 'wb')
count, = struct.unpack('<I', src.read(4))
files = [struct.unpack('<32sII', src.read(40)) for _ in range(count)]
first = min(place for _, place, _ in files)
keep = [f for f in files if f[0].split(b'\0')[0] not in DROP]
if len(keep) != count - len(DROP):
    sys.exit('not the PAL archive: the two movies are not there')
head, place = struct.pack('<I', len(keep)), first
for name, _, size in keep:
    head += struct.pack('<32sII', name, place, size)
    place += -(-size // 2048) * 2048
out.write(head.ljust(first, b'\0'))
for _, old, size in keep:
    src.seek(old)
    out.write(b'\0' * (-out.tell() % 2048))
    while size:
        data = src.read(min(size, 1 << 24))
        if not data:
            sys.exit('the archive ends too early')
        out.write(data)
        size -= len(data)
