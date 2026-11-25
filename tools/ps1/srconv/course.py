"""srconv: course geometry and logic data (LoadTrack3, LoadTerrain, LoadAI, LoadResource64K).

Slot order: the game's polygon record keeps four vertex indices at +0x20, +0x22, +0x24, +0x26 with the UV
pairs polyI[0..7] in the same order for quads (render_track_d3d.c). This module returns every face with its
indices and source UV bytes already in that slot order (track_geometry.c:173-357):
  strip face f      slots = base, base+1, base+3, base+2    UV = (d2,d3) (d8,d9) (d6,d7) (d4,d5)
  decoration quad   file indices q3 q0 q1 q2, UV pairs p0..p3  ->  slots q2 q1 q0 q3, UV p3 p2 p1 p0
  decoration tri    file indices t0 t1 t2, UV pairs p0..p2      ->  slots t2 t1 t0 (t0), UV p0 p1 p2
"""
import os
import struct

COURSES = {  # id (g_trackId) -> name, BIN, TER, MAP, AI
    1: ("Resort Island", "ISLAND/ISLAND_E.BIN", "BIN/EXTRAS/ISLAND.TER", "ISLAND/ISLAND.MAP", "AI/AISTUFFI.BIN"),
    2: ("Radical City", "CITY/CITY_B.BIN", "BIN/EXTRAS/CITY.TER", "CITY/CITY.MAP", "AI/AISTUFFC.BIN"),
    3: ("Regal Ruin", "RUIN/RUIN_D.BIN", "BIN/EXTRAS/RUIN.TER", "RUIN/RUIN.MAP", "AI/AISTUFFR.BIN"),
    4: ("Reactive Factory", "FACTORY/FACTRY_E.BIN", "BIN/EXTRAS/FACTORY.TER", "FACTORY/FACTORY.MAP",
        "AI/AISTUFFF.BIN"),
    5: ("Radiant Emerald", "EMERALD/EMRALD_B.BIN", "BIN/EXTRAS/EMERALD.TER", None, "AI/AISTUFFE.BIN"),
}
AI_TAIL = {1: 0x320, 5: 0xA0}   # others 0x280 (track_load.c:310)

# Rotating decorations (the game's mode 2), by object index (parts first, then decorations), per course:
# track_geometry.c InitTrackObjectModes. Their angles come from the game's logic each frame (camera_per_track.c
# AnimateTrackObjects_*); the file's are the starting ones. Regal Ruin's two objects get pitch - 0x200 at load.
MODE2 = {
    1: [0x1F2, 0x1F7, 0x259, 0x1F4, 0x258, 0x1F3, 0x25E, 0x25F, 0x1F6, 0x25C,
        0x25D, 0x223, 0x21F, 0x21D, 0x21E, 0x221, 0x225, 0x224, 0x220, 0x222],
    2: [0x383, 0x2C3, 0x3DF, 0x3E0, 0x37C, 0x3ED, 0x382, 0x3F4, 0x3F5, 0x3F6,
        0x3F7, 0x380, 0x381, 0x3D5, 0x3D6, 0x3D7, 0x3D8, 0x3D9, 0x3DA, 0x3DB, 0x3DC, 0x3DD],
    3: [0x310, 0x30C, 0x3D5, 0x3D6, 0x30F, 0x3DB, 0x3DC, 0x3DD, 0x3DE, 0x327,
        0x328, 0x3CC, 0x3CD, 0x3CE, 0x3CF, 0x3D0, 0x3D1, 0x3D2, 0x3D3, 0x3D4,
        0x312, 0x3DF, 0x3E1, 0x3E2, 0x315, 0x3E3, 0x3E4, 0x3E5],
    4: [0x30C, 0x30A, 0x3D3, 0x3D4, 0x30B, 0x3D5, 0x3D6, 0x3D7, 0x3D8, 0x309,
        0x30D, 0x346, 0x347, 0x348, 0x349, 0x34A, 0x34B, 0x34C, 0x34D, 0x34E] + list(range(0x370, 0x39E)),
    5: [0x33E],
}
RUIN_PITCH = (0x31D, 0x3EE)
# P12 WP3: faces the game textures with the gradient strips GenerateSkyGradientTpage paints at load (random colours,
# v 240-254 of the character page; not in any file): Regal Ruin's start-line flags (InitAnimRuin: objects 0x31D and
# 0x3EE, one triangle each, its three slots' UVs as the game writes them, 16.16 rounded up). The world skips these
# decorations (Deco.flags bit 1) and the console draws them from the strips' colours (pack section GRDF)
GRAD_FACES = {3: {0x31D: ((0, 256), (32, 248), (0, 240)), 0x3EE: ((80, 256), (48, 248), (80, 240))}}
# P12 WP2: course-page sprites the game's particles draw (weather.c), per course: (page, u, v, columns, rows, size).
# Reactive Factory's smoke (TickFactoryParticles: tpage 3, frame f at u 64 + 32 (f % 6), v 128 + 32 (f / 6), 12
# frames of 32 x 32): no track face samples those cells, so they join the texture blocks as faces of their own (one
# block a frame) and the course pack's SPRT table gives the console each frame's TexRef
SPRITES = {4: [(3, 64, 128, 6, 2, 32)]}


def sprite_faces(cid):
    """-> the faces of the course's particle frames, in frame order (they join the blocks: all_faces)"""
    out = []
    for page, u0, v0, cols, rows, n in SPRITES.get(cid, ()):
        for k in range(cols * rows):
            u, v = u0 + n * (k % cols), v0 + n * (k // cols)
            # UV bytes: odd end bytes (u + n - 1) are the end edge u + n (edge()), so corners() gives u .. u + n - 1
            out.append({"page": page, "uv": [(u, v), (u + n - 1, v), (u + n - 1, v + n - 1), (u, v + n - 1)],
                        "sprite": (page, u, v, n)})
    return out


class Rd:
    def __init__(self, b):
        self.b, self.o = b, 0

    def i32(self):
        v = struct.unpack_from("<i", self.b, self.o)[0]
        self.o += 4
        return v

    def i16(self):
        v = struct.unpack_from("<h", self.b, self.o)[0]
        self.o += 2
        return v

    def u16(self):
        v = struct.unpack_from("<H", self.b, self.o)[0]
        self.o += 2
        return v

    def u8(self):
        v = self.b[self.o]
        self.o += 1
        return v


GRID_INIT = {1: "InitIsland", 2: "InitCity", 3: "InitRuin", 4: "InitFactory"}  # Emerald draws no grid


def grid_params(cid):
    """The ground grid of a course from the decompilation's own tables (numbers, no game bytes):
    -> {"x0", "z0", "x1", "z1"} the grid rectangle in world units as floats (UpdatePlayfieldGridPositions: bounds
    B..E times A clamped to 20..30; sky_render.c), "vis": 128 bytes (g_gridColorTable[(cid - 1) * 120 + tile]
    for tile 0..127: tiles 120..127 read the next course's row as the game does), or None for Emerald."""
    import re
    if cid not in GRID_INIT:
        return None
    src = os.path.join(os.path.dirname(os.path.abspath(__file__)), "../../../source/sdl/src")
    t = open(os.path.join(src, "track_per_level.c")).read()
    body = t[t.index("void " + GRID_INIT[cid] + "(void)"):]
    body = body[:body.index("\n}\n")]
    b = {k: float(v) for k, v in re.findall(r"g_worldBounds([A-E]) = (-?[0-9.]+)f;", body)}
    a = min(30.0, max(20.0, b["A"]))
    g = open(os.path.join(src, "render_grid_d3d.c")).read()
    tab = g[g.index("unsigned char g_gridColorTable[5 * 120]"):]
    tab = tab[tab.index("{") + 1:tab.index("};")]
    tab = re.sub(r"/\*.*?\*/", "", tab, flags=re.S)
    vals = [int(v, 16) for v in re.findall(r"0x[0-9A-Fa-f]{2}", tab)]
    assert len(vals) == 600, len(vals)
    row = (cid - 1) * 120
    vis = [vals[row + k] if row + k < 600 else 0 for k in range(128)]
    return {"x0": b["B"] * a, "z0": b["C"] * a, "x1": b["D"] * a, "z1": b["E"] * a, "vis": vis}


def find(data, rel):
    """Case-insensitive path under the data folder (the PC install mixes cases)."""
    p = data
    for part in rel.split("/"):
        names = {n.upper(): n for n in os.listdir(p)}
        if part.upper() not in names:
            raise FileNotFoundError(os.path.join(p, part))
        p = os.path.join(p, names[part.upper()])
    return p


def read_decs(r):
    """The decoration section at r (a course file, or a front-end scene: OPTION3.BIN, TITLES3.BIN) -> list."""
    decs = []
    for _ in range(r.i32()):
        px, py, pz, fl = r.i32(), r.i32(), r.i32(), r.i32()
        piv = (r.i32(), r.i32(), r.i32())
        rot = (r.i16(), r.i16(), r.i16())
        faces = []
        for _ in range(r.i32()):
            t = [r.i16(), r.i16(), r.i16()]
            p = [(r.u8(), r.u8()) for _ in range(3)]
            tf = r.i32()
            faces.append({"page": tf & 0xFF, "vi": [t[2], t[1], t[0], t[0]], "uv": [p[0], p[1], p[2]],
                          "flags": (tf >> 16) & 0xFFFF, "quad": False})
        for _ in range(r.i32()):
            q = [r.i16(), r.i16(), r.i16(), r.i16()]          # q3 q0 q1 q2
            p = [(r.u8(), r.u8()) for _ in range(4)]
            tf = r.i32()
            faces.append({"page": tf & 0xFF, "vi": [q[3], q[2], q[1], q[0]], "uv": [p[3], p[2], p[1], p[0]],
                          "flags": (tf >> 16) & 0xFFFF, "quad": True})
        verts = []
        for _ in range(r.i32()):
            x, y, z = r.i16(), r.i16(), r.i16()
            c = (r.u8(), r.u8(), r.u8())
            r.u8()
            verts.append((x, y, z) + c)
        decs.append({"origin": (px, py, pz), "flags": fl, "pivot": piv, "rot": rot, "verts": verts,
                     "faces": faces})
    return decs


def parse(data, cid):
    name, rbin, rter, rmap, rai = COURSES[cid]
    r = Rd(open(find(data, rbin), "rb").read())
    r.o = 4 + r.i32() * 128
    parts, subs = [], []
    for _ in range(r.i32()):
        ox, oy, oz, fl = r.i32(), r.i32(), r.i32(), r.i32()
        nv = r.i32() & 0xFFFF
        verts = []
        for _ in range(nv):
            x, y, z = r.i16(), r.i16(), r.i16()
            c = (r.u16(), r.u16(), r.u16())
            verts.append((x, y, z) + c)
        faces = []
        for f in range(r.i32()):
            d = r.b[r.o:r.o + 12]
            r.o += 12
            b = 2 * f
            faces.append({"page": d[0], "vi": [b, b + 1, b + 3, b + 2],
                          "uv": [(d[2], d[3]), (d[8], d[9]), (d[6], d[7]), (d[4], d[5])],
                          "flags": d[10] | d[11] << 8, "quad": True})
        sfirst = len(subs)
        while r.i32() != -1:
            sx, sz, sy = r.i32(), r.i32(), r.i32()
            subs.append((sx, sz, -sy))
        parts.append({"origin": (ox, oy, oz), "flags": fl, "verts": verts, "faces": faces,
                      "sfirst": sfirst, "scount": len(subs) - sfirst})
    decs = read_decs(r)
    # seven position sections, as the game's s_posDataBuf holds them (int32)
    counts, pos, short_entries = [], [], []
    for s in range(7):
        n = r.i32()
        counts.append(n)
        for _ in range(n):
            if s == 6:
                if r.o + 6 > len(r.b):
                    # Every course file ends one entry short. The game keeps the count and reads that entry
                    # past the end of the file (undefined values, never indexed by the logic): stored as 0.
                    pos += [0, 0, 0]
                    short_entries.append(s)
                    continue
                a, b_, c = r.i16(), r.i16(), r.i16()
                pos += [a, -b_, c]
            elif s == 2:
                a, b_, c = r.i32(), r.i32(), r.i32()
                pos += [a >> 12, b_ >> 12, -(c >> 12)]
            else:
                a, b_, c = r.i32(), r.i32(), r.i32()
                pos += [a, b_, -c]
    return {"id": cid, "name": name, "parts": parts, "decs": decs, "subs": subs, "pos_counts": counts,
            "pos": pos, "short_entries": len(short_entries), "ter": open(find(data, rter), "rb").read(),
            "map": open(find(data, rmap), "rb").read() if rmap else None, "ai": ai_memory(data, cid),
            "sprite_faces": sprite_faces(cid)}


def ai_memory(data, cid):
    """The AISTUFF file as LoadAI leaves it in its buffer (little-endian host)."""
    raw = open(find(data, COURSES[cid][4]), "rb").read()
    out = bytearray()
    for i in range(0x2000):
        out += bytes((raw[2 * i + 1], raw[2 * i]))
    o = 0x4000
    for i in range(0x80):
        out += raw[o + 4 * i:o + 4 * i + 4][::-1]
    o += 0x200
    tail = AI_TAIL.get(cid, 0x280)
    out += raw[o:o + 0xE00 + 0x400 + tail]
    if len(out) != 0x4000 + 0x200 + 0xE00 + 0x400 + tail:
        raise ValueError(f"AI file of course {cid} is short")
    return bytes(out)


def edge(b):
    """Source UV byte -> texel edge (track_geometry.c UVByte: odd bytes round up to the next edge)."""
    return b + 1 if b & 1 else b


def corners(f):
    """Inclusive texel of each UV slot, the PS1's addressing: the start edge of a span, the end edge minus one
    (a span of bytes a..b with b odd covers texels a..b). A zero-width span keeps its edge, clamped to 255
    (two Factory faces have every UV at byte 255: edge 256, the game samples texel 255)."""
    out = []
    us = [edge(u) for u, v in f["uv"]]
    vs = [edge(v) for u, v in f["uv"]]
    for u, v in zip(us, vs):
        u -= 1 if u == max(us) and max(us) > min(us) else 0
        v -= 1 if v == max(vs) and max(vs) > min(vs) else 0
        out.append((min(u, 255), min(v, 255)))
    return out


def face_rect(f):
    """Texel bounding box (x0, y0, x1, y1), end exclusive."""
    t = corners(f)
    return min(u for u, v in t), min(v for u, v in t), max(u for u, v in t) + 1, max(v for u, v in t) + 1


def all_faces(c):
    for p in c["parts"]:
        yield from p["faces"]
    for d in c["decs"]:
        yield from d["faces"]
    # P12c (plan D44): the ring doors' open pictures (doors.step_faces): they join the blocks, the pack never draws
    # them as faces
    yield from c.get("door_faces", ())
    # P12 WP2: the particles' frames on course pages (sprite_faces)
    yield from c.get("sprite_faces", ())


def blocks(c):
    """Texture blocks: sets of 32x32 cells of one page that faces join together (union of each face's cells).
    -> sorted list of (page, cx0, cy0, w, h) in cells; every face lies inside exactly one block."""
    parent = {}

    def root(a):
        while parent.setdefault(a, a) != a:
            parent[a] = parent[parent[a]]
            a = parent[a]
        return a
    for f in all_faces(c):
        x0, y0, x1, y1 = face_rect(f)
        cells = [(f["page"], cx, cy) for cy in range(y0 // 32, max(y0, y1 - 1) // 32 + 1)
                 for cx in range(x0 // 32, max(x0, x1 - 1) // 32 + 1)]
        r0 = root(cells[0])
        for a in cells[1:]:
            parent[root(a)] = r0
    groups = {}
    for a in sorted(parent):
        groups.setdefault(root(a), []).append(a)
    out = []
    for g in groups.values():
        xs, ys = [a[1] for a in g], [a[2] for a in g]
        out.append((g[0][0], min(xs), min(ys), max(xs) - min(xs) + 1, max(ys) - min(ys) + 1))
    # bounding boxes of different groups may overlap: merge until stable
    changed = True
    while changed:
        changed = False
        out.sort()
        for i in range(len(out)):
            for j in range(i + 1, len(out)):
                a, b = out[i], out[j]
                if a[0] == b[0] and a[1] < b[1] + b[3] and b[1] < a[1] + a[3] and a[2] < b[2] + b[4] and \
                        b[2] < a[2] + a[4]:
                    x0, y0 = min(a[1], b[1]), min(a[2], b[2])
                    x1, y1 = max(a[1] + a[3], b[1] + b[3]), max(a[2] + a[4], b[2] + b[4])
                    out[i] = (a[0], x0, y0, x1 - x0, y1 - y0)
                    del out[j]
                    changed = True
                    break
            if changed:
                break
    return sorted(out)


def block_of(blks, f):
    x0, y0, x1, y1 = face_rect(f)
    for i, (p, bx, by, bw, bh) in enumerate(blks):
        if p == f["page"] and bx * 32 <= x0 and x1 <= (bx + bw) * 32 and by * 32 <= y0 and y1 <= (by + bh) * 32:
            return i
    raise ValueError(f"face outside every block: {f}")
