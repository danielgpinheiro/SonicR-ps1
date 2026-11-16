#!/usr/bin/env python3
"""P02: first VRAM plan per course and variant, from texcensus.py's numbers.

usage: vramplan.py [--check] [--map] [--scenario conservative|lean] build/texcensus.json

VRAM is 1024x512 16-bit pixels. Layout:
  framebuffers  (0,0) and (0,256), 320x240 each (psyqo's double buffer)
  CLUTs         (0,240) 320x16 + (0,496) 320x16: 16-entry CLUTs 20 per row; 256-entry CLUTs one per row; what does not
                fit (one CLUT per cell is an upper bound) takes one texture slot
  texture slots 22 slots of 64x256 pixels from x=320 (11 columns x 2 rows). One slot = one 4-bit
                256x256 texture page (64 cells of 32x32) or half of an 8-bit one.
Scenarios:
  conservative  cells over the error threshold of texcensus.py go to 8-bit pages; sky at half
                resolution, 8-bit
  lean          every cell 4-bit with its own 16-colour CLUT; sky at half resolution, 4-bit
--check proves that no two rectangles overlap and that everything is inside VRAM.
"""
import argparse
import json
import math

W, H = 1024, 512
SLOTS = [(320 + 64 * c, 256 * r) for r in range(2) for c in range(11)]


def need(cells, lean):
    """(4-bit slots, 8-bit slots, 16-entry CLUTs, 256-entry CLUTs) for a cell-class count."""
    n4 = cells.get("exact", 0) + cells.get("ok", 0)
    n8 = cells.get("8bit", 0)
    if lean:
        n4, n8 = n4 + n8, 0
    p8 = math.ceil(n8 / 64)
    return n4, n8, n4, p8


def plan(course, vname, v, shared, lean):
    items = []      # (name, cells4, cells8)
    tot = {"exact": 0, "ok": 0, "8bit": 0}
    for r in v["pages"]:
        if r["shared"]:
            continue    # counted whole below
        for k in tot:
            tot[k] += r["cells"][k]
    items.append(("course", tot))
    if v["tiles"]:
        items.append(("ground tiles", v["tiles"]["cells"]))
    for s, r in shared.items():
        items.append((s.split(".")[0].lower(), {k: r["cells"][k] for k in ("exact", "ok", "8bit")}))
    rects = [("framebuffer A", 0, 0, 320, 240), ("framebuffer B", 0, 256, 320, 240),
             ("CLUTs", 0, 240, 320, 16), ("CLUTs", 0, 496, 320, 16)]
    slot, c16, c256, rows = 0, 0, 0, []
    cells4 = cells8 = 0
    for name, cells in items:
        n4, n8, k16, k256 = need(cells, lean)
        cells4 += n4
        cells8 += n8
        c16 += k16
        c256 += k256
        rows.append((name, n4, n8))
    s4 = math.ceil(cells4 / 64)
    s8 = math.ceil(cells8 / 64) * 2
    sky = 1 if lean else 2     # 832x64 texels: 4-bit = 208x64 px, 8-bit = 416x64 px (7 pieces of 64x64)
    c256 += 0 if lean else 1
    c16 += 1 if lean else 0
    for kind, n in (("4-bit atlas", s4), ("8-bit atlas", s8), ("sky", sky)):
        for _ in range(n):
            if slot >= len(SLOTS):
                rects.append((kind + " (NO ROOM)", W, 0, 64, 256))
            else:
                rects.append((kind, SLOTS[slot][0], SLOTS[slot][1], 64, 256))
            slot += 1
    clut_rows = math.ceil(c16 / 20) + c256
    if clut_rows > 32:      # one CLUT per cell is an upper bound; the overflow takes a texture slot
        extra = clut_rows - 32
        rects.append(("CLUT overflow", SLOTS[slot][0], SLOTS[slot][1], 64, 256))
        slot += 1
        clut_rows = 32
        assert extra * 20 <= 4 * 256
    return {"course": course, "variant": vname, "rows": rows, "slots4": s4, "slots8": s8, "sky": sky,
            "slots_used": slot, "slots_free": len(SLOTS) - slot, "clut16": c16, "clut256": c256,
            "clut_rows": clut_rows, "rects": rects,
            "free_px": (len(SLOTS) - slot) * 64 * 256}


def check(p):
    bad = []
    rs = p["rects"]
    for i, a in enumerate(rs):
        if a[1] < 0 or a[2] < 0 or a[1] + a[3] > W or a[2] + a[4] > H:
            bad.append(f"{a[0]} outside VRAM")
        for b in rs[i + 1:]:
            if a[1] < b[1] + b[3] and b[1] < a[1] + a[3] and a[2] < b[2] + b[4] and b[2] < a[2] + a[4]:
                bad.append(f"{a[0]} overlaps {b[0]}")
    return bad


def draw(p):
    grid = [["." for _ in range(W // 32)] for _ in range(H // 32)]
    for name, x, y, w, h in p["rects"]:
        ch = {"f": "F", "C": "c", "4": "4", "8": "8", "s": "S"}[name[0]]
        for yy in range(y // 32, (y + h) // 32):
            for xx in range(x // 32, min(W, x + w) // 32):
                grid[yy][xx] = ch
    return "\n".join("".join(r) for r in grid)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("json")
    ap.add_argument("--check", action="store_true")
    ap.add_argument("--map", action="store_true")
    ap.add_argument("--scenario", default="conservative")
    a = ap.parse_args()
    d = json.load(open(a.json))
    lean = a.scenario == "lean"
    fail = 0
    print(f"scenario: {a.scenario}")
    print("| Course | Variant | 4-bit cells | 8-bit cells | 4-bit slots | 8-bit slots | Sky slots | "
          "Slots used / 22 | Free pixels | CLUTs 16 / 256 | CLUT rows / 32 | Check |")
    print("|---|---|---:|---:|---:|---:|---:|---:|---:|---|---:|---|")
    for course, variants in d["courses"].items():
        for vname, v in variants.items():
            p = plan(course, vname, v, d["shared"], lean)
            bad = check(p)
            fail |= bool(bad)
            c4 = sum(r[1] for r in p["rows"])
            c8 = sum(r[2] for r in p["rows"])
            print(f"| {course} | {vname} | {c4} | {c8} | {p['slots4']} | {p['slots8']} | {p['sky']} | "
                  f"{p['slots_used']} | {p['free_px']:,} | {p['clut16']} / {p['clut256']} | {p['clut_rows']} | "
                  f"{'OK' if not bad else '; '.join(bad)} |")
            if a.map:
                print(draw(p))
    if a.check:
        print("check:", "FAIL" if fail else "no overlap, everything inside 1024x512")
        raise SystemExit(1 if fail else 0)


if __name__ == "__main__":
    main()
