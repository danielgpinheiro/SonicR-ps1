"""srconv preview: draw a course from its CONVERTED packs at a pose of tests/ps1/poses, PS1 rules (P04-A, wp 5).

  - camera: the oracle's pose row (g_camInt, 4.12 g_viewMtx), the track renderer's transform and projection
    (render_track_sdl.c: X drops m10*dy; screenX = 160 + 256 cx / cz, screenY = 120 - 256 cy / cz at 320x240)
  - texture: every texel looked up through the uploaded VRAM (TexRef -> texture page, CLUT), affine UVs, index 0
    transparent; colour = texel x vertex colour / 128 clamped (the PS1 GPU's modulation, colours scaled so the
    game's 255 maps to 128), Gouraud across the face or the pack's flat colour
  - order: painter's order on the average depth (the console's ordering table); faces with a vertex behind the
    near plane are left out (the console clips them: P05)
  - far distance: level 2 = 60 % of the pose's far clip; the fade band from InitFarClipAndFog (the last 15/32 of
    the distance) blends toward the background colour
  - the ground grid (GRID / GVIS / GTRF + TMAP) at y = 0, drawn behind everything (as the console draws it)
  - not drawn here: the sky, racers
  - rotating decorations (Deco flags bit 0) at the pack's starting angles, L(yaw, pitch, roll) as the game builds it
Pictures are game pixels: write them to the scratch directory, look, delete. Never commit them.
"""
import os
import struct
import zlib

import check
import formats as F

W, H = 320, 240
BG = (40, 56, 72)


def load(out, cid, variant=0):
    blob = open(f"{out}/CRS{cid}.PAK", "rb").read()
    _h, s = F.parse(blob)
    tex = open(f"{out}/TEX{cid}{'NS'[variant]}.PAK", "rb").read()
    return {k: (F.unpack_many(r, s[k]) if r else s[k]) for k, r, _d in F.SECTIONS[F.KIND_COURSE] if k in s}, \
        check.vram_from([tex])


_SIN = None


def sin_table():
    """The game's sine table (source/sdl/src/sin_table_data.h: 5120 entries, 16384 = 1; cos = entry + 1024)."""
    global _SIN
    if _SIN is None:
        import re
        src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../source/sdl/src/sin_table_data.h")).read()
        _SIN = [int(v) for v in re.findall(r"-?\d+", src[src.index("{"):])]
    return _SIN


def euler(yaw, pitch, roll):
    """The game's mode-2 rotation (render_track_sdl.c), 4.12 rows."""
    t = sin_table()
    sn = lambda a: t[a & 0xFFF] >> 2
    cs = lambda a: t[(a & 0xFFF) + 1024] >> 2
    sY, cY, cR, sR, sP, cP = sn(yaw), cs(yaw), cs(roll), sn(roll), sn(pitch), cs(pitch)
    cYsR = (-(cY * sR)) >> 12
    sRsY = (sR * sY) >> 12
    return ((cR * cP) >> 12, (cYsR * cP + sY * sP) >> 12, (cY * sP + sRsY * cP) >> 12,
            sR, (cY * cR) >> 12, (-(sY * cR)) >> 12,
            (-(cR * sP)) >> 12, (sY * cP - cYsR * sP) >> 12, (cP * cY - sP * sRsY) >> 12)


def faces_world(c):
    """-> list of (world vertices [(x, y, z)], colours [(r, g, b)] 0-255, flat colour or None, TexRef index)."""
    out = []
    pv, dv = c["PVTX"], c["DVTX"]
    for p in c["PART"]:
        if p["radius"] == 0xFFFF:
            continue
        verts = [(v["x"], v["y"], v["z"]) for v in pv[p["vfirst"]:p["vfirst"] + p["vcount"]]]  # world positions
        cols = [rgb(v["rgb"]) for v in pv[p["vfirst"]:p["vfirst"] + p["vcount"]]]
        for f in range(p["fcount"]):
            sf = c["PFAC"][p["ffirst"] + f]
            b = 2 * f
            idx = [b, b + 1, b + 3, b + 2]
            if max(idx) >= len(verts):
                continue
            out.append(([verts[i] for i in idx], [cols[i] for i in idx],
                        rgb(sf["flat"]) if sf["flags"] & 0x80 else None, sf["tref"]))
    for d in c["DECO"]:
        if d["radius"] == 0xFFFF:
            continue
        vs = dv[d["vfirst"]:d["vfirst"] + d["vcount"]]
        if d["flags"] & 1:
            L = euler(d["rx"], d["ry"], d["rz"])
            verts = [(d["kx"] + ((L[0] * v["x"] + L[1] * v["y"] + L[2] * v["z"]) >> 12),
                      d["ky"] + ((L[3] * v["x"] + L[4] * v["y"] + L[5] * v["z"]) >> 12),
                      d["kz"] + ((L[6] * v["x"] + L[7] * v["y"] + L[8] * v["z"]) >> 12)) for v in vs]
        else:
            verts = [(d["kx"] + v["x"], d["ky"] + v["y"], d["kz"] + v["z"]) for v in vs]
        cols = [rgb(v["rgb"]) for v in vs]
        for f in c["DFAC"][d["ffirst"]:d["ffirst"] + d["ntris"] + d["nquads"]]:
            idx = [f[f"i{k}"] | ((f["hi"] >> k) & 1) << 8 for k in range(4)]
            n = 4 if f["flags"] & 0x80 else 3
            out.append(([verts[i] for i in idx[:n]], [cols[i] for i in idx[:n]], None, f["tref"]))
    return out


def rgb(w):
    return ((w & 31) * 255 // 31, ((w >> 5) & 31) * 255 // 31, ((w >> 10) & 31) * 255 // 31)


def render(out, cid, pose, far_pct=60, variant=0, emerald_grey=True):
    c, vram = load(out, cid, variant)
    cam = (pose["cam_x"], pose["cam_y"], pose["cam_z"])
    m = [pose[f"view{i}"] for i in range(16)]
    far = pose["far_clip"] * 8 * far_pct // 100
    fade0 = far - far * 15 // 32
    tris = []
    world = [(v, cl, fl, c["TREF"][ti], 0) for v, cl, fl, ti in faces_world(c)]
    if "GRID" in c:
        g = c["GRID"][0]
        vis, tmap, gt = c["GVIS"], c["TMAP"], c["GTRF"]
        col = rgb(g["rgb"])
        for row in range(128):
            for cc in range(128):
                t = tmap[row * 256 + cc]
                if t >= 120 or not vis[t]:
                    continue
                xa, xb = (g["x0"] + cc * g["sx"]) >> 4, (g["x0"] + (cc + 1) * g["sx"]) >> 4
                za, zb = (g["z0"] + row * g["sz"]) >> 4, (g["z0"] + (row + 1) * g["sz"]) >> 4
                world.append(([(xa, 0, za), (xb, 0, za), (xb, 0, zb), (xa, 0, zb)], [col] * 4, col, gt[t], 1))
    for verts, cols, flat, t, behind in world:
        pts = []
        ok = True
        for (x, y, z) in verts:
            dx, dy, dz = x - cam[0], y - cam[1], z - cam[2]
            cx = (m[0] * dx + m[8] * dz) >> 12
            cy = (m[1] * dx + m[5] * dy + m[9] * dz) >> 12
            cz = (m[2] * dx + m[6] * dy + m[10] * dz) >> 12
            if cz <= 16 or cz > far:
                ok = False
                break
            pts.append((160 + 256 * cx / cz, 120 - 256 * cy / cz, cz))
        if not ok:
            continue
        if max(p[0] for p in pts) < 0 or min(p[0] for p in pts) >= W or max(p[1] for p in pts) < 0 or \
                min(p[1] for p in pts) >= H:
            continue
        uv = [(t[f"u{k}"], t[f"v{k}"]) for k in range(4)]
        if c["INFO"][0]["flags"] & 1 and emerald_grey:
            cols = [(200, 200, 200)] * len(cols)
            flat = None
        zavg = sum(p[2] for p in pts) / len(pts)
        for a, b_, d in ((0, 1, 2), (0, 2, 3))[:len(pts) - 2]:
            tris.append((zavg + (1 << 30) * behind, zavg, [pts[a], pts[b_], pts[d]], [uv[a], uv[b_], uv[d]],
                         [flat or cols[a], flat or cols[b_], flat or cols[d]], t))
    tris.sort(key=lambda r: -r[0])
    fb = [BG] * (W * H)
    cache = {}
    for _key, zavg, p, uv, col, t in tris:
        fade = 0.0 if zavg <= fade0 else min(1.0, (zavg - fade0) / max(1, far - fade0))
        raster(fb, p, uv, col, t, vram, cache, fade)
    return fb, len(tris)


def raster(fb, p, uv, col, t, vram, cache, fade):
    (x0, y0, _), (x1, y1, _), (x2, y2, _) = p
    area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0)
    if abs(area) < 1e-6:
        return
    minx, maxx = max(0, int(min(x0, x1, x2))), min(W - 1, int(max(x0, x1, x2)) + 1)
    miny, maxy = max(0, int(min(y0, y1, y2))), min(H - 1, int(max(y0, y1, y2)) + 1)
    tp, cl = t["tpage"], t["clut"]
    px, py = (tp & 15) * 64, ((tp >> 4) & 1) * 256
    d8 = (tp >> 7) & 3
    cx, cy = (cl & 63) * 16, cl >> 6
    inv = 1.0 / area
    for y in range(miny, maxy + 1):
        fy = y + 0.5
        for x in range(minx, maxx + 1):
            fx = x + 0.5
            w0 = ((x1 - fx) * (y2 - fy) - (x2 - fx) * (y1 - fy)) * inv
            w1 = ((x2 - fx) * (y0 - fy) - (x0 - fx) * (y2 - fy)) * inv
            w2 = 1.0 - w0 - w1
            if w0 < 0 or w1 < 0 or w2 < 0:
                continue
            u = int(w0 * uv[0][0] + w1 * uv[1][0] + w2 * uv[2][0] + 0.5)
            v = int(w0 * uv[0][1] + w1 * uv[1][1] + w2 * uv[2][1] + 0.5)
            u, v = min(255, max(0, u)), min(255, max(0, v))
            k = (tp, cl, u, v)
            word = cache.get(k)
            if word is None:
                if d8:
                    idx = (vram[(px + u // 2, py + v)] >> (8 * (u % 2))) & 255
                else:
                    idx = (vram[(px + u // 4, py + v)] >> (4 * (u % 4))) & 15
                word = vram[(cx + idx, cy)]
                cache[k] = word
            if word == 0:
                continue
            tr, tg, tb = (word & 31) * 8, ((word >> 5) & 31) * 8, ((word >> 10) & 31) * 8
            r = (w0 * col[0][0] + w1 * col[1][0] + w2 * col[2][0]) / 255.0
            g = (w0 * col[0][1] + w1 * col[1][1] + w2 * col[2][1]) / 255.0
            b = (w0 * col[0][2] + w1 * col[1][2] + w2 * col[2][2]) / 255.0
            o = (min(255, int(tr * r)), min(255, int(tg * g)), min(255, int(tb * b)))
            if fade:
                o = tuple(int(o[i] + (BG[i] - o[i]) * fade) for i in range(3))
            fb[y * W + x] = o


def png(path, w, h, px):
    raw = b"".join(b"\0" + bytes(c for p in px[y * w:(y + 1) * w] for c in p) for y in range(h))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    with open(path, "wb") as fh:
        fh.write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                 chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def poses(path):
    rows = []
    names = None
    for line in open(path):
        if line.startswith("#"):
            continue
        f = line.strip().split(",")
        if names is None:
            names = f
            continue
        r = dict(zip(names, f))
        rows.append({k: (v if k == "why" else int(v)) for k, v in r.items()})
    return rows


def read_png(path):
    """8-bit RGB / RGBA PNG -> (w, h, list of (r, g, b)); enough for the oracle's pictures."""
    b = open(path, "rb").read()
    o, idat, w, h, bpp = 8, b"", 0, 0, 3
    while o < len(b):
        n = struct.unpack(">I", b[o:o + 4])[0]
        t = b[o + 4:o + 8]
        d = b[o + 8:o + 8 + n]
        if t == b"IHDR":
            w, h, depth, ctype = struct.unpack(">IIBB", d[:10])
            if depth != 8 or ctype not in (2, 6):
                raise ValueError("only 8-bit RGB/RGBA")
            bpp = 3 if ctype == 2 else 4
        elif t == b"IDAT":
            idat += d
        o += 12 + n
    raw = zlib.decompress(idat)
    stride = w * bpp
    prev = bytearray(stride)
    px = []
    for y in range(h):
        f = raw[y * (stride + 1)]
        line = bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride):
            a = line[i - bpp] if i >= bpp else 0
            c = prev[i - bpp] if i >= bpp else 0
            up = prev[i]
            if f == 1:
                line[i] = (line[i] + a) & 255
            elif f == 2:
                line[i] = (line[i] + up) & 255
            elif f == 3:
                line[i] = (line[i] + (a + up) // 2) & 255
            elif f == 4:
                p = a + up - c
                pa, pb, pc = abs(p - a), abs(p - up), abs(p - c)
                line[i] = (line[i] + (a if pa <= pb and pa <= pc else up if pb <= pc else c)) & 255
        prev = line
        px += [tuple(line[x * bpp:x * bpp + 3]) for x in range(w)]
    return w, h, px


def sheet(path, pairs):
    """pairs: list of (preview framebuffer 320x240, oracle picture path) -> one PNG, a row per pair."""
    rows = []
    for fb, ref in pairs:
        w, h, px = read_png(ref)
        sx, sy = w // W, h // H
        small = [px[(y * sy) * w + x * sx] for y in range(H) for x in range(W)]
        for y in range(H):
            rows.append(fb[y * W:(y + 1) * W] + [(255, 255, 255)] * 4 + small[y * W:(y + 1) * W])
        rows.append([(255, 255, 255)] * (2 * W + 4))
    png(path, 2 * W + 4, len(rows), [p for r in rows for p in r])
