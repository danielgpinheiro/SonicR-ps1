#!/usr/bin/env python3
"""GPU drawing time of one ordering table, priced with psx-spx's measured timings (P04 E2).

    gpu_time.py RUN.ram HEAD [--gpu v0|v2] [--base 0x80000000]

HEAD is the chain's first node (an ordering table's last entry, & 0xffffff); the walk follows the link words of a
2 MiB RAM dump to the end marker 0xffffff. Polygons are priced with `time = setup + rows * per_row + pixels *
per_pixel` from PS1/third_party/psx-spx.github.io/docs/ps1/gpu/drawing-timings.md (CPU cycles, measured on v0
SCPH-1000 and v2 SCPH-1001/7001 consoles by nugget's gpu-timing test). That table has no row for a textured
gouraud polygon with an uncached 4- or 8-bit texture, so two bounds are printed:

    low   textured gouraud, cached           (every texel already in the texture cache)
    high  that setup plus the uncached CLUT-texture setup difference, the uncached per-row and per-pixel figures

Real frames fall between: a magnified texture (near road) hits the cache, a minified one (far facades) misses.
Rows and pixels are clipped to the 320x240 drawing area psyqo sets at each flip; a polygon outside it pays setup plus
one cycle per row it would cover (psx-spx: 0.7 to 1.3). Prints both bounds, the split per kind, and the frame's share
of a 30 fps frame (1,128,960 cycles) and a 60 fps one.
"""
import struct
import sys

args = [a for a in sys.argv[1:] if not a.startswith('--')]
opts = sys.argv[1:]
gpu = opts[opts.index('--gpu') + 1] if '--gpu' in opts else 'v2'
base = int(opts[opts.index('--base') + 1], 0) if '--base' in opts else 0x80000000
ram = open(args[0], 'rb').read()
head = int(args[1], 0) & 0x7FFFFC

# (setup, per_row, per_pixel), drawing-timings.md
T = {
    'v0': {
        'tri flat': (50, 6, 0.51), 'tri gouraud': (200, 6, 1.02), 'tri tex cached': (130, 6, 1.02),
        'tri texg cached': (295, 6, 1.02), 'tri tex4 unc': (170, 7, 1.85), 'tri tex8 unc': (380, 7, 2.67),
        'tri tex15 unc': (130, 6, 4.33),
        'quad flat': (50, 12, 0.51), 'quad gouraud': (335, 12, 1.02), 'quad tex cached': (215, 12, 1.02),
        'quad texg cached': (465, 12, 1.02), 'quad tex4 unc': (220, 13, 1.86), 'quad tex8 unc': (460, 13, 2.68),
        'quad tex15 unc': (215, 11, 4.33), 'fill': (30, 7, 0.06),
    },
    'v2': {
        'tri flat': (50, 2, 0.52), 'tri gouraud': (200, 2, 1.01), 'tri tex cached': (130, 2, 1.01),
        'tri texg cached': (295, 2, 1.00), 'tri tex4 unc': (170, 6, 1.62), 'tri tex8 unc': (420, 5, 2.25),
        'tri tex15 unc': (130, 4, 3.48),
        'quad flat': (50, 5, 0.53), 'quad gouraud': (335, 3, 1.02), 'quad tex cached': (215, 3, 1.02),
        'quad texg cached': (495, 4, 1.01), 'quad tex4 unc': (220, 9, 1.69), 'quad tex8 unc': (470, 9, 2.31),
        'quad tex15 unc': (215, 9, 3.49), 'fill': (10, 5, 0.08),
    },
}[gpu]
AREA = (0, 0, 319, 239)


def word(addr):
    off = (addr - base) & 0x7FFFFF
    return struct.unpack_from('<I', ram, off)[0] if off + 4 <= len(ram) else 0


words, node, nodes, seen = [], head, 0, set()
while nodes < 400000 and node not in seen:
    seen.add(node)
    h = word(0x80000000 | node)
    words += [word(0x80000000 | node + 4 + 4 * i) for i in range(h >> 24)]
    nodes += 1
    if (h & 0xFFFFFF) == 0xFFFFFF:
        break
    node = h & 0x7FFFFC


def s11(v):
    v &= 0x7FF
    return v - 0x800 if v & 0x400 else v


def xy(w):
    return (s11(w), s11(w >> 16))


def clip(p):
    return (min(max(p[0], AREA[0]), AREA[2]), min(max(p[1], AREA[1]), AREA[3]))


def area(a, b, c):
    a, b, c = clip(a), clip(b), clip(c)
    return abs((b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1])) / 2


def rows(ps):
    ys = [p[1] for p in ps]
    lo, hi = max(min(ys), AREA[1]), min(max(ys), AREA[3] + 1)
    return max(0, hi - lo), max(ys) - min(ys)


cost = {'low': {}, 'high': {}}
count, pixels, prims = {}, 0, 0
i = 0
while i < len(words):
    op = words[i] >> 24
    if 0x20 <= op <= 0x3F:
        quad, tex, shaded, semi = bool(op & 8), bool(op & 4), bool(op & 0x10), bool(op & 2)
        nv = 4 if quad else 3
        wpv = (2 if shaded else 1) + tex
        n = nv * wpv + (0 if shaded else 1)
        vs, uvs = [], []
        for k in range(nv):
            vb = i + k * wpv + 1 if shaded else i + 1 + k * wpv
            vs.append(xy(words[vb]))
            if tex:
                uvs.append(words[vb + 1])
        px = area(vs[0], vs[1], vs[2]) + (area(vs[1], vs[2], vs[3]) if quad else 0)
        r, full = rows(vs)
        kind = 'quad' if quad else 'tri'
        depth = ((uvs[1] >> 16) >> 7) & 3 if tex else 0
        if tex and shaded:
            lo = T[kind + ' texg cached']
            unc = T[kind + ' tex%d unc' % (4, 8, 15, 15)[depth]]
            hi = (lo[0] + unc[0] - T[kind + ' tex cached'][0], unc[1] + (lo[1] - T[kind + ' tex cached'][1]), unc[2])
        elif tex:
            lo, hi = T[kind + ' tex cached'], T[kind + ' tex%d unc' % (4, 8, 15, 15)[depth]]
        else:
            lo = hi = T[kind + (' gouraud' if shaded else ' flat')]
        label = kind + (' tex' if tex else '') + (' gouraud' if shaded else '') + (' semi' if semi else '')
        for b, t in (('low', lo), ('high', hi)):
            c = t[0] + (r * t[1] + px * t[2] if r else full * 1.0)
            cost[b][label] = cost[b].get(label, 0) + c
        count[label] = count.get(label, 0) + 1
        pixels += px
        prims += 1
        i += n
        continue
    if op == 0x02:
        w, h = words[i + 2] & 0x3FF, (words[i + 2] >> 16) & 0x1FF
        t = T['fill']
        for b in cost:
            cost[b]['fill'] = cost[b].get('fill', 0) + t[0] + h * t[1] + w * h * t[2]
        i += 3
        continue
    i += 1

FRAME30, FRAME60 = 1128960, 564480
print('chain: %d nodes, %d words, %d polygons, %.0f px (overdraw %.2f of 320x240), GPU %s' % (
    nodes, len(words), prims, pixels, pixels / 76800, gpu))
for b in ('low', 'high'):
    tot = sum(cost[b].values())
    print('%-4s %8.0f cycles = %5.1f hblanks = %4.1f %% of a 30 fps frame (%4.1f %% at 60)' % (
        b, tot, tot / 2154.5, 100 * tot / FRAME30, 100 * tot / FRAME60))
    for k, v in sorted(cost[b].items(), key=lambda kv: -kv[1]):
        print('       %-24s %5d prims %8.0f cycles (%.0f each)' % (k, count.get(k, 1), v, v / count.get(k, 1)))
