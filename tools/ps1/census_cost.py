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
"water off" removes the PC water-reflection mesh (about 360 primitives and 85-150 thousand pixels a frame).
"""
import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from census_stats import load, derive, pct  # noqa: E402

CPU_BUDGET, GPU_BUDGET = 565000, 1128960


def price(r, water):
    drawn = r["scene_prims"] - (0 if water else r["water_prims"])
    area = r["scene_area"] - (0 if water else r["water_area"])
    other = drawn - r["world_prims"]
    tested = r["poly_seen"] + other
    verts = 1.5 * r["poly_seen"] + 2 * other
    cpu_c = 40 * verts + 92 * tested + 179 * drawn
    cpu_l = 20 * verts + 25 * tested + 120 * drawn
    px = area + area / 16 * 10
    return drawn, area, cpu_c, cpu_l, 6545 + 495 * drawn + px, 6545 + 215 * drawn + px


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
            for water in ((True, False) if c != 5 else (True,)):
                if water and far not in (100, 60):
                    continue
                v = [price(r, water) for r in rows]

                def col(i, p):
                    return pct([x[i] for x in v], p) if p < 1 else max(x[i] for x in v)

                def pc(i, budget):
                    return f"{col(i, .95) / budget * 100:.0f} % / {col(i, 1) / budget * 100:.0f} %"
                print(f"| {c} | {far} % | {'PC' if water else 'off'} | "
                      f"{col(0, .5):.0f} / {col(0, .95):.0f} / {col(0, 1):.0f} | "
                      f"{col(1, .5) / 76800:.1f} / {col(1, 1) / 76800:.1f} | {pc(2, CPU_BUDGET)} | "
                      f"{pc(3, CPU_BUDGET)} | {pc(4, GPU_BUDGET)} | {pc(5, GPU_BUDGET)} |")


if __name__ == "__main__":
    main()
