#!/usr/bin/env python3
"""Runs pixel programs (ps3/src/*.fp) on this PC, to compare a new one with the one it replaces on random pixels:
color.fp with flatexact.fp, dust.fp with gs.fp, shadow.fp with exact.fp three times, fogged.fp with fog.fp and then sharpexact.fp, layer.fp with mesh.fp. The arithmetic is 32-bit floats, as the RSX's registers; its rounding may differ in the last bit.
programs.py [ROUNDS SEED [OLD mesh.fp]]; SRC: another folder with the programs."""
import os, re, sys
import numpy as np

ROUNDS, SEED = [int(x) for x in sys.argv[1:3]] if len(sys.argv) > 2 else (24, 1)
SRC = os.environ.get('SRC') or os.path.join(os.path.dirname(os.path.abspath(__file__)), '../src')
F = np.float32


def run(name, tc, color, textures, n):
    """tc: {index: (n, 4)}; textures: {unit: (h, w, 4) in 0..255}; returns (n, 4)"""
    reg = {}

    def value(s):
        s = s.strip()
        sign = -1 if s[0] == '-' else 1
        s = s.lstrip('-')
        m = re.match(r'(fragment\.texcoord\[(\d)\]|fragment\.color|R\d)(?:\.([xyzw]+))?$', s)
        v = tc[int(m[2])] if m[2] else color if 'color' in m[1] else reg[m[1]]
        sw = m[3] or 'xyzw'
        sw = sw * 4 if len(sw) == 1 else sw
        return F(sign) * v[:, ['xyzw'.index(c) for c in sw]]

    for l in open(os.path.join(SRC, name)):
        l = l.split('#')[0].strip().rstrip(';')
        if not l or l.startswith(('!!', 'TEMP', 'END')):
            continue
        op, rest = l.split(None, 1)
        dst, *args = [a.strip() for a in rest.split(',')]
        assert len({a.lstrip('-').split('.x')[0].split('.y')[0].split('.z')[0].split('.w')[0] for a in args if 'fragment' in a}) < 2, l  # one input for each instruction
        assert name in ('color.fp', 'shadow.fp', 'dust.fp') or op != 'MUL' or 'texcoord' not in rest, 'cgcomp turns off the correction for the distance: ' + l  # those are flat
        if op == 'TXL':  # not the RSX's smoothing, only something that depends on the place and the size chosen
            at, t = value(args[0]), textures[int(args[1][8])]
            t = t[(np.floor(at[:, 3]).astype(int)) % len(t), (np.floor(at[:, 1] * 64).astype(int)) % 64, (np.floor(at[:, 0] * 64).astype(int)) % 64]
            r = t.astype(F) / F(255)
        elif op == 'TEX':
            at, t = value(args[0]), textures[int(args[1][8])]
            h, w = t.shape[:2]
            x = np.clip(np.floor(at[:, 0] * w), 0, w - 1).astype(int)
            y = np.clip(np.floor(at[:, 1] * h), 0, h - 1).astype(int)
            r = t[y, x].astype(F) / F(255)
        else:
            a = [value(x) for x in args]
            r = {'MOV': lambda: a[0], 'MAD': lambda: a[0] * a[1] + a[2], 'MUL': lambda: a[0] * a[1], 'ADD': lambda: a[0] + a[1], 'FLR': lambda: np.floor(a[0]),
                 'FRC': lambda: a[0] - np.floor(a[0]), 'MIN': lambda: np.minimum(a[0], a[1]), 'MAX': lambda: np.maximum(a[0], a[1]), 'RCP': lambda: F(1) / a[0][:, [0] * 4],
                 'EX2': lambda: np.exp2(a[0][:, [0] * 4]), 'LG2': lambda: np.log2(a[0][:, [0] * 4]), 'SGE': lambda: (a[0] >= a[1]).astype(F), 'SLT': lambda: (a[0] < a[1]).astype(F)}[op]()
        dst, _, mask = dst.partition('.') if dst[0] == 'R' else (dst, '', '')
        old = reg.setdefault(dst, np.full((n, 4), np.nan, F)).copy()
        for i, c in enumerate('xyzw'):
            if not mask or c in mask:
                old[:, i] = r[:, i]
        reg[dst] = old
    return reg['result.color']


def store(under, out, alpha_test):
    out = np.floor(np.clip(out, 0, 1) * 255 + 0.5)
    return np.where(out[:, 3:] > 0, out, under) if alpha_test else out


def main():
    rnd = np.random.default_rng(SEED)
    W, H, bad = 512, 448, 0
    n = W * H
    y, x = [a.ravel() for a in np.mgrid[0:H, 0:W]]
    e = F(1 / 256)
    K = lambda *v: np.tile(np.array(v, F), (n, 1))
    place = lambda z, w: np.stack([(x + .5) / W * 2 - 1, 1 - (y + .5) / H * 2, 0 * x + z, 0 * x + w], 1).astype(F)

    def exact(name, under, tex, size, color, uv, date, repeat, alpha=(128 / 255, 1 / 256)):
        flat = tex is None
        tc = {0: np.concatenate([uv, K(1, 1)[:, :2]], 1).astype(F), 1: K(*[c / 255 for c in color]), 2: K(1 / size, 1 / size, 1, e),
              3: K(.5 / size, .5 / size, (size - .5) / size, (size - .5) / size), 4: K(255, .5, 1 / 255, 1 / 128),
              5: K(repeat, repeat, 0 if flat else alpha[0], 128 if flat else alpha[1]), 6: K(1, 0, 16, 1 / 16), 7: place(1, -1)}
        tc[6][:, 3] = .5 if flat else 1 / 16
        if flat:
            tc[6][:, 3] = 1 / 16
        out = run(name, tc, K(date, 0, 0, 0), {0: tex, 1: under.reshape(H, W, 4)}, n)
        return store(under, out, date)

    for k in range(ROUNDS):
        a = rnd.integers(0, 129, n)
        under = rnd.integers(0, 256, (n, 4)).astype(F)
        under[:, 3] = np.where(a > 127, 255, (a * 255 + 64) // 128)
        color = [int(c) for c in rnd.integers(0, 256, 3)] + [int(rnd.integers(1, 129))]
        A = color[3] / 128
        old = exact('flatexact.fp', under, None, 1, color, np.zeros((n, 2)), 0, 0)
        new = store(under, run('color.fp', {2: K(.5, -.5, e, 0), 3: K(*[c * A + 1 / 256 for c in color[:3]], 1 - A), 4: K(255, .5, 1 / 255, 1 / 128), 5: K(A, 0, 0, 0), 7: place(0, 0)},
                               None, {1: under.reshape(H, W, 4)}, n), 0)
        flat = int((old != new).any(1).sum())
        # the shadow: sizes 64, 128, 256; many pixels without shadow
        tint = [int(c) for c in rnd.integers(0, 256 if k % 2 else 129, 3)]
        by = [128 if rnd.random() < .3 else int(c) for c in rnd.integers(0, 128, 3)]  # 128: hides the sizes after it
        repeat, tex, old = k % 3 > 0, [], under
        for i in range(3):
            s = 64 << i
            t = rnd.integers(0, 256, (s, s, 4))
            a = rnd.integers(0, 129, (s, s)) * (rnd.random((s, s)) < .5)
            a[rnd.random((s // 4, s // 4)).repeat(4, 0).repeat(4, 1) < .3] = 128  # whole places, as smoothing mixes neighbours
            t[..., 3] = np.where(a > 127, 255, (a * 255 + 64) // 128)
            tex.append(t)
            uv = np.stack([x * s / 512 - .25, y * s / 512 - .25], 1)
            old = exact('exact.fp', old, t, s, tint + [by[i]], uv, 1, repeat)
        new = store(under, run('shadow.fp', {0: np.concatenate([uv, K(1, 1)[:, :2]], 1).astype(F), 2: K(.5, -.5, e, 128 / 255), 3: K(*[c / 128 for c in tint], 16),
                                             4: K(255, .5, 1 / 255, 1 / 128), 5: K(*[b / 128 for b in by], 1 / 16), 6: K(4, -3 + 1 / 256, 8, -2 + 1 / 256), 7: place(1 / 64, repeat)},
                               None, {0: tex[2], 1: under.reshape(H, W, 4), 2: tex[0], 3: tex[1]}, n), 1)
        shadow = int((old != new).any(1).sum())
        # dust: gs.fp makes the large copy, then dust.fp against gs.fp on sprites of any size
        t = rnd.integers(0, 256, (256, 256, 4))
        t[..., 3] = rnd.integers(0, 129, (256, 256))
        gs = lambda uv, a, by, m: run('gs.fp', {0: np.concatenate([uv, np.ones((m, 2))], 1).astype(F), 1: np.tile(np.array([128 / 255] * 3 + [a / 255], F), (m, 1)),
                                                **{i: np.tile(np.array(c, F), (m, 1)) for i, c in ((2, (1 / 256, 1 / 256, 1, e)), (3, (.5 / 256, .5 / 256, 255.5 / 256, 255.5 / 256)),
                                                                                                    (4, (255, .5, 1 / 255, 1 / 128)), (5, (0, 0, 1, 0)), (6, (*by, 16, 1 / 16)))}}, None, {0: t}, m)
        if k < 6:
            by, bx = [b.ravel() for b in np.mgrid[0:1024, 0:1024]]
            copy = store(None, gs(np.stack([(bx + .5) / 16, (by + .5) / 16], 1), 128, (0, 128), 1 << 20), 0).reshape(1024, 1024, 4)
            size, a = rnd.uniform(4, 3000), [1, 2, 5, 9, 60, 128][k]
            uv = np.stack([-.5 + 64 * ((x + rnd.random()) / size % 1), -.5 + 64 * ((y + rnd.random()) / size % 1)], 1)
            old = store(None, gs(uv, a, (1, 0), n), 0)
            new = store(None, run('dust.fp', {0: np.concatenate([uv, np.ones((n, 2))], 1).astype(F), 1: K(0, 0, 0, a / 255), 2: K(16, e, 1 / 1024, .5 / 1024), 3: K(255, 128, .5, 1 / 128), 4: K(255 / 128, 1 / 255, 0, 0)}, None, {0: copy}, n), 0)
            dust = int((old != new).any(1).sum())
            print('dust, strength', a, 'different', dust, 'pixels it changes', int((old[:, :3] > 0).any(1).sum()))
            bad += dust
        # the fog: 8 bits of exponent (alpha), 16 of mantissa (red, green); 117: the largest in front of which the depth test leaves pixels out
        deep = rnd.integers(0, 256, (512, W, 4))
        deep[..., 3] = rnd.integers(100, 120, (512, W))
        colors = rnd.integers(0, 256, (1, 256, 4))
        colors[..., 3] = rnd.integers(0, 129, 256)
        to = [K(255, .5, 1 / 65536, e), K(-110, 1 + 1 / 262144, .5 / 256, 1 / 64)]
        own = run('fog.fp', {0: np.stack([(x + .5) / W, (y + .5) / 512, 0 * x, 0 * x], 1).astype(F), 2: to[0], 3: to[1]}, None, {0: deep, 1: colors}, n)
        own = np.concatenate([store(None, own, 0).reshape(H, W, 4), np.zeros((512 - H, W, 4))])
        old = exact('sharpexact.fp', under, own, 512, [128] * 4, np.stack([x + .5, y + .5], 1), 0, 0, (1, 0))
        new = store(under, run('fogged.fp', {2: K(.5, -.5, e, 1 + 1 / 262144), 3: K(255, .5, -110, 1 / 65536), 4: K(e, .5 / 256, .5, 0), 5: K(1 / 128, e, 1 / 255, 0),
                                             7: place(0, 0)}, None, {0: deep[:H], 1: under.reshape(H, W, 4), 2: colors}, n), 0)
        fog = int((old != new).any(1).sum())
        if fog or not k:
            print('fog different', fog, 'most', np.abs(old - new).max(), 'pixels the fog changes', int((old != under).any(1).sum()))
        bad += fog
        if len(sys.argv) > 3:  # mesh.fp against an older one
            q = rnd.uniform(1, 500, n).astype(F)
            color = np.floor(rnd.uniform(0, 256, (n, 4))) / 255
            tex = {0: rnd.integers(0, 256, (4, 64, 64, 4))}
            at = np.concatenate([rnd.uniform(-900, 900, (n, 2)), K(1, 1)[:, :1], q[:, None]], 1).astype(F)
            has, by = k % 2, [(1, 0), (0, 128), (0, 57), (-1, 128)][k % 4]
            tc = {0: at, 1: (color * q[:, None]).astype(F), 2: K(1 / 64, 1 / 128, -3.5, e), 4: K(255, .5, 1 / 255, 1 / 128), 5: K(1, 1, has, 0 if has else 128), 6: K(*by, 16, 1 / 16)}
            old = run(sys.argv[3], tc, None, tex, n)
            tc[2], tc[5], tc[6] = K(1 / 64, 1 / 128, -3.5, 0), K(1 / 128, e, has, 0 if has else 128), K(by[0] / 128, by[1] / 128, 255, 1 / 16)
            new = run('mesh.fp', tc, None, tex, n)
            mesh = int((store(under, old, 0) != store(under, new, 0)).any(1).sum())
            print('mesh', mesh)
            bad += mesh
        q = rnd.uniform(1, 500, n).astype(F)  # layer.fp with mesh.fp, one colour and one alpha all over
        color = rnd.integers(0, 256, 4) if k % 4 else np.array([255, 255, 255, 127])
        tex = {0: rnd.integers(0, 256, (4, 64, 64, 4))}
        tex[0][..., 3] = rnd.integers(0, 256) if k % 3 else 128
        at = np.concatenate([rnd.uniform(-900, 900, (n, 2)), K(1, 1)[:, :1], q[:, None]], 1).astype(F)
        has, (fx, fy) = k % 5 > 0, [(0, 9), (1, 0), (0, 64), (0, 4), (0, 128), (-1, 128)][k % 6]
        z, w = (1, 0) if has else (0, 128)
        tc = {0: at, 1: (np.array(color / 255)[None] * q[:, None]).astype(F), 2: K(1 / 64, 1 / 128, -3.5, 0), 4: K(255, .5, 1 / 255, 1 / 128), 5: K(1 / 128, e, z, w), 6: K(fx / 128, fy / 128, 255, 1 / 16)}
        old = run('mesh.fp', tc, None, tex, n)
        a = min(np.floor((tex[0][0, 0, 0, 3] * z + w) * color[3] / 128 + e), 255)
        tc[3], tc[6] = K(*color[:3] / 128, e), K(a * (fx / 128) + fy / 128, e, 255, a / 128)
        new = run('layer.fp', tc, None, tex, n)
        layer = int((store(under, old, 0) != store(under, new, 0)).any(1).sum())
        if layer or not k:
            print('layer different', layer)
        bad += layer
        if flat or shadow:
            print('round', k, 'different: color', flat, 'shadow', shadow, 'most', np.abs(old - new).max())
        bad += flat + shadow
    print(ROUNDS * n, 'pixels each, different:', bad)
    return bad > 0


sys.exit(main())
