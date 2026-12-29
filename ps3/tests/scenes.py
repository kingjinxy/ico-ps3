#!/usr/bin/env python3
"""scenes.py LOG: what a run with SCENES=1 (console.sh) measured, a line for each cutscene: the frames each second of real time,
the part of the frames that came late, and the median and 95% milliseconds of the PPU (without waiting for the screen) and of the RSX."""
import re, sys

scenes, now, last = {}, 0, None
for line in open(sys.argv[1], errors='replace'):
    if m := re.match(r'(SCENE|BEGIN|END|NONE) (\d+)(.*)', line):
        if m[1] == 'SCENE':
            place = m[3].strip()
        now = int(m[2]) if m[1] == 'BEGIN' else 0
        if m[1] in ('BEGIN', 'NONE'):
            scenes[int(m[2])] = place, m[1], {}
        continue
    part = line.split(' | ')
    head = part[0].split()
    if not now or 'busy' not in line or len(head) != 5 or head[3] != '55': # only while the cutscene layout is shown
        continue
    busy = line.split('busy ')[1].split()
    rsx = part[4].split()[0] if len(part) > 5 and part[4][0].isdigit() else 'nan'
    scenes[now][2].setdefault(int(head[2]), []).append((float(busy[0]), float(busy[1]), float(rsx)))

def at(values, part):
    values = sorted(v for v in values if v == v)
    return values[int(part * (len(values) - 1))] if values else float('nan')

print('scene  room object  frames  seconds    FPS  late   PPU 50%  95%   RSX 50%  95%')
for n, (place, how, rooms) in sorted(scenes.items()):
    _, room, _, thing = place.split()
    if how == 'NONE':
        print(f'{n:5} {room:>5} {thing:>6}  did not begin')
    for room, f in rooms.items():
        s = sum(x[0] for x in f) / 1000
        ppu, rsx = [x[1] for x in f], [x[2] for x in f]
        print(f'{n:5} {room:5} {thing:>6} {len(f):7} {s:8.1f} {len(f) / s:6.1f} {sum(x[0] > 40 for x in f) / len(f):5.0%}'
              f'  {at(ppu, .5):8.1f} {at(ppu, .95):4.1f}  {at(rsx, .5):8.1f} {at(rsx, .95):4.1f}')
