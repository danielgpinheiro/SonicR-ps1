"""srconv: the course colours for a multiplying GPU (P12, plan D41).

The PC draws the track and the decorations ADD_SIGNED: texel + colour - 1/2, clamped. The GPU modulates: texel x
colour / 128. P09 sent the tinted colour itself, exact only for a mid-grey texel: Radical City's dark pages came out
grey and dull. Here:

- every vertex's colour is baked for the clear-weather tint: the GPU colour g (a multiple of 8, as the world
  expands the pack's 5 bits) whose modulate best matches the PC's clamped add over the texels of the faces that
  vertex belongs to (`gpu_colour`). A vertex of a rail takes the rail's texels, one of the road the road's: a value
  per part pooled both and gave the bright rails the dark road's gain (magenta rails);
- each part and decoration also keeps a value T per channel and texture variant (`fit_txm`: the T for which
  g = 128 + (c - 128) x 128 / T best matches the PC over its texels and colours). At load the console moves the baked
  colour by the weather's shift of the tint through T, and on the snow textures scales it by T(normal) / T(snow)
  (source/ps1/game/sr_course.c `tintBaked`). The T values go into one table of at most TXM_MAX entries (weighted
  k-means in log2; TXMT), each part, decoration and flat strip face keeping its index.

Not on Radiant Emerald: its colours are the renderer's own.
"""
import math

import course as C
import tex as T

FLAT_SPREAD = 16    # P02 / G1: a face is drawn flat when its four colours differ by <= 16 of 255
TXM_MAX = 224       # entries of a course's T table (224 keeps CRS3.PAK in the course arena)
SPLIT_MIN = 0.09    # a part splits when its vertices' log2 T differ by more than this (squared, summed)
TXM_ADD = 0x1D + 1  # the tint's add with no weather tint (sr_course.c sr_courseTint): what the colours are baked for


def clamp8(v):
    return 0 if v < 0 else 255 if v > 255 else v


def flat_face(c, p, f):
    """-> (is the strip face drawn flat, its four colours as bytes): the four colours differ by <= FLAT_SPREAD."""
    cols = [[clamp8(ch) for ch in p["verts"][i][3:6]] for i in f["vi"]]
    return (c["id"] != 5 and all(max(col[k] for col in cols) - min(col[k] for col in cols) <= FLAT_SPREAD
                                 for k in range(3)), cols)


def tinted(byte):
    """The byte the console tints from (the pack's 5 bits, mid-step) with the clear-weather add."""
    return clamp8((clamp8(byte) >> 3) * 8 + 4 + TXM_ADD)


class Texels:
    """Histograms (per channel, the 32 5-bit values) of the opaque source texels in a face's UV box, per variant."""

    def __init__(self, c, data):
        self.c, self.data, self.faces, self.pools = c, data, {}, {}

    def key(self, f, vi):
        return (f["page"], tuple(f["uv"]), vi)

    def face(self, f, vi):
        k = self.key(f, vi)
        if k not in self.faces:
            self.faces[k] = None
            try:
                img = T.Img.get(C.find(self.data, T.page_file(self.c["id"], f["page"], vi)))
            except (KeyError, IndexError, FileNotFoundError, TypeError):
                return None
            us, vs = [u for u, _ in f["uv"]], [v for _, v in f["uv"]]
            u0, u1, v0, v1 = min(us), max(us), min(vs), max(vs)
            hs, n = [[0] * 32 for _ in range(3)], 0
            for y in range(v0, min(v1, img.h - 1) + 1):
                row = y * img.w
                for x in range(u0, min(u1, img.w - 1) + 1):
                    p = img.px[row + x]
                    if p == T.KEY:
                        continue
                    for ch in range(3):
                        hs[ch][p[ch]] += 1
                    n += 1
            if n:
                self.faces[k] = hs
        return self.faces[k]

    def pool(self, faces, vi):
        """-> a Pool of the faces' texels (cached by the set of texture boxes)."""
        k = tuple(sorted({self.key(f, vi) for f in faces}))
        if k not in self.pools:
            hs = [[0] * 32 for _ in range(3)]
            for f in faces:
                h = self.face(f, vi)
                if h:
                    for ch in range(3):
                        for i in range(32):
                            hs[ch][i] += h[ch][i]
            self.pools[k] = [Pool(hs[ch]) for ch in range(3)]
        return self.pools[k]


class Pool:
    """One channel's texel histogram, with the PC's and the GPU's mean result."""

    def __init__(self, hist):
        self.ts = [((i << 3) | (i >> 2), h) for i, h in enumerate(hist) if h]  # 5-bit texels as 8-bit
        self.n = sum(h for _, h in self.ts)
        self.pcs, self.gpus = {}, {}

    def pc(self, cc):
        """mean of clamp(texel + cc - 128): the PC's ADD_SIGNED."""
        if cc not in self.pcs:
            self.pcs[cc] = sum(h * clamp8(t + cc - 128) for t, h in self.ts) / self.n
        return self.pcs[cc]

    def gpu(self, g):
        """mean of min(255, texel x g / 128): the GPU's modulate."""
        if g not in self.gpus:
            self.gpus[g] = sum(h * min(255, t * g // 128) for t, h in self.ts) / self.n
        return self.gpus[g]


def gpu_colour(pool, cc):
    """The GPU colour (0..248, a multiple of 8) whose modulate over the pool best matches the PC's add of cc;
    with no texels, cc itself (P09's rule)."""
    if not pool.n:
        return cc >> 3 << 3
    want = pool.pc(cc)
    return min(range(0, 256, 8), key=lambda g: (abs(pool.gpu(g) - want), abs(g - cc)))


def fit_txm(pool, cs):
    """The T for which the console's g = 128 + (c - 128) x 128 / T (sr_course.c: g floored to 8, the GPU's texel x
    g / 128 clipped at 255) best matches the PC's clamp(texel + c - 128) over this pool and these tinted colours
    {c: count}, least squares; ties (colours near 128 hardly depend on T) go to the plain mean."""
    if not pool.n or not cs:
        return 128

    def err(tv):
        r = (128 << 16) // tv
        return sum(k * (pool.pc(cc) - pool.gpu(clamp8(128 + (((cc - 128) * r) >> 16)) >> 3 << 3)) ** 2
                   for cc, k in cs.items())
    mean = max(16, min(255, round(sum(t * h for t, h in pool.ts) / pool.n)))
    best = min(range(16, 256, 8), key=err)
    es = {tv: err(tv) for tv in range(max(16, best - 7), min(255, best + 7) + 1)}
    es[mean] = err(mean)
    lo = min(es.values())
    return min((tv for tv, e in es.items() if e <= lo * 1.02 + 0.5), key=lambda tv: abs(math.log(tv / mean)))


def baked(tx, verts, faces, vi):
    """-> every vertex's 15-bit GPU colour for the clear-weather tint, from the texels of its own faces."""
    adj = [[] for _ in verts]
    for f in faces:
        for i in set(f["vi"]):
            adj[i].append(f)
    out = []
    for v, fs in zip(verts, adj):
        pools = tx.pool(fs, vi)
        g = [gpu_colour(pools[ch], tinted(v[3 + ch])) for ch in range(3)]
        out.append((g[0] >> 3) | (g[1] >> 3) << 5 | (g[2] >> 3) << 10)
    return out


def split2(xs):
    """Two groups of points (lists of floats), deterministic: seeds at the two farthest points (from the first's
    farthest), then a few 2-means rounds. -> labels 0 / 1 (all 0 when the points are close)."""
    def d2(a, b):
        return sum((p - q) ** 2 for p, q in zip(a, b))
    if len(xs) < 2:
        return [0] * len(xs)
    a = max(range(len(xs)), key=lambda i: (d2(xs[i], xs[0]), -i))
    b = max(range(len(xs)), key=lambda i: (d2(xs[i], xs[a]), -i))
    if d2(xs[a], xs[b]) < SPLIT_MIN:
        return [0] * len(xs)
    ca, cb = list(xs[a]), list(xs[b])
    lab = [0] * len(xs)
    for _ in range(6):
        lab = [0 if d2(x, ca) <= d2(x, cb) else 1 for x in xs]
        for want, cen in ((0, ca), (1, cb)):
            mem = [x for x, l in zip(xs, lab) if l == want]
            if mem:
                cen[:] = [sum(v) / len(mem) for v in zip(*mem)]
    return lab


def build(c, data):
    """-> {"tables": [[(r, g, b), ...] per variant], "pidx" (per part: its two entries (A, B)), "didx", "fidx"
    (a flat strip face takes its vertices' group of its part, 0 for faces not drawn flat), "prgb" (per part, its
    vertices' baked colours; bit 15 = the vertex maps through the part's entry B), "drgb" (per decoration, its source
    vertices' baked colours), "keys"}; None on Radiant Emerald.
    A track part holds road and rails: its vertices split in two groups by their own faces' T (2-means in log2 over
    every variant and channel), each group with its own entry, so the snow textures' ratio and the weather's shift
    follow what each vertex lights."""
    if c["id"] == 5:
        return None
    variants = T.variants(c["id"])
    tx = Texels(c, data)

    def key(faces, cols):
        cs = [{}, {}, {}]
        for col in cols:
            for ch in range(3):
                v = tinted(col[ch])
                cs[ch][v] = cs[ch].get(v, 0) + 1
        return tuple(tuple(fit_txm(p, cs[ch]) for ch, p in enumerate(tx.pool(faces, vi))) for vi in variants)

    def adjacency(verts, faces):
        adj = [[] for _ in verts]
        for f in faces:
            for i in set(f["vi"]):
                adj[i].append(f)
        return adj
    keys_p, groups = [], []
    for p in c["parts"]:
        adj = adjacency(p["verts"], p["faces"])
        loc = [[math.log2(t) for m in key(fs, [v[3:6]]) for t in m] if fs else None for v, fs in zip(p["verts"], adj)]
        idx = [i for i, x in enumerate(loc) if x is not None]
        lab = [0] * len(p["verts"])
        for i, l in zip(idx, split2([loc[i] for i in idx])):
            lab[i] = l
        ks = []
        for g in (0, 1):
            fs = {id(f): f for i, l in enumerate(lab) if l == g for f in adj[i]}
            ks.append(key(list(fs.values()), [v[3:6] for v, l in zip(p["verts"], lab) if l == g])
                      if fs else None)
        if ks[1] is None:
            ks[1] = ks[0]
        if ks[0] is None:
            ks[0] = ks[1] if ks[1] is not None else key(p["faces"], [v[3:6] for v in p["verts"]])
            ks[1] = ks[1] if ks[1] is not None else ks[0]
        keys_p.append(ks)
        groups.append(lab)
    keys_d = [key(d["faces"], [v[3:6] for v in d["verts"]]) for d in c["decs"]]
    keys_f = []
    for p, ks, lab in zip(c["parts"], keys_p, groups):
        for f in p["faces"]:
            if flat_face(c, p, f)[0]:
                keys_f.append(ks[1] if sum(lab[i] for i in f["vi"]) * 2 > len(f["vi"]) else ks[0])
            else:
                keys_f.append(None)
    pts = {}
    for k in [k for ks in keys_p for k in ks] + keys_d + keys_f:
        if k is not None:
            pts[k] = pts.get(k, 0) + 1
    cents, assign = vq(pts, TXM_MAX)
    tables = [[tuple(min(255, max(16, round(2 ** cv[3 * vi + ch]))) for ch in range(3)) for cv in cents]
              for vi in range(len(variants))]
    prgb = []
    for p, lab in zip(c["parts"], groups):
        b = baked(tx, p["verts"], p["faces"], variants[0])
        prgb.append([w | (0x8000 if l else 0) for w, l in zip(b, lab)])
    return {"tables": tables, "pidx": [(assign[a], assign[b]) for a, b in keys_p],
            "didx": [assign[k] for k in keys_d],
            "fidx": [assign[k] if k is not None else 0 for k in keys_f], "keys": len(pts),
            "prgb": prgb, "drgb": [baked(tx, d["verts"], d["faces"], variants[0]) for d in c["decs"]]}


def vq(pts, kmax, rounds=10):
    """Weighted k-means in log2 of {key: count} (key = per-variant (r, g, b) tuples) to at most kmax centroids;
    deterministic: seeds by weighted farthest-first from the heaviest key. -> (centroids, {key: index})."""
    keys = sorted(pts)
    xs = [[math.log2(v) for m in k for v in m] for k in keys]
    ws = [pts[k] for k in keys]
    if len(keys) <= kmax:
        return xs, {k: i for i, k in enumerate(keys)}

    def d2(a, b):
        return sum((p - q) ** 2 for p, q in zip(a, b))
    first = max(range(len(keys)), key=lambda i: (ws[i], -i))
    cents = [list(xs[first])]
    near = [d2(x, cents[0]) for x in xs]
    while len(cents) < kmax:
        i = max(range(len(keys)), key=lambda j: (ws[j] * near[j], -j))
        cents.append(list(xs[i]))
        near = [min(nd, d2(x, cents[-1])) for nd, x in zip(near, xs)]
    for _ in range(rounds):
        lab = [min(range(len(cents)), key=lambda c: d2(x, cents[c])) for x in xs]
        sums = [[0.0] * len(xs[0]) for _ in cents]
        wsum = [0] * len(cents)
        for x, w, l in zip(xs, ws, lab):
            wsum[l] += w
            for j, v in enumerate(x):
                sums[l][j] += w * v
        cents = [[v / wsum[c] for v in sums[c]] if wsum[c] else cents[c] for c in range(len(cents))]
    lab = [min(range(len(cents)), key=lambda c: d2(x, cents[c])) for x in xs]
    return cents, {k: l for k, l in zip(keys, lab)}
