#!/usr/bin/env python3
"""P02: write the pose lists (tests/ps1/poses/course<N>.csv) from a census sweep.

usage: make_poses.py [--census build/census] [--out tests/ps1/poses] [--gap 30]

Per course: the 12 ticks with the most primitives and the 8 with the most covered area (PC far
distance, at least --gap ticks apart, no tick twice), each with the camera of that tick from the
pose trace. Numbers only: camera integers, the 4.12 view matrix, the far distance and the counts.
"""
import argparse
import csv
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from trace import Trace  # noqa: E402
from census_stats import load, derive  # noqa: E402


def pick(rows, key, n, gap, taken):
    out = []
    for r in sorted(rows, key=lambda r: -r[key]):
        if all(abs(r["tick"] - q["tick"]) >= gap for q in taken + out):
            out.append(r)
            if len(out) == n:
                break
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--census", default="build/census")
    ap.add_argument("--out", default="tests/ps1/poses")
    ap.add_argument("--gap", type=int, default=30)
    a = ap.parse_args()
    os.makedirs(a.out, exist_ok=True)
    for c in range(1, 6):
        rows = [derive(r) for r in load(f"{a.census}/c{c}_f100.csv")]
        # the countdown fly-over is not a race view: keep ticks after it (210 ticks)
        rows = [r for r in rows if r["tick"] >= 210]
        byf = pick(rows, "scene_prims", 12, a.gap, [])
        bya = pick(rows, "scene_area", 8, a.gap, byf)
        t = Trace(f"{a.census}/c{c}.poses")
        ix = t.index
        sha = open(f"{a.census}/c{c}.trace.sha1").read().strip()
        path = f"{a.out}/course{c}.csv"
        with open(path, "w", newline="") as f:
            f.write(f"# Sonic R pose list, course {c}. Source: tests/ps1/inputs/race_course{c}.txt"
                    f"{' (--unlock)' if c == 5 else ''}, state trace sha1 {sha}.\n")
            f.write("# why = faces (most primitives) or area (most covered pixels); counts at the PC far "
                    "distance, 320x240 pixels.\n")
            w = csv.writer(f)
            names = ["cam_x", "cam_y", "cam_z", "cam_ox", "cam_oy", "cam_oz", "far_clip", "clip_far"] + \
                    [f"view{i}" for i in range(16)]
            w.writerow(["why", "tick", "frame", "scene_prims", "scene_area", "world_prims", "grid_prims",
                        "char_prims"] + names)
            for why, lst in (("faces", byf), ("area", bya)):
                for r in lst:
                    row = t.row(int(r["tick"]))
                    assert row[ix["tick"]] == int(r["tick"])
                    w.writerow([why, int(r["tick"]), int(r["frame"]), int(r["scene_prims"]),
                                int(r["scene_area"]), int(r["world_prims"]), int(r["grid_prims"]),
                                int(r["char_prims"])] + [row[ix[n]] for n in names])
        print(path, len(byf) + len(bya), "poses; worst faces", int(byf[0]["scene_prims"]), "at tick",
              int(byf[0]["tick"]), "; worst area", int(bya[0]["scene_area"]))


if __name__ == "__main__":
    main()
