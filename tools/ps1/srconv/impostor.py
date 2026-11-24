"""srconv: impostors for far whole decorations (P05d, plan D22): build-time pictures drawn as one quad.

    python3 -I tools/ps1/srconv/impostor.py report [COURSE ...] [--y 40] [--cam FILE] [--out build/ps1data]
    python3 -I tools/ps1/srconv/impostor.py pairs COURSE --png DIR [--n 6]    mesh / impostor pictures (scratch only)

A candidate is a whole static decoration: not a piece of a large one (DCLU), not rotating (flags bit 0). Its views are
drawn on the host from the CONVERTED packs with preview.py's rasteriser (the console's texel, CLUT, key and colour
rules): NV (8) yaw views, the eye at k 45 degrees from +z toward +x around the decoration (the runtime picks the
nearest direction from the decoration to the eye: `sector`, world.cpp's integer rule), at the decoration's median
elevation seen from the lap's camera path.

Sizes. A view is drawn with the decoration's cull centre in the middle of a square of S pixels spanning twice its
farthest vertex ("reach"; the pack's radius is about 1.4 times larger on most), S = that span on screen at the switch
depth, capped at CAP (32): the picture is drawn at the depth D = 2 reach 256 / S and the runtime scales it by D / cz.
The switch depth of a decoration is max(Y % of the far distance, the depth where its largest side ("extent") is
SWITCH_PX (48) pixels), so a large decoration switches later and is magnified at most 48 / 32 times. Each view is
cropped to its opaque texels.

Views are merged when they look alike (mean texel difference under MERGE over the union of opaque texels, a texel
opaque in one view and not the other counting 31): one view when all match the first, NV / 2 when the opposite ones
match, else NV (with 4 views a view could be 45 degrees off and looked too narrow or wide against the mesh).

The report ranks the candidates by the lap's payoff (faces skipped a frame, summed over the camera path) per texel
and fills one 4-bit slot (256 x 256 texels; plan D22): what the set covers of the far whole-decoration faces. `build`
(srconv all, courses with build/ps1data/CAMn.BIN) makes that set and its pack sections and uploads.
"""
import math
import os
import struct
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import preview  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
CAP = 32            # largest view side in texels
SWITCH_PX = 48      # a decoration switches no nearer than where its sphere is this many pixels across
MERGE = 3.0         # mean texel difference (0..31 per channel) under which two views are the same
SLOT_TEXELS = 256 * 256
NV = 8              # yaw views drawn per decoration (4: 90-degree sectors, 8: 45-degree)
HYST = 5            # % of the far distance: the runtime switches back to the mesh this much nearer


# ---------------------------------------------------------------- camera path
def cams(path):
    """CAMn.BIN (tools/ps1/campath.py) -> [(x, y, z, m[9], farClip)]."""
    b = open(path, "rb").read()
    if b[:4] != b"SRCM":
        raise ValueError(f"{path}: not a camera path")
    n = struct.unpack_from("<I", b, 4)[0]
    out = []
    for i in range(n):
        r = struct.unpack_from("<iii9hH", b, 16 + 32 * i)
        out.append((r[0], r[1], r[2], r[3:12], r[12]))
    return out


def cam_file(cid):
    for p in (f"build/ps1data/CAM{cid}.BIN", f"build/occl/CAM{cid}.BIN"):
        if os.path.exists(os.path.join(ROOT, p)):
            return os.path.join(ROOT, p)
    return None


def far8(farclip, pct=60):
    return farclip * 8 * pct // 100


def visible(m, far, dx, dy, dz, r):
    """world.cpp objectVisible (world units): the sphere against the far distance, the eye and the screen."""
    cx = (m[0] * dx + m[2] * dz) >> 12
    cy = (m[3] * dx + m[4] * dy + m[5] * dz) >> 12
    cz = (m[6] * dx + m[7] * dy + m[8] * dz) >> 12
    if cz - r > far or cz < -r:
        return None
    if 256 * (cx - r) > 159 * cz or 256 * (cx + r) < -160 * cz:
        return None
    if -256 * (cy + r) > 119 * cz or 256 * (cy - r) > 120 * cz:
        return None
    return cz


# ---------------------------------------------------------------- candidates
def candidates(c):
    """-> [(deco index, record)] of the whole static decorations. Each record gains "reach" (the farthest vertex from
    the cull centre: the picture's half-width; the pack's radius is about 1.4 times larger on most, smaller on a few)
    and "extent" (the largest side of the vertices' box: what the switch rule measures)."""
    out = []
    # P12c (plan D44): a ring door's decoration changes its texture when it opens: never a picture
    doors = {f["face"] for f in c.get("DORF", ()) if f["deco"]}
    for i, d in enumerate(c["DECO"]):
        if d["radius"] == 0xFFFF or d["flags"] & 1 or d["ccount"]:
            continue
        if any(d["ffirst"] <= k < d["ffirst"] + d["ntris"] + d["nquads"] for k in doors):
            continue
        if "reach" not in d:
            vs = c["DVTX"][d["vfirst"]:d["vfirst"] + d["vcount"]]
            ctr = (d["px"] - d["kx"], d["py"] - d["ky"], d["pz"] - d["kz"])
            d["reach"] = int(math.ceil(max(math.dist((v["x"], v["y"], v["z"]), ctr) for v in vs))) + 1
            d["extent"] = max(max(v[k] for v in vs) - min(v[k] for v in vs) for k in "xyz")
        out.append((i, d))
    return out


def switch_depth(d, far, y):
    """Y % of the far distance, or farther when the decoration is larger than SWITCH_PX on screen there."""
    return max(far * y // 100, (d["extent"] * 256 + SWITCH_PX - 1) // SWITCH_PX)


def payoff(c, rows, y, pct=60):
    """Per candidate: faces skipped summed over the path's frames, frames active, median elevation (radians) of the
    eye -> decoration direction while active. Also per frame: whole-decoration faces in view past Y % (the target)."""
    cand = candidates(c)
    acc = {i: [0, 0, []] for i, _ in cand}
    per_frame = []
    for (x, yy, z, m, fc) in rows:
        far = far8(fc, pct)
        cull = far * 9 // 10 + 1
        target = 0
        for i, d in cand:
            dx, dy, dz = d["px"] - x, d["py"] - yy, d["pz"] - z
            cz = visible(m, cull, dx, dy, dz, d["radius"])
            if cz is None:
                continue
            nf = d["ntris"] + d["nquads"]
            if cz >= far * y // 100:
                target += nf
            if cz >= switch_depth(d, far, y):
                a = acc[i]
                a[0] += nf
                a[1] += 1
                if a[1] % 4 == 1:
                    a[2].append(math.atan2(-dy, math.hypot(dx, dz)))  # eye above -> positive (looking down)
        per_frame.append(target)
    out = {}
    for i, (f, n, el) in acc.items():
        el.sort()
        out[i] = (f, n, el[len(el) // 2] if el else 0.15)
    return out, per_frame


# ---------------------------------------------------------------- views
def view_rows(yaw_k, elev):
    """View matrix rows (floats) of an eye at yaw sector k of NV (the eye at angle k 360 / NV from +z toward +x
    around the decoration: with 8, k = 0 +z, 2 +x, 4 -z, 6 -x) looking at it from `elev` radians above. Matches
    the game's rows: x horizontal, y up, z forward."""
    a = 2 * math.pi * yaw_k / NV
    ex, ez = math.sin(a), math.cos(a)                    # eye direction from the decoration (horizontal)
    ce, se = math.cos(elev), math.sin(elev)
    f = (-ex * ce, -se, -ez * ce)                        # forward: toward the decoration, down by elev
    h = math.hypot(f[0], f[2])
    xr = (f[2] / h, 0.0, -f[0] / h)                      # x row: horizontal, x0 z2 - x2 z0 > 0 as the game's rows
    yr = (f[1] * xr[2] - f[2] * xr[1], f[2] * xr[0] - f[0] * xr[2], f[0] * xr[1] - f[1] * xr[0])
    if yr[1] < 0:
        yr = tuple(-v for v in yr)
    return xr, yr, f


def deco_faces(c, d):
    dv = c["DVTX"]
    vs = dv[d["vfirst"]:d["vfirst"] + d["vcount"]]
    verts = [(d["kx"] + v["x"], d["ky"] + v["y"], d["kz"] + v["z"]) for v in vs]
    cols = [preview.rgb(v["rgb"]) for v in vs]
    out = []
    for f in c["DFAC"][d["ffirst"]:d["ffirst"] + d["ntris"] + d["nquads"]]:
        idx = [f[f"i{k}"] | ((f["hi"] >> k) & 1) << 8 for k in range(4)]
        n = 4 if f["flags"] & 0x80 else 3
        out.append(([verts[i] for i in idx[:n]], [cols[i] for i in idx[:n]], c["TREF"][f["tref"]]))
    return out


def side(d, zs):
    """View side S (texels) and picture depth D for a decoration switching at depth zs: the square spans 2 x reach
    world units, at most CAP texels."""
    px = 2 * d["reach"] * 256 / zs
    s = max(4, min(CAP, int(math.ceil(px))))
    s += s & 1
    return s, 2 * d["reach"] * 256 / s


def render_view(c, vram, d, k, elev, s, depth):
    """-> s x s list of 15-bit (r, g, b) or None (transparent): the decoration seen from sector k."""
    xr, yr, zr = view_rows(k, elev)
    ctr = (d["px"], d["py"], d["pz"])
    eye = tuple(ctr[i] - zr[i] * depth for i in range(3))
    tris = []
    for verts, cols, t in deco_faces(c, d):
        pts = []
        for (x, y, z) in verts:
            dx, dy, dz = x - eye[0], y - eye[1], z - eye[2]
            cx = xr[0] * dx + xr[1] * dy + xr[2] * dz
            cy = yr[0] * dx + yr[1] * dy + yr[2] * dz
            cz = zr[0] * dx + zr[1] * dy + zr[2] * dz
            if cz <= 1:
                break
            pts.append((160 + 256 * cx / cz, 120 - 256 * cy / cz, cz))
        else:
            uv = [(t[f"u{q}"], t[f"v{q}"]) for q in range(4)]
            zavg = sum(p[2] for p in pts) / len(pts)
            for a, b, e in ((0, 1, 2), (0, 2, 3))[:len(pts) - 2]:
                tris.append((zavg, [pts[a], pts[b], pts[e]], [uv[a], uv[b], uv[e]], [cols[a], cols[b], cols[e]], t))
    tris.sort(key=lambda r: -r[0])
    fb = [None] * (preview.W * preview.H)
    cache = {}
    for _z, p, uv, col, t in tris:
        preview.raster(fb, p, uv, col, t, vram, cache, 0.0)
    x0, y0 = 160 - s // 2, 120 - s // 2
    return [(lambda o: None if o is None else (o[0] >> 3, o[1] >> 3, o[2] >> 3))(fb[(y0 + j) * preview.W + x0 + i])
            for j in range(s) for i in range(s)]


def diff(a, b):
    n = tot = 0
    for p, q in zip(a, b):
        if p is None and q is None:
            continue
        n += 1
        tot += 31 if (p is None) != (q is None) else (abs(p[0] - q[0]) + abs(p[1] - q[1]) + abs(p[2] - q[2])) / 3
    return tot / n if n else 0.0


def crop(img, s):
    xs = [i % s for i, p in enumerate(img) if p is not None]
    ys = [i // s for i, p in enumerate(img) if p is not None]
    if not xs:
        return (0, 0, 0, 0)
    return (min(xs), min(ys), max(xs) - min(xs) + 1, max(ys) - min(ys) + 1)


def views(c, vram, d, elev, zs):
    """-> (side, depth, kept views [(sector list, image, crop)])."""
    s, depth = side(d, zs)
    imgs = [render_view(c, vram, d, k, elev, s, depth) for k in range(NV)]
    h = NV // 2
    if all(diff(imgs[0], imgs[k]) < MERGE for k in range(1, NV)):
        groups = [list(range(NV))]
    elif all(diff(imgs[k], imgs[k + h]) < MERGE for k in range(h)):
        groups = [[k, k + h] for k in range(h)]
    else:
        groups = [[k] for k in range(NV)]
    return s, depth, [(g, imgs[g[0]], crop(imgs[g[0]], s)) for g in groups]


# ---------------------------------------------------------------- build (srconv.convert)
Y_BUILD = 40        # the switch share of the far distance the pictures are sized for (plan: default 40)
ELEV = (-0.2, 0.35)  # the elevation a view is drawn at, clamped (radians)


def shelf(items, size=256):
    """Shelf packing of (w, h) items in a size x size page -> positions in the items' order, or None."""
    order = sorted(range(len(items)), key=lambda i: (-items[i][1], -items[i][0]))
    pos = [None] * len(items)
    x = y = rh = 0
    for i in order:
        w, h = items[i]
        if x + w > size:
            x, y, rh = 0, y + rh, 0
        if y + h > size:
            return None
        pos[i] = (x, y)
        x += w
        rh = max(rh, h)
    return pos


def course_dict(blob):
    import formats as F
    _h, s = F.parse(blob)
    return {k: (F.unpack_many(r, s[k]) if r else s[k]) for k, r, _d in F.SECTIONS[F.KIND_COURSE] if k in s}


def build(course_blob, vrams, lay, rows, log=print):
    """The impostors of one course: course_blob = its pack without them, vrams = the simulated VRAM of each texture
    variant, rows = the lap's camera path. -> dict with the course sections and, per variant, the uploads (page rect,
    CLUTs), or None when the layout has no free slot."""
    import formats as F
    import tex as T
    if not lay.get("imp"):
        log("   impostors: no free VRAM slot")
        return None
    c = course_dict(course_blob)
    cand = dict(candidates(c))
    pay, _per_frame = payoff(c, rows, Y_BUILD)
    far = far8(1023)
    ranked = []
    for i, d in cand.items():
        f, n, el = pay[i]
        if f == 0:
            continue
        el = min(ELEV[1], max(ELEV[0], el))
        s, depth, vs = views(c, vrams[0], d, el, switch_depth(d, far, Y_BUILD))
        if any(cr[2] == 0 for _g, _im, cr in vs):
            continue
        tex = sum(cr[2] * cr[3] for _g, _im, cr in vs)
        ranked.append((-f / tex, i, el, s, depth, vs))
    ranked.sort()
    spots = lay["clut16_spots"]
    chosen, items = [], []
    for _r, i, el, s, depth, vs in ranked:
        if len(chosen) == min(len(spots), 255):
            break
        trial = items + [(cr[2], cr[3]) for _g, _im, cr in vs]
        if shelf(trial) is None:
            continue
        items = trial
        chosen.append((i, el, s, depth, vs))
    chosen.sort(key=lambda t: t[0])  # decoration order; the views' places follow it
    items = [(cr[2], cr[3]) for _i, _el, _s, _d, vs in chosen for _g, _im, cr in vs]
    pos = shelf(items)
    assert pos is not None
    (px, py) = lay["imp"]["xy"]
    imps, impv = [], []
    idx_of = [0xFF] * len(c["DECO"])
    k = 0
    for n, (i, el, s, depth, vs) in enumerate(chosen):
        d = cand[i]
        idx_of[i] = n
        cx, cy = spots[n]
        imps.append({"deco": i, "zx": min(0xFFFF, (d["extent"] * 256 + SWITCH_PX - 1) // SWITCH_PX),
                     "depth": min(0xFFFF, int(round(depth))), "clut": T.clut_word(cx, cy), "vfirst": len(impv),
                     "nviews": len(vs)})
        for _g, _im, (x0, y0, w, h) in vs:
            u, v = pos[k]
            impv.append({"u": u, "v": v, "w": w, "h": h, "ox": x0 - s // 2, "oy": y0 - s // 2})
            k += 1
    rows_used = max((p[1] + it[1] for p, it in zip(pos, items)), default=0)
    # texels and CLUTs per variant (the same crops; each variant's own colours)
    ups = []
    for vi, vram in enumerate(vrams):
        texels = [0] * (256 * rows_used)
        cluts = []
        k = 0
        for n, (i, el, s, depth, vs) in enumerate(chosen):
            d = cand[i]
            pics = []
            for g, im, (x0, y0, w, h) in vs:
                if vi:
                    im = render_view(c, vram, d, g[0], el, s, depth)
                pics.append([im[(y0 + j) * s + x0 + q] for j in range(h) for q in range(w)])
            flat = [T.KEY if p is None else (p if p != T.KEY else (0, 30, 0)) for pic in pics for p in pic]
            pal, idx, _mean, _p99, hk = T.quantise(flat, 16)
            o = 0
            for (_g, _im, (x0, y0, w, h)) in vs:
                u, v = pos[k]
                for j in range(h):
                    texels[(v + j) * 256 + u:(v + j) * 256 + u + w] = idx[o + j * w:o + (j + 1) * w]
                o += w * h
                k += 1
            cluts.append((spots[n], [T.word(pal[j], hk, j) for j in range(len(pal))] + [0] * (16 - len(pal))))
        ups.append({"page": (px, py, 64, rows_used, T.pack_texels(texels, 4)) if rows_used else None,
                    "cluts": cluts})
    secs = [("IMPI", F.pack_rec("ImpInfo", tpage=T.tpage_word(px, py, 4), count=len(imps), x=px, y=py)),
            ("IMPO", F.pack_many("Impostor", imps)), ("IMPV", F.pack_many("ImpView", impv)),
            ("IMPX", bytes(idx_of) + b"\xff" * (-len(idx_of) % 4))]
    nv = [im["nviews"] for im in imps]
    log(f"   impostors: {len(imps)} of {len(cand)} candidates ({len(ranked)} past their switch on the lap), views "
        f"1/{NV // 2}/{NV} = {nv.count(1)}/{nv.count(NV // 2)}/{nv.count(NV)}, {sum(w * h for w, h in items)} texels in "
        f"{rows_used} rows of the page at {(px, py)}, course sections {sum(len(b) for _s, b in secs)} B")
    return {"secs": secs, "ups": ups, "count": len(imps)}


def apply(ups, imp_variant):
    """Add one variant's impostor uploads to tex.tex_uploads' list: the page rect, and the CLUTs written into the
    two CLUT-strip rects (its last two entries, whose halfword lists are changed in place)."""
    strips = ups[-2:]
    if imp_variant["page"]:
        ups.insert(len(ups) - 2, imp_variant["page"])
    for (x, y), words in imp_variant["cluts"]:
        for rx, ry, rw, rh, data in strips:
            if rx <= x and x + 16 <= rx + rw and ry <= y < ry + rh:
                o = (y - ry) * rw + (x - rx)
                if any(data[o:o + 16]):
                    raise ValueError(f"impostor CLUT at {(x, y)} overlaps a used one")
                data[o:o + 16] = words
                break
        else:
            raise ValueError(f"impostor CLUT at {(x, y)} outside the CLUT strip")


# ---------------------------------------------------------------- runtime model and pictures
def sector(ex, ez):
    """The eye's yaw sector around a decoration from (eye - decoration), world.cpp's integer rule: the nearest of NV
    directions (8: boundaries at tan 22.5 degrees ~ 106 / 256)."""
    ax, az = abs(ex), abs(ez)
    if NV == 4:
        if az >= ax:
            return 0 if ez > 0 else 2
        return 1 if ex > 0 else 3
    if 256 * ax <= 106 * az:
        return 0 if ez > 0 else 4
    if 256 * az <= 106 * ax:
        return 2 if ex > 0 else 6
    if ex > 0:
        return 1 if ez > 0 else 3
    return 7 if ez > 0 else 5


def quad(imp, views_, m, eye, d):
    """The runtime's impostor quad (world.cpp drawImpostor's arithmetic, floats): -> (x0, y0, x1, y1, view) or None."""
    dx, dy, dz = d["px"] - eye[0], d["py"] - eye[1], d["pz"] - eye[2]
    cx = (m[0] * dx + m[2] * dz) >> 12
    cy = (m[3] * dx + m[4] * dy + m[5] * dz) >> 12
    cz = (m[6] * dx + m[7] * dy + m[8] * dz) >> 12
    if cz <= 0:
        return None
    v = views_[imp["vfirst"] + sector(-dx, -dz) % imp["nviews"]]
    k = imp["depth"] / cz
    sx, sy = 160 + 256 * cx / cz, 120 - 256 * cy / cz
    return (sx + v["ox"] * k, sy + v["oy"] * k, sx + (v["ox"] + v["w"]) * k, sy + (v["oy"] + v["h"]) * k, v, cz)


def pairs(cid, out, png_dir, n=6):
    """Mesh (left) against impostor (right) for n decorations, at the first lap frame past each one's switch, 4 x
    zoom around the decoration: build/ps1data packs, the camera path. Game pixels: scratch only, delete after."""
    import check
    blob = open(os.path.join(out, f"CRS{cid}.PAK"), "rb").read()
    c = course_dict(blob)
    vram = check.vram_from([open(os.path.join(out, f"TEX{cid}N.PAK"), "rb").read()])
    rows = cams(os.path.join(out, f"CAM{cid}.BIN"))
    info = c["IMPI"][0]
    far = far8(1023)
    imps = sorted(c["IMPO"], key=lambda r: -(c["DECO"][r["deco"]]["ntris"] + c["DECO"][r["deco"]]["nquads"]))
    tiles = []
    for imp in imps:
        if len(tiles) == n:
            break
        d = c["DECO"][imp["deco"]]
        zs = max(imp["zx"], far * Y_BUILD // 100)
        for (x, y, z, m, fc) in rows:
            cz = visible(m, far * 9 // 10, d["px"] - x, d["py"] - y, d["pz"] - z, d["radius"])
            if cz is not None and zs <= cz <= zs * 23 // 20:
                break
        else:
            continue
        eye = (x, y, z)
        q = quad(imp, c["IMPV"], m, eye, d)
        # mesh
        fb = [None] * (preview.W * preview.H)
        tris = []
        for verts, cols, t in deco_faces(c, d):
            pts = []
            for (vx, vy, vz) in verts:
                dx, dy, dz = vx - x, vy - y, vz - z
                ccx = (m[0] * dx + m[2] * dz) >> 12
                ccy = (m[3] * dx + m[4] * dy + m[5] * dz) >> 12
                ccz = (m[6] * dx + m[7] * dy + m[8] * dz) >> 12
                pts.append((160 + 256 * ccx / ccz, 120 - 256 * ccy / ccz, ccz))
            uv = [(t[f"u{k}"], t[f"v{k}"]) for k in range(4)]
            zavg = sum(p[2] for p in pts) / len(pts)
            for a, b, e in ((0, 1, 2), (0, 2, 3))[:len(pts) - 2]:
                tris.append((zavg, [pts[a], pts[b], pts[e]], [uv[a], uv[b], uv[e]], [cols[a], cols[b], cols[e]], t))
        tris.sort(key=lambda r: -r[0])
        cache = {}
        for _z, p, uv, col, t in tris:
            preview.raster(fb, p, uv, col, t, vram, cache, 0.0)
        # impostor
        fi = [None] * (preview.W * preview.H)
        x0, y0, x1, y1, v, _cz = q
        tp = info["tpage"]
        for yy in range(max(0, int(y0)), min(preview.H, int(math.ceil(y1)))):
            for xx in range(max(0, int(x0)), min(preview.W, int(math.ceil(x1)))):
                u = v["u"] + min(v["w"] - 1, int((xx + 0.5 - x0) / (x1 - x0) * v["w"]))
                w = v["v"] + min(v["h"] - 1, int((yy + 0.5 - y0) / (y1 - y0) * v["h"]))
                word = check.sample(vram, tp, imp["clut"], u, w)
                if word:
                    fi[yy * preview.W + xx] = ((word & 31) * 8, ((word >> 5) & 31) * 8, ((word >> 10) & 31) * 8)
        cxs, cys = int((x0 + x1) / 2), int((y0 + y1) / 2)
        tiles.append((fb, fi, cxs, cys))
    Z, R = 4, 32
    cw = 2 * R * Z
    W, H = 2 * cw + 8, len(tiles) * (cw + 4)
    px = [(255, 0, 255)] * (W * H)
    for r, (fb, fi, cxs, cys) in enumerate(tiles):
        for side_, img in enumerate((fb, fi)):
            for j in range(2 * R):
                for i in range(2 * R):
                    X, Yp = cxs - R + i, cys - R + j
                    p = img[Yp * preview.W + X] if 0 <= X < preview.W and 0 <= Yp < preview.H else None
                    col = (70, 80, 90) if p is None else p
                    for a in range(Z):
                        base = (r * (cw + 4) + j * Z + a) * W + side_ * (cw + 8) + i * Z
                        px[base:base + Z] = [col] * Z
    path = os.path.join(png_dir, f"impostor_pairs_{cid}.png")
    preview.png(path, W, H, px)
    print(f"pairs: {len(tiles)} decorations -> {path}")


# ---------------------------------------------------------------- report
def report(cid, y, out, cam):
    c, vram = preview.load(out, cid, 0)
    cam = cam or cam_file(cid)
    cand = dict(candidates(c))
    if cam:
        rows = cams(cam)
        pay, per_frame = payoff(c, rows, y)
        nfr = len(rows)
    else:  # no camera path: faces x radius, elevation 0.15
        pay = {i: ((d["ntris"] + d["nquads"]) * d["radius"], 1, 0.15) for i, d in cand.items()}
        per_frame, nfr = [], 0
    far = far8(1023)
    sets = []
    for i, d in cand.items():
        f, n, el = pay[i]
        if f == 0:
            continue
        s, depth, vs = views(c, vram, d, el, switch_depth(d, far, y))
        tex = sum(cr[2] * cr[3] for _g, _im, cr in vs)
        sets.append((f / max(1, tex), i, f, n, len(vs), tex, s))
    sets.sort(reverse=True)
    used = got = 0
    chosen = []
    for _r, i, f, n, nv, tex, s in sets:
        if used + tex > SLOT_TEXELS * 0.9:   # shelf packing slack
            continue
        used += tex
        got += f
        chosen.append(i)
    allf = sum(t[2] for t in sets)
    nv = [t[4] for t in sets]
    pf = sorted(per_frame)
    tgt = sum(per_frame) / max(1, nfr)
    print(f"course {cid} at Y {y} %: {len(cand)} candidates, {len(sets)} ever past their switch on the path "
          f"({os.path.basename(cam) if cam else 'no camera path: ranked by faces x radius'})")
    if nfr:
        print(f"  whole-decoration faces in view past Y: mean {tgt:.0f} a frame, 95th {pf[len(pf) * 95 // 100]}")
        print(f"  faces past each candidate's switch (all candidates): mean {allf / nfr:.0f} a frame; "
              f"the set that fills one slot: {len(chosen)} decorations, {used} texels, "
              f"mean {got / nfr:.0f} a frame = {100 * got / max(1, allf):.0f} % of it")
    print(f"  views kept: 1 view {nv.count(1)}, {NV // 2} views {nv.count(NV // 2)}, {NV} views {nv.count(NV)}; "
          f"texels all {sum(t[5] for t in sets)} (one slot = {SLOT_TEXELS})")
    return chosen


def main():
    a = sys.argv[1:]
    get = lambda k, dflt: a[a.index(k) + 1] if k in a else dflt
    out = os.path.join(ROOT, get("--out", "build/ps1data"))
    global SWITCH_PX, CAP
    SWITCH_PX = int(get("--px", SWITCH_PX))
    CAP = int(get("--cap", CAP))
    global NV
    NV = int(get("--nv", NV))
    if a and a[0] == "report":
        courses = [int(v) for k, v in enumerate(a[1:], 1) if v.isdigit() and not a[k - 1].startswith("--")] \
            or [1, 2, 3, 4, 5]
        for y in [int(v) for v in get("--y", "40").split(",")]:
            for cid in courses:
                report(cid, y, out, get("--cam", None))
    elif a and a[0] == "pairs":
        pairs(int(a[1]), out, get("--png", "."), int(get("--n", "6")))
    else:
        print(__doc__)
        sys.exit(2)


if __name__ == "__main__":
    main()
