#!/usr/bin/env python3
"""P02: price a census sweep with the workspace's cost figures (docs/3d/00-hardware/budgets.md §3-§4).

usage: census_cost.py [--census build/census]

INFERRED numbers: counts measured on the host oracle, multiplied by per-item costs that were measured
elsewhere. Nothing here is a console measurement.

CPU (budget 565,000 clocks of a 30 fps frame for rendering):
  vertices x 40 + faces tested x 92 + faces drawn x 179   (C-level loops)
  vertices x 20 + faces tested x 25 + faces drawn x 120   (lean loops)
  vertices = 1.5 x course faces tested + 2 x other primitives; tested = course faces seen + other primitives
GPU (budget 1,128,960 clocks): 6,545 clear + primitives x 495 (Gouraud-textured quad) or x 215 (flat-
  textured quad) + covered pixels x 1 + 10 per 16 pixels (texture cache).
Water "strips" (decision of gate G1, 2026-11-15) replaces the PC water-reflection mesh (about 360 Gouraud
quads and 85-150 thousand pixels a frame) by the PS1 form: WATER_ROWS x WATER_COLS flat-textured strips of
the sky over the reflection band, and one plain quad over the rest of the area below the horizon; the band
and the area below the horizon are measured per tick by the oracle (band_area, below_area).
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from census_stats import load, derive, pct  # noqa: E402

CPU_BUDGET, GPU_BUDGET = 565000, 1128960
WATER_ROWS, WATER_COLS = 8, 6      # 8 rows is the retail game's own row count


def price(r, water):
    """water: True = the PC mesh as drawn, False = the PS1 strips."""
    if water or r["water_prims"] == 0:
        strips, plain = 0, 0
        drawn = r["scene_prims"]
        area = r["scene_area"]
        px = area + area / 16 * 10
    else:
        strips = WATER_ROWS * WATER_COLS if r["band_area"] > 0 else 0
        plain = 1 if r["below_area"] > r["band_area"] else 0
        drawn = r["scene_prims"] - r["water_prims"]
        rest = r["scene_area"] - r["water_area"]
        area = rest + r["below_area"]
        # textured pixels pay the texture cache term, the plain quad does not
        px = (rest + r["band_area"]) * (1 + 10 / 16) + (r["below_area"] - r["band_area"])
    other = drawn - r["world_prims"]
    tested = r["poly_seen"] + other
    verts = 1.5 * r["poly_seen"] + 2 * other
    simple = strips + plain                 # screen-space quads: no transform, a packet write each
    cpu_c = 40 * verts + 92 * tested + 179 * drawn + 179 * simple
    cpu_l = 20 * verts + 25 * tested + 120 * drawn + 120 * simple
    fixed = 6545 + 215 * strips + 130 * plain + px
    return drawn + simple, area, cpu_c, cpu_l, fixed + 495 * drawn, fixed + 215 * drawn


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--census", default="build/census")
    a = ap.parse_args()
    print("| Course | Far | Water | Primitives med / p95 / worst | Screens of pixels med / worst | "
          "CPU C-level p95 / worst | CPU lean p95 / worst | GPU Gouraud p95 / worst | GPU flat p95 / worst |")
    print("|---|---:|---|---|---|---|---|---|---|")
    for c in range(1, 6):
        for far in (100, 75, 60, 50):
            path = f"{a.census}/c{c}_f{far}.csv"
            if not os.path.exists(path):
                continue
            rows = [derive(r) for r in load(path) if r["tick"] >= 210]
            for water in ((True, False) if c != 5 else (False,)):
                if water and far != 100:
                    continue
                v = [price(r, water) for r in rows]

                def col(i, p):
                    return pct([x[i] for x in v], p) if p < 1 else max(x[i] for x in v)

                def pc(i, budget):
                    return f"{col(i, .95) / budget * 100:.0f} % / {col(i, 1) / budget * 100:.0f} %"
                print(f"| {c} | {far} % | {'PC mesh' if water else ('strips' if c != 5 else 'none')} | "
                      f"{col(0, .5):.0f} / {col(0, .95):.0f} / {col(0, 1):.0f} | "
                      f"{col(1, .5) / 76800:.1f} / {col(1, 1) / 76800:.1f} | {pc(2, CPU_BUDGET)} | "
                      f"{pc(3, CPU_BUDGET)} | {pc(4, GPU_BUDGET)} | {pc(5, GPU_BUDGET)} |")


if __name__ == "__main__":
    main()
