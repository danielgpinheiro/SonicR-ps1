#!/usr/bin/env python3
"""P02: texture census of the Sonic R data — what the course faces really use and what a PlayStation
texture depth (4-bit / 8-bit CLUT) would cost in error and in VRAM.

usage: texcensus.py report [DATA]                  tables on stdout
       texcensus.py json OUT.json [DATA]           the same numbers for vramplan.py
       texcensus.py sheet OUT.png [DATA]           contact sheet of the 40 worst 32x32 cells
                                                   (original | 16 colours) — game pixels: write it to
                                                   the scratch directory only, never commit it

Page numbers of a course file -> texture files: InitIsland .. InitEmerald in
source/sdl/src/track_per_level.c. A page is 256x256 24-bit; the unit of analysis is the 32x32 cell
(86 % of the faces use exactly one). Colour key: pure green at 15 bits (IS_COLOR_KEY_RGB5).
Errors are distances in 15-bit RGB (5 bits per channel, so 1.0 = one step of one channel).
"""
import json
import os
import struct
import sys
import zlib

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import census  # noqa: E402

G = "GENERAL/"
PAGES = {  # course -> page -> (normal, snow or None)
    "Resort Island": ("ISLAND/ISLAND_E.BIN", {
        0: ("ISLAND/ISLAND04.RAW", "ISLAND/SNOW/ISL_S_04.RAW"), 1: ("ISLAND/ISLAND01.RAW", "ISLAND/SNOW/ISL_S_01.RAW"),
        2: ("ISLAND/ISLAND02.RAW", "ISLAND/SNOW/ISL_S_02.RAW"), 3: ("ISLAND/ISLAND00.RAW", "ISLAND/SNOW/ISL_S_00.RAW"),
        4: (G + "PLAYER00.RAW", None), 5: ("ISLAND/ISLAND03.RAW", "ISLAND/SNOW/ISL_S_03.RAW"),
        6: ("ISLAND/ISLAND05.RAW", "ISLAND/SNOW/ISL_S_05.RAW"), 7: (G + "MISC00.RAW", None),
        8: (G + "MISC01.RAW", None), 9: (G + "PLAYER01.RAW", None), 10: (G + "ICON00.RAW", None),
        11: (G + "ICON01.RAW", None), 12: ("ISLAND/ISLAND06.RAW", None)},
        ("ISLAND/ISLAND.PLY", "ISLAND/SNOW/ISLAND_S.PLY"), "ISLAND/PARALLAX"),
    "Radical City": ("CITY/CITY_B.BIN", {
        0: ("CITY/CITY06.RAW", "CITY/SNOW/CIT_S_06.RAW"), 1: ("CITY/CITY00.RAW", "CITY/SNOW/CIT_S_00.RAW"),
        2: ("CITY/CITY01.RAW", "CITY/SNOW/CIT_S_01.RAW"), 3: ("CITY/CITY02.RAW", "CITY/SNOW/CIT_S_02.RAW"),
        4: ("ISLAND/ISLAND03.RAW", "ISLAND/SNOW/ISL_S_03.RAW"), 5: (G + "PLAYER00.RAW", None),
        6: ("ISLAND/ISLAND05.RAW", "ISLAND/SNOW/ISL_S_05.RAW"), 7: ("CITY/CITY03.RAW", "CITY/SNOW/CIT_S_03.RAW"),
        8: ("CITY/CITY06.RAW", "CITY/SNOW/CIT_S_06.RAW"), 9: ("ISLAND/ISLAND02.RAW", None),
        10: (G + "PLAYER01.RAW", None), 11: (G + "MISC00.RAW", None), 12: (G + "MISC01.RAW", None),
        13: (G + "ICON00.RAW", None), 14: (G + "ICON01.RAW", None)},
        ("CITY/CITY.PLY", "CITY/SNOW/CITY_S.PLY"), "CITY/PARALLAX"),
    "Regal Ruin": ("RUIN/RUIN_D.BIN", {
        0: ("RUIN/RUIN00.RAW", "RUIN/SNOW/RUI_S_00.RAW"), 1: ("RUIN/RUIN01.RAW", "RUIN/SNOW/RUI_S_01.RAW"),
        2: ("RUIN/RUIN02.RAW", "RUIN/SNOW/RUI_S_02.RAW"), 3: ("RUIN/RUIN03.RAW", "RUIN/SNOW/RUI_S_03.RAW"),
        4: ("RUIN/RUIN04.RAW", None), 5: (G + "PLAYER00.RAW", None),
        6: ("ISLAND/ISLAND05.RAW", "ISLAND/SNOW/ISL_S_05.RAW"), 7: ("ISLAND/ISLAND02.RAW", None),
        8: ("CITY/CITY03.RAW", "CITY/SNOW/CIT_S_03.RAW"), 9: ("ISLAND/ISLAND03.RAW", "ISLAND/SNOW/ISL_S_03.RAW"),
        10: (G + "MISC00.RAW", None), 11: (G + "MISC01.RAW", None), 12: (G + "PLAYER01.RAW", None),
        13: (G + "ICON00.RAW", None), 14: (G + "ICON01.RAW", None)},
        ("RUIN/RUIN.PLY", "RUIN/SNOW/RUIN_S.PLY"), "RUIN/PARALLAX"),
    "Reactive Factory": ("FACTORY/FACTRY_E.BIN", {
        0: ("FACTORY/FACT00.RAW", "FACTORY/SNOW/FAC_S_00.RAW"), 1: ("FACTORY/FACT01.RAW", "FACTORY/SNOW/FAC_S_01.RAW"),
        2: ("FACTORY/FACT02.RAW", "FACTORY/SNOW/FAC_S_02.RAW"), 3: ("FACTORY/FACT03.RAW", "FACTORY/SNOW/FAC_S_03.RAW"),
        4: (G + "PLAYER00.RAW", None), 5: ("ISLAND/ISLAND02.RAW", None),
        6: ("CITY/CITY03.RAW", "CITY/SNOW/CIT_S_03.RAW"), 7: ("ISLAND/ISLAND03.RAW", "ISLAND/SNOW/ISL_S_03.RAW"),
        8: ("ISLAND/ISLAND05.RAW", "ISLAND/SNOW/ISL_S_05.RAW"), 9: (G + "MISC00.RAW", None),
        10: (G + "MISC01.RAW", None), 11: (G + "PLAYER01.RAW", None), 12: (G + "ICON00.RAW", None),
        13: (G + "ICON01.RAW", None), 14: ("FACTORY/FACT04.RAW", None)},
        ("FACTORY/FACTORY.PLY", "FACTORY/SNOW/FACTRY_S.PLY"), "FACTORY/PARALLAX"),
    "Radiant Emerald": ("EMERALD/EMRALD_B.BIN", {
        0: ("EMERALD/CAS00.RAW", None), 1: ("EMERALD/CAS01.RAW", None), 2: ("ISLAND/ISLAND05.RAW", None),
        3: ("EMERALD/CAS02.RAW", None), 4: ("ISLAND/ISLAND02.RAW", None), 5: ("CITY/CITY03.RAW", None),
        6: ("ISLAND/ISLAND03.RAW", None), 7: (G + "MISC00.RAW", None), 8: (G + "MISC01.RAW", None),
        9: (G + "PLAYER00.RAW", None), 10: (G + "PLAYER01.RAW", None), 11: (G + "ICON00.RAW", None),
        12: (G + "ICON01.RAW", None)},
        None, "EMERALD/PARALLAX"),
}
SHARED = ["PLAYER00.RAW", "PLAYER01.RAW", "MISC00.RAW", "MISC01.RAW", "ICON00.RAW", "ICON01.RAW"]
KEY = (0, 31, 0)
OK_MEAN, OK_P99 = 1.0, 4.0     # a cell is "4-bit" when a 16-colour CLUT stays within these


def load_rgb(path, w):
    b = open(path, "rb").read()
    h = len(b) // 3 // w
    px = [(b[i] >> 3, b[i + 1] >> 3, b[i + 2] >> 3) for i in range(0, w * h * 3, 3)]
    return px, h


def median_cut(hist, n):
    """hist: {(r,g,b): count} -> palette of at most n colours."""
    boxes = [list(hist.items())]
    while len(boxes) < n:
        best, bi, bax = 0, -1, 0
        for i, box in enumerate(boxes):
            if len(box) < 2:
                continue
            for ax in range(3):
                lo = min(c[0][ax] for c in box)
                hi = max(c[0][ax] for c in box)
                score = (hi - lo) * sum(c[1] for c in box) ** 0.5
                if score > best:
                    best, bi, bax = score, i, ax
        if bi < 0:
            break
        box = sorted(boxes[bi], key=lambda c: c[0][bax])
        total = sum(c[1] for c in box)
        acc, cut = 0, 1
        for k, c in enumerate(box[:-1]):
            acc += c[1]
            if acc * 2 >= total:
                cut = k + 1
                break
        else:
            cut = len(box) - 1
        boxes[bi:bi + 1] = [box[:cut], box[cut:]]
    pal = []
    for box in boxes:
        t = sum(c[1] for c in box)
        pal.append(tuple(sum(c[0][k] * c[1] for c in box) / t for k in range(3)))
    return pal


def quant_error(hist, n):
    """mean, 99th percentile and worst distance after an n-colour CLUT (the key colour kept exact)."""
    h = {c: k for c, k in hist.items() if c != KEY}
    if not h:
        return 0.0, 0.0, 0.0, {}
    slots = n - (1 if KEY in hist else 0)
    if len(h) <= slots:
        return 0.0, 0.0, 0.0, {c: c for c in h}
    pal = median_cut(h, slots)
    errs, mapping = [], {}
    for c, k in h.items():
        best, bp = 1e9, None
        for p in pal:
            d = (c[0] - p[0]) ** 2 + (c[1] - p[1]) ** 2 + (c[2] - p[2]) ** 2
            if d < best:
                best, bp = d, p
        errs.append((best ** 0.5, k))
        mapping[c] = bp
    tot = sum(k for _, k in errs)
    mean = sum(e * k for e, k in errs) / tot
    errs.sort()
    acc, p99 = 0, errs[-1][0]
    for e, k in errs:
        acc += k
        if acc >= tot * 0.99:
            p99 = e
            break
    return mean, p99, errs[-1][0], mapping


def cell_hist(px, w, cx, cy, size=32):
    h = {}
    for y in range(cy * size, cy * size + size):
        row = px[y * w + cx * size:y * w + cx * size + size]
        for c in row:
            h[c] = h.get(c, 0) + 1
    return h


class Page:
    _cache = {}

    def __init__(self, data, rel):
        self.rel = rel
        self.px, self.h = load_rgb(os.path.join(data, rel), 256)
        self.cells = {}

    @classmethod
    def get(cls, data, rel):
        if rel not in cls._cache:
            cls._cache[rel] = Page(data, rel)
        return cls._cache[rel]

    def cell(self, cx, cy):
        if (cx, cy) not in self.cells:
            h = cell_hist(self.px, 256, cx, cy)
            mean, p99, worst, mapping = quant_error(h, 16)
            self.cells[(cx, cy)] = {"colours": len(h), "key": h.get(KEY, 0), "mean": mean, "p99": p99,
                                    "worst": worst, "flat": len(h) == 1, "map": mapping, "hist": h}
        return self.cells[(cx, cy)]


def classify(c):
    if c["colours"] <= 16:
        return "exact"
    if c["mean"] <= OK_MEAN and c["p99"] <= OK_P99:
        return "ok"
    return "8bit"


def course_usage(data, name):
    rel, pages, ply, par = PAGES[name]
    c = census.parse(os.path.join(data, rel))
    used = {}   # page -> {cell: faces}
    texels = {}  # page -> set of 8x8 blocks touched (bounding boxes)
    for o in c["parts"] + c["decs"]:
        for f in o["faces"]:
            us = [u for u, v in f["uv"]]
            vs = [v for u, v in f["uv"]]
            d = used.setdefault(f["page"], {})
            b = texels.setdefault(f["page"], set())
            for cy in range(min(vs) // 32, max(vs) // 32 + 1):
                for cx in range(min(us) // 32, max(us) // 32 + 1):
                    d[(cx, cy)] = d.get((cx, cy), 0) + 1
            for by in range(min(vs) // 8, max(vs) // 8 + 1):
                for bx in range(min(us) // 8, max(us) // 8 + 1):
                    b.add((bx, by))
    return used, texels


def analyse(data):
    out = {"courses": {}, "shared": {}, "sky": {}, "thresholds": {"mean": OK_MEAN, "p99": OK_P99}}
    for name in PAGES:
        rel, pages, ply, par = PAGES[name]
        used, texels = course_usage(data, name)
        variants = {}
        for vi, vname in enumerate(("normal", "snow")):
            if vi == 1 and ply is None:
                continue
            rows = []
            for p in sorted(used):
                files = pages[p]
                f = files[vi] or files[0]
                pg = Page.get(data, f)
                cnt = {"exact": 0, "ok": 0, "8bit": 0}
                worst = []
                for cell in used[p]:
                    ci = pg.cell(*cell)
                    k = classify(ci)
                    cnt[k] += 1
                    worst.append((ci["mean"], ci["p99"], cell))
                worst.sort(reverse=True)
                rows.append({"page": p, "file": f, "faces": sum(used[p].values()), "cells_used": len(used[p]),
                             "texels_used": len(texels[p]) * 64, "cells": cnt,
                             "keyed_cells": sum(1 for cell in used[p] if pg.cell(*cell)["key"]),
                             "worst_mean": round(worst[0][0], 2), "worst_p99": round(worst[0][1], 1),
                             "shared": f.startswith(G)})
            tiles = None
            if ply:
                px, h = load_rgb(os.path.join(data, ply[vi]), 320)
                cnt = {"exact": 0, "ok": 0, "8bit": 0}
                nt = 0
                for ty in range(h // 32):
                    for tx in range(10):
                        hh = cell_hist(px, 320, tx, ty)
                        mean, p99, worst, _ = quant_error(hh, 16)
                        cnt[classify({"colours": len(hh), "mean": mean, "p99": p99})] += 1
                        nt += 1
                tiles = {"file": ply[vi], "tiles": nt, "cells": cnt}
            variants[vname] = {"pages": rows, "tiles": tiles}
        out["courses"][name] = variants
        # sky: 1664x128
        skies = sorted(f for f in os.listdir(os.path.join(data, par)) if f.upper().endswith(".RAW"))
        srows = []
        for s in skies[:3] if len(skies) > 3 else skies:
            px, h = load_rgb(os.path.join(data, par, s), 1664)
            hist = {}
            for c in px:
                hist[c] = hist.get(c, 0) + 1
            m256 = quant_error(hist, 256)
            m16 = quant_error(hist, 16)
            srows.append({"file": par + "/" + s, "w": 1664, "h": h, "colours": len(hist),
                          "err256_mean": round(m256[0], 2), "err256_p99": round(m256[1], 1),
                          "err16_mean": round(m16[0], 2), "err16_p99": round(m16[1], 1)})
        out["sky"][name] = {"files": len(skies), "sampled": srows}
    for s in SHARED:
        pg = Page.get(data, G + s)
        cnt = {"exact": 0, "ok": 0, "8bit": 0, "flat": 0}
        for cy in range(8):
            for cx in range(8):
                ci = pg.cell(cx, cy)
                if ci["flat"]:
                    cnt["flat"] += 1
                else:
                    cnt[classify(ci)] += 1
        hist = {}
        for c in pg.px:
            hist[c] = hist.get(c, 0) + 1
        m256 = quant_error(hist, 256)
        out["shared"][s] = {"cells": cnt, "colours": len(hist), "err256_mean": round(m256[0], 2),
                            "err256_p99": round(m256[1], 1)}
    return out


def vram_px(cnt):
    """VRAM pixels (16-bit words) of a set of 32x32 cells: 4-bit = 8x32, 8-bit = 16x32."""
    return (cnt["exact"] + cnt["ok"]) * 8 * 32 + cnt["8bit"] * 16 * 32


def report(a):
    print(f"A cell is 4-bit when a 16-colour CLUT has mean error <= {OK_MEAN} and 99th percentile <= {OK_P99} "
          "(15-bit RGB steps).")
    for name, variants in a["courses"].items():
        for vname, v in variants.items():
            print(f"\n== {name} ({vname})")
            print("| Page | File | Faces | Cells used /64 | 8x8 blocks used | <=16 colours | 4-bit ok | needs 8-bit | "
                  "keyed | worst mean / p99 |")
            print("|---:|---|---:|---:|---:|---:|---:|---:|---:|---|")
            tot = {"exact": 0, "ok": 0, "8bit": 0}
            for r in v["pages"]:
                c = r["cells"]
                for k in tot:
                    tot[k] += c[k]
                print(f"| {r['page']} | {r['file']} | {r['faces']} | {r['cells_used']} | "
                      f"{r['texels_used'] // 64} | {c['exact']} | {c['ok']} | {c['8bit']} | {r['keyed_cells']} | "
                      f"{r['worst_mean']} / {r['worst_p99']} |")
            n = sum(tot.values())
            print(f"course cells: {n} = {n / 64:.1f} pages; exact {tot['exact']}, 4-bit ok {tot['ok']}, "
                  f"8-bit {tot['8bit']}; VRAM mixed {vram_px(tot):,} px, all 4-bit {n * 256:,} px, "
                  f"all 8-bit {n * 512:,} px")
            if v["tiles"]:
                t = v["tiles"]
                c = t["cells"]
                print(f"ground tiles {t['file']}: {t['tiles']} tiles; <=16 colours {c['exact']}, 4-bit ok "
                      f"{c['ok']}, 8-bit {c['8bit']}; VRAM mixed {vram_px(c):,} px")
    print("\n== Shared pages (all non-flat cells counted: their users are models, sprites and the HUD)")
    for s, r in a["shared"].items():
        c = r["cells"]
        print(f"{s}: {r['colours']} colours; cells flat {c['flat']}, <=16 colours {c['exact']}, 4-bit ok "
              f"{c['ok']}, 8-bit {c['8bit']}; whole page with one 256-colour CLUT: mean {r['err256_mean']}, "
              f"p99 {r['err256_p99']}")
    print("\n== Sky images (1664x128, 24-bit; first three of each course)")
    for name, s in a["sky"].items():
        for r in s["sampled"]:
            print(f"{name}: {r['file']} ({s['files']} files) {r['colours']} colours; 256-colour CLUT mean "
                  f"{r['err256_mean']} p99 {r['err256_p99']}; 16-colour mean {r['err16_mean']} p99 {r['err16_p99']}")


def png(path, w, h, rgb):
    raw = b"".join(b"\0" + rgb[y * w * 3:(y + 1) * w * 3] for y in range(h))

    def chunk(t, d):
        return struct.pack(">I", len(d)) + t + d + struct.pack(">I", zlib.crc32(t + d))
    open(path, "wb").write(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)) +
                           chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b""))


def sheet(data, out):
    cells = []
    for name in PAGES:
        used, _ = course_usage(data, name)
        for p in used:
            f = PAGES[name][1][p][0]
            pg = Page.get(data, f)
            for cell in used[p]:
                ci = pg.cell(*cell)
                cells.append((ci["mean"], f, cell))
    seen, worst = set(), []
    for m, f, cell in sorted(cells, reverse=True):
        if (f, cell) not in seen:
            seen.add((f, cell))
            worst.append((m, f, cell))
            if len(worst) == 40:
                break
    cols, S = 8, 2
    W, H = cols * (64 * S + 8), 5 * (32 * S + 8)
    img = bytearray(b"\x30" * (W * H * 3))
    for i, (m, f, (cx, cy)) in enumerate(worst):
        pg = Page.get(data, f)
        ci = pg.cell(cx, cy)
        ox, oy = (i % cols) * (64 * S + 8) + 4, (i // cols) * (32 * S + 8) + 4
        for y in range(32):
            for x in range(32):
                c = pg.px[(cy * 32 + y) * 256 + cx * 32 + x]
                q = ci["map"].get(c, c)
                for side, col in ((0, c), (1, q)):
                    rgb = bytes(min(255, int(round(v * 255 / 31))) for v in col)
                    for sy in range(S):
                        for sx in range(S):
                            o = ((oy + y * S + sy) * W + ox + side * 32 * S + x * S + sx) * 3
                            img[o:o + 3] = rgb
    png(out, W, H, bytes(img))
    for m, f, cell in worst[:10]:
        print(f"{m:.2f} {f} cell {cell}")


def main():
    cmd = sys.argv[1] if len(sys.argv) > 1 else "report"
    here = os.path.dirname(os.path.abspath(__file__))
    args = sys.argv[2:]
    outp = args.pop(0) if cmd in ("json", "sheet") else None
    data = args[0] if args else os.path.join(here, "../../../SonicR_Data")
    if cmd == "sheet":
        sheet(data, outp)
        return
    a = analyse(data)
    if cmd == "json":
        json.dump(a, open(outp, "w"), indent=1)
    else:
        report(a)


if __name__ == "__main__":
    main()
