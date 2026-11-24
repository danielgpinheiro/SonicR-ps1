"""srconv: the courses' texture animations (P12b WP0, plan D42).

The game animates textures by rewriting faces: InitAnim* (track_anim_init.c) calls RegisterAnimPolygons(page, x, w,
y, h, desc) for each group, which takes every face of `page` whose UVs (UVByte, 16.16) all lie inside the rectangle,
moves it to the descriptor's page (desc[6]) and records each corner's offset inside the rectangle. Each tick the
course's UpdateTrackWorld_* runs TickAnimation(d) (the descriptor's step a[0] and keyframe a[7], a[8]: game logic,
on the console too) and ApplyAnimationOffsets writes UV = keyframe + offset. Under SONICR_PS1 the faces are not
kept (plan D26), so before P12b the console drew every such face from its static source cell: Resort Island's
start-line flags showed the cell's near-green background (10,254,11; the game never samples it), the water and
the other groups stood still.

The console does it in VRAM instead (no face is touched): a group is cut into pieces, one per texture block it
falls in; each piece's frames (the target page's rectangles at the keyframes the steps use) are quantised with the
CLUT of the block that holds the piece and stored in free atlas cells; the block's own cell starts as step 0's
frame; when a descriptor's step changes, the scene copies that step's frame over the cell (VRAM to VRAM) before
the world is drawn (source/ps1/game/sr_course.c sr_courseTexAnim). Table: TANM / TANS in the texture pack.
"""
import os
import re

HERE = os.path.dirname(os.path.abspath(__file__))
GAME_SRC = os.path.join(HERE, "..", "..", "..", "source", "sdl", "src", "track_anim_init.c")

# g_tpageExtra per course (track_per_level.c Init*: Island 5, City 4, Ruin 9, Factory 7, Emerald 6)
EXTRA = {1: 5, 2: 4, 3: 9, 4: 7, 5: 6}
# RegisterAnimPolygons calls per course, as InitAnim* makes them: (page or None = g_tpageExtra, x, w, y, h,
# descriptor). desc0's page is patched to g_tpageExtra before its call on every course.
GROUPS = {
    1: [(None, 0xF0, 0x10, 0x20, 0x20, 0), (5, 0x40, 0x40, 0x20, 0x20, 1), (5, 0x80, 0x40, 0x00, 0x40, 2)],
    2: [(None, 0xF0, 0x10, 0x20, 0x20, 0), (8, 0x00, 0x20, 0x00, 0x20, 3), (8, 0x80, 0x40, 0x20, 0x20, 4),
        (8, 0xD0, 0x30, 0x10, 0x30, 5), (3, 0x20, 0x20, 0x20, 0x20, 6)],
    3: [(None, 0xF0, 0x10, 0x20, 0x20, 0), (4, 0x20, 0x20, 0x18, 0x28, 7)],
    4: [(None, 0xF0, 0x10, 0x20, 0x20, 0), (2, 0xC0, 0x40, 0x00, 0x40, 8), (2, 0x80, 0x40, 0x00, 0x40, 9),
        (2, 0x60, 0x20, 0x00, 0x40, 10), (2, 0x20, 0x20, 0x00, 0x40, 11)],
    5: [(None, 0xF0, 0x10, 0x20, 0x20, 0)],
}
MAX_PIECES = 16   # the console's table (game/sr_course.c SR_TANM_MAX)
MAX_STEPS = 160   # all pieces' steps together (game/sr_course.c SR_TANS_MAX)

_tables = None


def tables():
    """-> (descriptor rows, ROM words) read from the game's source, the single definition."""
    global _tables
    if _tables is None:
        src = open(GAME_SRC).read()
        body = re.search(r"s_animRomData\[(\d+)\] = \{[^\n]*\n(.*?)\};", src, re.S)
        rom = [int(x, 0) for x in body.group(2).replace("\n", "").split(",") if x.strip()]
        assert len(rom) == int(body.group(1)), "s_animRomData length"
        tab = re.search(r"g_animDescTable\[12 \* 10\] = \{[^\n]*\n(.*?)\};", src, re.S).group(1)
        descs = []
        for line in tab.strip().split("\n"):
            f = [x.strip() for x in line.split(",") if x.strip()]
            descs.append([int(re.sub(r".*AROM\((0x[0-9A-Fa-f]+)\).*", r"\1", x), 0) for x in f])
        assert len(descs) == 12 and all(len(d) == 10 for d in descs), "g_animDescTable shape"
        _tables = (descs, rom)
    return _tables


def _rom_at(rom, va):
    return (va - 0x4FF204) // 4


def groups(cid):
    """-> list of dicts: desc, page (source), x, y, w, h (texels), target (page), steps (per step: keyframe x, y
    in texels, the descriptor's a[7] / a[8] >> 16 after TickAnimation reaches that step)."""
    descs, rom = tables()
    out = []
    for page, x, w, y, h, di in GROUPS.get(cid, []):
        d = descs[di]
        page = EXTRA[cid] if page is None else page
        target = EXTRA[cid] if di == 0 else d[6]
        seq = [rom[_rom_at(rom, d[4]) + k] for k in range(d[1])]
        base = _rom_at(rom, d[5])
        steps = [(rom[base + 2 * k] >> 16, rom[base + 2 * k + 1] >> 16) for k in seq]
        out.append({"desc": di, "page": page, "x": x, "y": y, "w": w, "h": h, "target": target, "steps": steps})
    return out


def _uvb(b):
    """track_geometry.c UVByte: the 16.16 coordinate of a UV byte."""
    return (b << 16) + (0xFFFF if b & 1 else 0)


def registered(f, g):
    """RegisterAnimPolygons' test for one face: its page, every UV inside the rectangle (inclusive bounds)."""
    if f["page"] != g["page"]:
        return False
    lx, ly = g["x"] << 16, g["y"] << 16
    hx, hy = ((g["x"] + g["w"]) << 16) - 1, ((g["y"] + g["h"]) << 16) - 1
    return all(lx <= _uvb(u) <= hx and ly <= _uvb(v) <= hy for u, v in f["uv"])


def pieces(c, blks, face_rect, block_of):
    """-> list of pieces: dict desc, group index, block index, x, y, w, h (the source rectangle in texels), steps,
    frames (distinct keyframes), step_frame (frame index per step), faces (the registered faces in it).
    Raises when a registered face crosses pieces or another face would see the animated texels."""
    gs = groups(c["id"])
    faces = [f for p in c["parts"] for f in p["faces"]] + [f for d in c["decs"] for f in d["faces"]]
    out = []
    for gi, g in enumerate(gs):
        reg = [f for f in faces if registered(f, g)]
        by_block = {}
        for f in reg:
            by_block.setdefault(block_of(blks, f), []).append(f)
        for bi in sorted(by_block):
            page, bx, by, bw, bh = blks[bi]
            x0, y0 = max(g["x"], bx * 32), max(g["y"], by * 32)
            x1, y1 = min(g["x"] + g["w"], (bx + bw) * 32), min(g["y"] + g["h"], (by + bh) * 32)
            frames = sorted(set(g["steps"]))
            out.append({"desc": g["desc"], "group": gi, "block": bi, "x": x0, "y": y0, "w": x1 - x0, "h": y1 - y0,
                        "target": g["target"], "gx": g["x"], "gy": g["y"], "steps": g["steps"], "frames": frames,
                        "step_frame": [frames.index(s) for s in g["steps"]], "faces": by_block[bi]})
    # a face that is not registered must not sample a piece: on the console it would see the animated texels
    for pc in out:
        page = blks[pc["block"]][0]
        for f in faces:
            if f["page"] != page or any(f is r for r in pc["faces"]):
                continue
            if any(registered(f, g) for g in gs):
                continue
            fx0, fy0, fx1, fy1 = face_rect(f)
            if fx0 < pc["x"] + pc["w"] and pc["x"] < fx1 and fy0 < pc["y"] + pc["h"] and pc["y"] < fy1:
                raise ValueError(f"course {c['id']}: a face that is not animated samples animation piece "
                                 f"desc {pc['desc']} at ({pc['x']},{pc['y']})")
    if len(out) > MAX_PIECES or sum(len(p["steps"]) for p in out) > MAX_STEPS:
        raise ValueError(f"course {c['id']}: {len(out)} animation pieces / steps over the console's table")
    return out


def frame_rect(pc, k):
    """Frame k of a piece -> (x, y, w, h) on the target page."""
    kx, ky = pc["frames"][k]
    return kx + pc["x"] - pc["gx"], ky + pc["y"] - pc["gy"], pc["w"], pc["h"]


def strip(pc):
    """Where a piece's frames are stored: (columns, cells wide, cells high); frame k at (k % cols, k // cols)."""
    n = len(pc["frames"])
    cols = max(1, min(n, 256 // pc["w"]))
    rows = (n + cols - 1) // cols
    cw, ch = (cols * pc["w"] + 31) // 32, (rows * pc["h"] + 31) // 32
    if cw > 8 or ch > 8:
        raise ValueError(f"animation piece desc {pc['desc']}: {n} frames of {pc['w']}x{pc['h']} exceed a page")
    return cols, cw, ch


def keep_frames(pc, n):
    """Keep at most n of a piece's frames (texanim's VRAM budget, tex.layout): the frames of steps 0, s, 2s, ...
    (s = steps / n); every step shows the kept frame of the last kept step at or before it. n >= its frames: all."""
    if "all_frames" not in pc:
        pc["all_frames"], pc["all_step_frame"] = pc["frames"], pc["step_frame"]
    frames, sf = pc["all_frames"], pc["all_step_frame"]
    if n >= len(frames):
        pc["frames"], pc["step_frame"] = frames, sf
        return
    steps = len(sf)
    stride = max(1, -(-steps // n))
    keep_steps = list(range(0, steps, stride))
    kept = sorted(set(sf[s] for s in keep_steps))[:n]
    pc["frames"] = [frames[k] for k in kept]
    out = []
    for s in range(steps):
        last = max(k for k in keep_steps if k <= s)
        out.append(kept.index(sf[last]) if sf[last] in kept else 0)
    pc["step_frame"] = out
