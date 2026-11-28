"""srconv: textures and the VRAM layout of a course (P04-A).

VRAM (1024x512 halfwords), fixed for every course and variant:
  (0,0) (0,256)      framebuffers 320x240 (psyqo's: the second one at y = 256, rows 256-495)
  (0,240) 320x16     CLUT strip of the texture pack, rows 0-15 (VRAM rows 240-255) ...
  (0,496) 320x15     ... and rows 16-30 (VRAM rows 496-510): the two free bands left of x = 320 (P05: the strip
                     was at rows 480-510 until the console showed psyqo's second buffer drawing over 480-495)
  (0,511) 256x1      sky CLUT (sky pack)
  slots              64x256 at x = 320 + 64c (c = 0..10), y = 0 / 256
    row 1, c 9-10    sky: one 8-bit page (four 256x64 panels)
    row 1, c 7-8     ground tiles: two 4-bit pages laid out as the game's (tile t at cell t % 64)
    row 0, c 10      system: the program's font at (960,0) 64x48 (main.cpp); the game kinds: the HUD atlas's CLUTs
                     (960,48) 64x16 and texels (960,64) 64x192 (P08 WP5, hud.py: per course, in its texture pack);
                     the other kinds: the boot scene's test texture at (960,64) (demo.cpp)
    row 0, c 8-9     ICON00, the HUD's 8-bit page (P08 WP5, a shared set)
    row 0, c 0-7     course atlas pages from slot 0: 4-bit = one slot, 8-bit = two slots of one row, then the
                     ground LOD page (P05b, courses with a grid): one 4-bit page (P08: was 8-bit; a 16-colour CLUT
                     per 64 x 64 cell), 2 x 2 texels a ground tile, then the impostor page (P05d)
  row 1, c 0-6      shared sets (P08, srconv chars -> SHR.PAK, uploaded once): PLAYER00 8-bit at c 0-1,
                     PLAYER01 8-bit at c 2-3, MISC00 8-bit at c 4-5, MISC01 4-bit at c 6; course atlas pages use row 0 only
  CLUT strip rows 26-30 (VRAM rows 506-510): shared sets' CLUTs (rows 506 / 507 / 508 / 509 / 510 x 0-255 = ICON00 /
                     MISC01 / MISC00 / PLAYER00 / PLAYER01); a course's CLUTs use rows 0-25

Colour: the game converts 24-bit texels to 15 bits by >> 3; so does the converter. Key green (r5 0, g5 31,
b5 0; IS_COLOR_KEY_RGB5) becomes CLUT index 0 = the transparent word 0x0000; opaque black is stored as 0x8000.
A block is 4-bit when a 16-colour CLUT stays within mean 1.0 / 99th percentile 4.0 steps (texcensus.py's line),
on every variant; otherwise it goes to an 8-bit page whose blocks share one 256-colour CLUT.
"""
import os
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import texcensus  # noqa: E402

import course as C  # noqa: E402
import hud as H  # noqa: E402
import texanim as A  # noqa: E402

KEY = (0, 31, 0)
OK_MEAN, OK_P99 = texcensus.OK_MEAN, texcensus.OK_P99
SLOT_X = [320 + 64 * c for c in range(11)]
SKY_XY = (SLOT_X[9], 256)
TILE_XY = [(SLOT_X[7], 256), (SLOT_X[8], 256)]
CLUT_YS = list(range(240, 256)) + list(range(496, 506))  # strip row r -> VRAM row (506-510: shared sets, P08)
SHARED_CLUT_YS = list(range(506, 511))
CLUT_ROWS = len(CLUT_YS)
FRAMEBUFFERS = ((0, 0, 320, 240), (0, 256, 320, 240))
SKY_CLUT = (0, 511)
IMPOSTOR_COURSES = (1,)  # courses with an impostor page (P05d, D22/D23): D62 measured courses 2 and 4 at 0 lines (even at 25 % and 20 %) and Radiant Emerald has one candidate, so only course 1 keeps it
SYSTEM_RECT = (SLOT_X[10], 0, 64, 48)  # the font; rows 48-255: the HUD atlas (hud.py, a course's texture pack)
ATLAS_SLOTS = [(SLOT_X[c], 0) for c in range(8)]  # P08: row 1 c 0-6 hold the shared sets, row 0 c 8-9 ICON00
# page, CLUT, depth. 8-bit: one 256-colour CLUT. 4-bit (MISC01: one slot left in row 1): a 16-colour CLUT per
# 64x64 cell (cell = (v >> 6) * 4 + (u >> 6) at CLUT x = 16 * cell); the game's effects never cross a cell (P08 WP4)
SHARED_PAGES = {"PLAYER00": ((SLOT_X[0], 256), (0, 509), 8), "PLAYER01": ((SLOT_X[2], 256), (0, 510), 8),
                "MISC00": ((SLOT_X[4], 256), (0, 508), 8), "MISC01": ((SLOT_X[6], 256), (0, 507), 4),
                "ICON00": ((SLOT_X[8], 0), (0, 506), 8)}
VARIANTS = ("normal", "snow")
NAMES = {1: "Resort Island", 2: "Radical City", 3: "Regal Ruin", 4: "Reactive Factory", 5: "Radiant Emerald"}
SKY_LETTER = {1: "I", 2: "C", 3: "R", 4: "F"}
SKY_DIR = {1: "ISLAND/PARALLAX", 2: "CITY/PARALLAX", 3: "RUIN/PARALLAX", 4: "FACTORY/PARALLAX",
           5: "EMERALD/PARALLAX"}
TOD = {0: "sunrise", 1: "day", 2: "sunset", 3: "night"}
WEATHER = {0: "clear", 1: "rain", 2: "snow"}
RAINBOW_ANGLE = {1: 0x07B4, 2: 0x0372, 3: 0x088C, 4: 0x02E8}


# ---------------------------------------------------------------- pixels
class Img:
    """24-bit image reduced to 15-bit tuples (the game's >> 3)."""
    _cache = {}

    def __init__(self, path, w):
        b = open(path, "rb").read()
        self.w, self.h = w, len(b) // 3 // w
        self.px = [(b[i] >> 3, b[i + 1] >> 3, b[i + 2] >> 3) for i in range(0, self.w * self.h * 3, 3)]

    @classmethod
    def get(cls, path, w=256):
        k = (path, w)
        if k not in cls._cache:
            cls._cache[k] = Img(path, w)
        return cls._cache[k]

    def rect(self, x, y, w, h):
        return [self.px[(y + j) * self.w + x + i] for j in range(h) for i in range(w)]


def page_file(cid, page, vi):
    _rel, pages, _ply, _par = texcensus.PAGES[NAMES[cid]]
    files = pages[page]
    return files[vi] or files[0]


def variants(cid):
    return [0] if cid == 5 else [0, 1]


# ---------------------------------------------------------------- quantisation
def dist2(a, b):
    return (a[0] - b[0]) ** 2 + (a[1] - b[1]) ** 2 + (a[2] - b[2]) ** 2


def quantise(pixels, n):
    """-> (palette of 15-bit tuples, index list, mean error, p99 error). Index 0 = key when the key occurs."""
    hist = {}
    for c in pixels:
        hist[c] = hist.get(c, 0) + 1
    has_key = KEY in hist
    h = {c: k for c, k in hist.items() if c != KEY}
    slots = n - (1 if has_key else 0)
    if len(h) <= slots:
        pal = sorted(h)
    else:
        pal = sorted({tuple(int(round(v)) for v in p) for p in texcensus.median_cut(h, slots)})
    pal = ([KEY] if has_key else []) + pal
    look, errs = {}, []
    start = 1 if has_key else 0
    if has_key:
        look[KEY] = 0
    for c in sorted(h):
        bi = min(range(start, len(pal)), key=lambda i: dist2(c, pal[i])) if len(pal) > start else 0
        look[c] = bi
        errs.append((dist2(c, pal[bi]) ** 0.5, h[c]))
    tot = sum(k for _, k in errs) or 1
    mean = sum(e * k for e, k in errs) / tot
    errs.sort()
    acc, p99 = 0, 0.0
    for e, k in errs:
        acc += k
        if acc >= tot * 0.99:
            p99 = e
            break
    return pal, [look[c] for c in pixels], mean, p99, has_key


def word(c, has_key_slot, i):
    """15-bit palette entry -> VRAM halfword. The key slot is 0x0000 (transparent); black is 0x8000."""
    if has_key_slot and i == 0:
        return 0
    v = c[0] | c[1] << 5 | c[2] << 10
    return v or 0x8000


# ---------------------------------------------------------------- layout
def block_pixels(data, cid, blk, vi):
    page, bx, by, bw, bh = blk
    return Img.get(C.find(data, page_file(cid, page, vi))).rect(bx * 32, by * 32, bw * 32, bh * 32)


def layout(data, c, door_depth=None):
    """Placement of every block, the same for all variants of the course.
    -> dict with blocks, per-block depth / page / cell position, page list.
    door_depth (P12c, plan D44): 4 or 8 = the ring doors' open pictures stored at that depth whatever their error
    (srconv.door_layout); None = as their error asks."""
    return _layout(data, c, door_depth)


def _layout(data, c, door_depth):
    cid = c["id"]
    # P11: the menu scene (srconv front) passes its own pages, slots and CLUT rows; a course uses the defaults
    vis = c.get("variants") or variants(cid)
    bpx = c.get("block_pixels") or (lambda b, vi: block_pixels(data, cid, b, vi))
    slots = c.get("slots", ATLAS_SLOTS)
    clut_ys = c.get("clut_ys", CLUT_YS)
    blks = C.blocks(c)
    # P12b WP0 (plan D42): the texture animations' pieces (texanim.py); their frames share their block's CLUT
    anim = [] if c.get("scene") else A.pieces(c, blks, C.face_rect, C.block_of)
    depth, stats = [], []
    door_only = set()
    if door_depth:  # the blocks only the doors' open pictures use (doors.step_faces)
        real = {C.block_of(blks, f) for f in C.all_faces(dict(c, door_faces=()))}
        door_only = {C.block_of(blks, f) for f in c["door_faces"]} - real
    for bi, b in enumerate(blks):
        d, worst = 4, (0.0, 0.0)
        for vi in vis:
            _p, _i, mean, p99, _k = quantise(anim_block_pixels(data, cid, blks, anim, bi, vi, bpx(b, vi)), 16)
            worst = (max(worst[0], mean), max(worst[1], p99))
            if mean > OK_MEAN or p99 > OK_P99:
                d = 8
        depth.append(door_depth if bi in door_only else d)
        stats.append(worst)
    # place: largest first, then source order; first page of the right depth with room (cell grid 8x8)
    order = sorted(range(len(blks)), key=lambda i: (-blks[i][3] * blks[i][4], -blks[i][4], blks[i]))
    pages = []          # {"depth", "grid": set of used cells, "slot"}
    where = [None] * len(blks)
    for i in order:
        _pg, _bx, _by, bw, bh = blks[i]
        placed = False
        for pi, pg in enumerate(pages):
            if pg["depth"] != depth[i]:
                continue
            spot = fit(pg["grid"], bw, bh)
            if spot:
                where[i] = (pi,) + spot
                mark(pg["grid"], spot, bw, bh)
                placed = True
                break
        if not placed:
            pages.append({"depth": depth[i], "grid": set()})
            spot = fit(pages[-1]["grid"], bw, bh)
            where[i] = (len(pages) - 1,) + spot
            mark(pages[-1]["grid"], spot, bw, bh)
    # the animation frames: one strip of cells per piece, at its block's depth, after the blocks (their places
    # stay as they were). VRAM is full by design (asset-format.md "VRAM"): when the strips need more slots than the
    # course has (its LOD page and, on IMPOSTOR_COURSES, the impostor page keep theirs), the group costing the most
    # cells keeps half its frames, down to one (plan D17: fewer steps; the cell then holds the game's step-0 frame)
    reserve = (1 if c["map"] is not None else 0) + (1 if cid in IMPOSTOR_COURSES else 0)
    budget = {pc["group"]: len(pc["frames"]) for pc in anim}
    base = [(pg["depth"], set(pg["grid"])) for pg in pages]
    while True:
        for pc in anim:
            A.keep_frames(pc, budget[pc["group"]])
        pages = [{"depth": d, "grid": set(g)} for d, g in base]
        for ai in sorted(range(len(anim)), key=lambda i: (-A.strip(anim[i])[1] * A.strip(anim[i])[2], i)):
            pc = anim[ai]
            pc["where"], pc["cols"] = None, 1
            if len(pc["frames"]) == 1:
                continue  # one frame: the cell holds it, nothing is stored or copied
            cols, cw, ch = A.strip(pc)
            d = depth[pc["block"]]
            for pi, pg in enumerate(pages):
                spot = fit(pg["grid"], cw, ch) if pg["depth"] == d else None
                if spot:
                    break
            else:
                pages.append({"depth": d, "grid": set()})
                pi, spot = len(pages) - 1, fit(pages[-1]["grid"], cw, ch)
            mark(pages[pi]["grid"], spot, cw, ch)
            pc["where"], pc["cols"] = (pi,) + spot, cols
        need = sum(1 if pg["depth"] == 4 else 2 for pg in pages) + reserve
        if need <= len(slots) or not anim:
            break
        cost = {}
        for pc in anim:
            if budget[pc["group"]] > 1:
                _cols, cw, ch = A.strip(pc)
                cost[pc["group"]] = cost.get(pc["group"], 0) + cw * ch * (2 if depth[pc["block"]] == 8 else 1)
        if not cost:
            raise ValueError(f"{c['name']}: VRAM atlas slots exhausted with one frame per texture animation")
        g = max(sorted(cost), key=lambda k: cost[k])
        budget[g] = max(1, budget[g] // 2)
    # 4-bit pages first in slot order, then 8-bit pages on two slots of one row
    si = 0
    for pg in [p for p in pages if p["depth"] == 4] + [p for p in pages if p["depth"] == 8]:
        if pg["depth"] == 8 and (si + 1 >= len(slots) or slots[si][1] != slots[si + 1][1]):
            si += 1
        if si + (pg["depth"] == 8) >= len(slots):
            raise ValueError(f"{c['name']}: VRAM atlas slots exhausted")
        pg["xy"] = slots[si]
        si += 2 if pg["depth"] == 8 else 1
    # the ground LOD page (P05b; 4-bit since P08): the next slot after the atlas
    lod = None
    if c["map"] is not None:
        if si >= len(slots):
            raise ValueError(f"{c['name']}: VRAM slots exhausted at the ground LOD page")
        lod = {"xy": slots[si]}
        si += 1
    # the impostor page (P05d, plan D22): the next free 4-bit slot; filled only when the course has impostors
    imp = {"xy": slots[si]} if si < len(slots) else None
    # CLUTs: one 256-entry row per 8-bit page (and the LOD page), then 16-entry CLUTs (one per 4-bit block, one
    # per ground tile)
    row = 0
    for pg in pages:
        if pg["depth"] == 8:
            pg["clut"] = (0, clut_ys[row])
            row += 1
    if lod:
        lod["clut"] = (0, clut_ys[row])
        row += 1
    small = []          # free 16-entry positions
    for r in range(len(clut_ys)):
        y = clut_ys[r]
        x0 = 256 if r < row else 0
        small += [(x, y) for x in range(x0, 320, 16)]
    clut = [None] * len(blks)
    k = 0
    for i in range(len(blks)):
        if depth[i] == 4:
            clut[i] = small[k]
            k += 1
        else:
            clut[i] = pages[where[i][0]]["clut"]
    tiles_clut = small[k:k + 120] if c["map"] is not None else []
    k += len(tiles_clut)
    if k > len(small):
        raise ValueError(f"{c['name']}: CLUT strip full ({k} of {len(small)})")
    return {"blocks": blks, "depth": depth, "where": where, "pages": pages, "clut": clut, "stats": stats,
            "tiles_clut": tiles_clut, "clut16_used": k, "clut16_free": len(small) - k, "lod": lod, "imp": imp,
            "clut16_spots": small[k:], "anim": anim}


def frame_pixels(data, cid, pc, k, vi):
    """Frame k of animation piece pc (texanim.py), variant vi: the target page's texels."""
    return Img.get(C.find(data, page_file(cid, pc["target"], vi))).rect(*A.frame_rect(pc, k))


def anim_block_pixels(data, cid, blks, anim, bi, vi, px, frames=True):
    """Block bi's texels as the console uploads them: each animation piece's cell holds step 0's frame (the
    console's copies replace it from the first race frame on), then (frames) every frame of those pieces, so one
    CLUT serves the block and the frames copied into it."""
    mine = [pc for pc in anim if pc["block"] == bi]
    if not mine:
        return px
    px = list(px)
    _page, bx, by, bw, _bh = blks[bi]
    W = bw * 32
    tail = []
    for pc in mine:
        f0 = frame_pixels(data, cid, pc, pc["step_frame"][0], vi)
        for j in range(pc["h"]):
            o = (pc["y"] - by * 32 + j) * W + pc["x"] - bx * 32
            px[o:o + pc["w"]] = f0[j * pc["w"]:(j + 1) * pc["w"]]
        if frames:
            for k in range(len(pc["frames"])):
                tail += frame_pixels(data, cid, pc, k, vi)
    return px + tail


def anim_table(lay):
    """-> (TexAnim rows, TexAnimStep rows) for the texture pack: per piece the descriptor, its cell in VRAM
    (halfwords), and per step the halfword position of that step's frame."""
    rows, steps = [], []
    for pc in lay["anim"]:
        if pc["where"] is None:
            continue  # kept at one frame: its cell already holds it
        page, bx, by, _bw, _bh = lay["blocks"][pc["block"]]
        pi, cx, cy = lay["where"][pc["block"]]
        pg = lay["pages"][pi]
        per = 4 if pg["depth"] == 4 else 2
        tx, ty = cx * 32 + pc["x"] - bx * 32, cy * 32 + pc["y"] - by * 32
        assert tx % per == 0 and pc["w"] % per == 0, "animation piece not on a halfword"
        rows.append({"desc": pc["desc"], "steps": len(pc["steps"]), "first": len(steps), "reserved": 0,
                     "dx": pg["xy"][0] + tx // per, "dy": pg["xy"][1] + ty, "w": pc["w"] // per, "h": pc["h"]})
        spi, scx, scy = pc["where"]
        spg = lay["pages"][spi]
        assert spg["depth"] == pg["depth"], "animation frames at another depth"
        for s in range(len(pc["steps"])):
            k = pc["step_frame"][s]
            fx, fy = scx * 32 + (k % pc["cols"]) * pc["w"], scy * 32 + (k // pc["cols"]) * pc["h"]
            steps.append({"sx": spg["xy"][0] + fx // per, "sy": spg["xy"][1] + fy})
    return rows, steps


def fit(grid, w, h):
    for y in range(0, 9 - h):
        for x in range(0, 9 - w):
            if all((x + i, y + j) not in grid for i in range(w) for j in range(h)):
                return (x, y)
    return None


def mark(grid, spot, w, h):
    for i in range(w):
        for j in range(h):
            grid.add((spot[0] + i, spot[1] + j))


def tpage_word(x, y, depth):
    return (x // 64) | ((y // 256) << 4) | ((0 if depth == 4 else 1) << 7)


def clut_word(x, y):
    return (y << 6) | (x >> 4)


def tile_texref(lay, t):
    """Ground tile t -> TexRef: cell t % 64 of ground page t / 64 (the game's BuildGridUVTable: 8 x 8 cells of 32
    texels), corners in the grid's order (x0 z0, x1 z0, x1 z1, x0 z1), inclusive texels."""
    px, py = TILE_XY[t >> 6]
    u, v = (t & 7) * 32, ((t & 63) >> 3) * 32
    out = {"tpage": tpage_word(px, py, 4), "clut": clut_word(*lay["tiles_clut"][t])}
    for k, (du, dv) in enumerate(((0, 0), (31, 0), (31, 31), (0, 31))):
        out[f"u{k}"], out[f"v{k}"] = u + du, v + dv
    return out


def texref(lay, f, bi):
    """Face -> TexRef dict: atlas UVs per slot (inclusive texels: the start edge, the end edge minus one)."""
    page, bx, by, _bw, _bh = lay["blocks"][bi]
    pi, cx, cy = lay["where"][bi]
    pg = lay["pages"][pi]
    tx = C.corners(f)
    out = {"tpage": tpage_word(pg["xy"][0], pg["xy"][1], pg["depth"]), "clut": clut_word(*lay["clut"][bi])}
    for k in range(4):
        if k >= len(tx):
            u, v = out["u2"], out["v2"]
        else:
            u = tx[k][0] - bx * 32 + cx * 32
            v = tx[k][1] - by * 32 + cy * 32
        if not (0 <= u <= 255 and 0 <= v <= 255):
            raise ValueError(f"UV out of page: {u},{v}")
        out[f"u{k}"], out[f"v{k}"] = u, v
    return out


# ---------------------------------------------------------------- texture pack (per variant)
def tex_uploads(data, c, lay, vi):
    """-> list of (x, y, w, h, halfwords), plus error statistics."""
    cid = c["id"]
    bpx = c.get("block_pixels") or (lambda b, vi: block_pixels(data, cid, b, vi))
    ups, errs = [], []
    clut_strip = [0] * (320 * CLUT_ROWS)

    def put_clut(xy, words):
        o = CLUT_YS.index(xy[1]) * 320 + xy[0]
        clut_strip[o:o + len(words)] = words
    anim, blks = lay.get("anim", []), lay["blocks"]
    page_tex = [[0] * (256 * 256) for _ in lay["pages"]]
    frame_idx = {}      # (piece, frame) -> indices in the CLUT of the piece's block (P12b, plan D42)

    def split(i, idx):
        """A block's index list (anim_block_pixels order) -> the block's part; the frames go to frame_idx."""
        n = blks[i][3] * blks[i][4] * 1024
        o = n
        for ai, pc in enumerate(anim):
            if pc["block"] != i:
                continue
            for k in range(len(pc["frames"])):
                frame_idx[ai, k] = idx[o:o + pc["w"] * pc["h"]]
                o += pc["w"] * pc["h"]
        return idx[:n]
    for pi, pg in enumerate(lay["pages"]):
        texels = page_tex[pi]
        members = [i for i in range(len(blks)) if lay["where"][i][0] == pi]
        if pg["depth"] == 8:
            allpx = []
            for i in members:
                allpx += anim_block_pixels(data, cid, blks, anim, i, vi, bpx(blks[i], vi))
            pal, _idx, mean, p99, hk = quantise(allpx, 256)
            look = {}
            for i in members:
                px = anim_block_pixels(data, cid, blks, anim, i, vi, bpx(blks[i], vi))
                for col in set(px):
                    if col not in look:
                        look[col] = 0 if (hk and col == KEY) else min(range(1 if hk else 0, len(pal)),
                                                                        key=lambda j: dist2(col, pal[j]))
                place(texels, lay, i, split(i, [look[p] for p in px]))
            errs.append(("8-bit page", len(members), mean, p99))
            put_clut(pg["clut"], [word(pal[j], hk, j) for j in range(len(pal))] + [0] * (256 - len(pal)))
        else:
            for i in members:
                pal, idx, mean, p99, hk = quantise(anim_block_pixels(data, cid, blks, anim, i, vi, bpx(blks[i], vi)), 16)
                place(texels, lay, i, split(i, idx))
                put_clut(lay["clut"][i], [word(pal[j], hk, j) for j in range(len(pal))] + [0] * (16 - len(pal)))
                errs.append(("4-bit block", 1, mean, p99))
    # the animation frames, in their strips (texanim.strip)
    for ai, pc in enumerate(anim):
        if pc["where"] is None:
            continue
        spi, scx, scy = pc["where"]
        for k in range(len(pc["frames"])):
            idx = frame_idx[ai, k]
            x0, y0 = scx * 32 + (k % pc["cols"]) * pc["w"], scy * 32 + (k // pc["cols"]) * pc["h"]
            for j in range(pc["h"]):
                o = (y0 + j) * 256 + x0
                page_tex[spi][o:o + pc["w"]] = idx[j * pc["w"]:(j + 1) * pc["w"]]
    for pi, pg in enumerate(lay["pages"]):
        ups.append(pg["xy"] + ((64 if pg["depth"] == 4 else 128), 256, pack_texels(page_tex[pi], pg["depth"])))
    if c.get("scene"):  # P11: the menu scene's CLUTs are its own rows only
        n = len(c["clut_ys"])
        assert c["clut_ys"] == CLUT_YS[:n]
        return ups + [(0, CLUT_YS[0], 320, n, clut_strip[:320 * n])], b"", errs
    keymask = b""
    if c["map"] is not None:
        _rel, _pages, ply, _par = texcensus.PAGES[NAMES[cid]]
        img = Img.get(C.find(data, ply[vi]), 320)
        mask = bytearray()
        for half in range(2):
            texels = [0] * (256 * 256)
            for t in range(64 * half, min(120, 64 * half + 64)):
                tx, ty = t % 10, t // 10
                px = img.rect(tx * 32, ty * 32, 32, 32)
                pal, idx, mean, p99, hk = quantise(px, 16)
                errs.append(("ground tile", 1, mean, p99))
                lt = t - 64 * half
                for j in range(32):
                    texels[(lt // 8 * 32 + j) * 256 + lt % 8 * 32:(lt // 8 * 32 + j) * 256 + lt % 8 * 32 + 32] = \
                        idx[j * 32:j * 32 + 32]
                put_clut(lay["tiles_clut"][t], [word(pal[k], hk, k) for k in range(len(pal))] + [0] * (16 - len(pal)))
            ups.append(TILE_XY[half] + (64, 256, pack_texels(texels, 4)))
        for t in range(120):
            tx, ty = t % 10, t // 10
            px = img.rect(tx * 32, ty * 32, 32, 32)
            for j in range(32):
                bits = 0
                for i in range(32):
                    if px[j * 32 + i] == KEY:
                        bits |= 1 << i
                mask += bits.to_bytes(4, "little")
        keymask = bytes(mask)
        if lay["lod"]:
            pal, texels, mean, p99 = lod_image(c, img)
            errs.append(("ground LOD", 16, mean, p99))
            put_clut(lay["lod"]["clut"], pal)
            ups.append(lay["lod"]["xy"] + (64, 256, pack_texels(texels, 4)))
    hud_ups, hud_errs = H.uploads(data, cid, vi)  # P08 WP5: the HUD atlas in the system slot
    ups += hud_ups
    errs += [("HUD " + n, 1, m, p) for n, m, p in hud_errs]
    ups.append((0, CLUT_YS[0], 320, 16, clut_strip[:320 * 16]))
    ups.append((0, CLUT_YS[16], 320, CLUT_ROWS - 16, clut_strip[320 * 16:]))
    return ups, keymask, errs


def lod_image(c, img):
    """The ground LOD image (P05b; the Dreamcast port's BuildGridLODTex, render_grid_d3d.c): 2 x 2 texels a ground
    tile, tile (column x, row z) at texels (2x + qx, 2z + qy); a texel is the mean of quadrant (qx, qy) of the
    tile's 32 x 32 texels without the key, or transparent when fewer than half are opaque or the tile is not
    drawn (number >= 120 or hidden on this course). 4-bit (P08): a 16-colour CLUT per 64 x 64 cell (cell = (v >> 6) * 4
    + (u >> 6) at CLUT x = 16 * cell; a far block's 8 x 8 texels never cross a cell), index 0 the key.
    -> (256 CLUT words, 256 x 256 indices, mean, worst-cell p99 error)."""
    vis = C.grid_params(c["id"])["vis"]
    quad = {}
    for t in range(120):
        tx, ty = t % 10, t // 10
        px = img.rect(tx * 32, ty * 32, 32, 32)
        for qy in range(2):
            for qx in range(2):
                acc, n = [0, 0, 0], 0
                for j in range(16):
                    for i in range(16):
                        p = px[(qy * 16 + j) * 32 + qx * 16 + i]
                        if p == KEY:
                            continue
                        for k in range(3):
                            acc[k] += p[k]
                        n += 1
                quad[t, qx, qy] = KEY if n < 128 else tuple(a // n for a in acc)
    tmap = c["map"]
    cols = []
    for z in range(128):
        for qy in range(2):
            for x in range(128):
                t = tmap[z * 256 + x]
                for qx in range(2):
                    cols.append(quad[t, qx, qy] if t < 120 and vis[t] else KEY)
    idx, clut, acc, n, worst = [0] * (256 * 256), [], 0.0, 0, 0.0
    for cell in range(16):
        u0, v0 = (cell % 4) * 64, (cell // 4) * 64
        cpx = [cols[(v0 + y) * 256 + u0 + x] for y in range(64) for x in range(64)]
        pal, cidx, mean, p99, _hk = quantise(cpx + [KEY], 16)  # one key texel more: index 0 is always the key
        for k in range(64 * 64):
            idx[(v0 + k // 64) * 256 + u0 + k % 64] = cidx[k]
        clut += [word(pal[j], True, j) for j in range(len(pal))] + [0] * (16 - len(pal))
        opaque = sum(1 for p in cpx if p != KEY)
        acc, n, worst = acc + mean * opaque, n + opaque, max(worst, p99)
    return clut, idx, acc / max(n, 1), worst


def place(texels, lay, i, idx):
    _page, _bx, _by, bw, bh = lay["blocks"][i]
    _pi, cx, cy = lay["where"][i]
    W = bw * 32
    for j in range(bh * 32):
        o = (cy * 32 + j) * 256 + cx * 32
        texels[o:o + W] = idx[j * W:(j + 1) * W]


def pack_texels(texels, depth):
    """256x256 indices -> halfwords of a 4-bit (64 wide) or 8-bit (128 wide) page; first texel in the low bits."""
    out = []
    if depth == 4:
        for o in range(0, len(texels), 4):
            out.append(texels[o] | texels[o + 1] << 4 | texels[o + 2] << 8 | texels[o + 3] << 12)
    else:
        for o in range(0, len(texels), 2):
            out.append(texels[o] | texels[o + 1] << 8)
    return out


# ---------------------------------------------------------------- sky
def sky_variants(cid):
    """Distinct sky images: (tod class, weather, file, pack tag). PickParallaxPath gives day its own image,
    night its own, and sunrise and sunset the same ("_DD"); Emerald has one."""
    if cid == 5:
        return [(1, 0, "_E.RAW", "DC")]
    L = SKY_LETTER[cid]
    out = []
    for tod, tsuf, tl in ((1, "", "D"), (3, "_N", "N"), (0, "_DD", "X")):
        for w, wsuf, wl in ((0, "", "C"), (1, "_R", "R"), (2, "_S", "S")):
            out.append((tod, w, f"_{L}{wsuf}{tsuf}.RAW", tl + wl))
    return out


def sky_image(data, cid, tod, weather, fname):
    """1664x128 24-bit with the rain-day rainbow composited (CompositeRainbowOnParallax32), then 2x2 box
    average to 832x64 -> list of 15-bit tuples."""
    raw = bytearray(open(C.find(data, SKY_DIR[cid] + "/" + fname), "rb").read())
    W = 1664
    if cid in RAINBOW_ANGLE and weather == 1 and tod == 1:
        rb = open(C.find(data, "GENERAL/RAINBOW.RAW"), "rb").read()
        pos = RAINBOW_ANGLE[cid] + W
        if pos >= 2 * W:
            pos -= 2 * W
        cx = pos * W // (2 * W)
        right = (cx + 224 - 64) % W
        left = (cx - 288) % W
        step = 0xFFFFFF // 127
        for p in range(2):
            ruv = 0
            for row in range(128):
                rr = min(ruv >> 16, 255)
                cuv = 0 if p == 0 else 0xFFFFFF
                dx = right if p == 0 else left
                for _ in range(128):
                    s = (rr * 256 + (cuv >> 16)) * 3
                    o = (row * W + dx) * 3
                    for k in range(3):
                        raw[o + k] = min(255, raw[o + k] + rb[s + k] // 2)
                    dx = (dx + 1) % W
                    cuv += step if p == 0 else -step
                ruv += step
    out = []
    for y in range(64):
        for x in range(832):
            acc = [0, 0, 0]
            for dy in range(2):
                for dx in range(2):
                    o = ((2 * y + dy) * W + 2 * x + dx) * 3
                    for k in range(3):
                        acc[k] += raw[o + k]
            out.append(tuple((a // 4) >> 3 for a in acc))
    return out


def sky_upload(px):
    """832x64 -> (palette words, panel halfwords 128x256) and errors."""
    pal, idx, mean, p99, hk = quantise(px, 256)
    texels = [0] * (256 * 256)
    for p in range(4):
        w = 256 if p < 3 else 64
        for y in range(64):
            texels[(64 * p + y) * 256:(64 * p + y) * 256 + w] = idx[y * 832 + 256 * p:y * 832 + 256 * p + w]
    return [word(pal[j], hk, j) for j in range(len(pal))] + [0] * (256 - len(pal)), pack_texels(texels, 8), \
        mean, p99
