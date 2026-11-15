#!/usr/bin/env python3
"""Statistics of an oracle draw census (run key census=NAME; source/sdl/oracle/census.c).

usage: census_stats.py summary FILE [--race N]        median / 95th percentile / worst per class
       census_stats.py worst FILE [-n 20] [--gap 30] [--by faces|area] [--race N]   the heaviest ticks
       census_stats.py row FILE TICK                  one tick, every column

"world" = part + dec (course geometry). Faces = primitives that reached the backend with some alpha.
Area is in pixels of a 320x240 screen, overdraw included (76,800 = one full screen).
"""
import argparse
import csv

CLASSES = ["sky", "water", "grid", "part", "dec", "ring", "char", "item", "shadow", "particle", "hud", "other"]


def load(path, race=None):
    rows = []
    with open(path) as f:
        for r in csv.DictReader(f):
            r = {k: float(v) for k, v in r.items()}
            if race is None or int(r["race"]) == race:
                rows.append(r)
    return rows


def derive(r):
    r["world_prims"] = r["part_prims"] + r["dec_prims"]
    r["world_area"] = r["part_area"] + r["dec_area"]
    r["all_prims"] = sum(r[c + "_prims"] for c in CLASSES)
    r["all_area"] = sum(r[c + "_area"] for c in CLASSES)
    r["scene_prims"] = r["all_prims"] - r["hud_prims"]
    r["scene_area"] = r["all_area"] - r["hud_area"]
    return r


def pct(vals, p):
    s = sorted(vals)
    return s[min(len(s) - 1, int(len(s) * p))]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("cmd", choices=["summary", "worst", "row"])
    ap.add_argument("file")
    ap.add_argument("tick", nargs="?", type=int)
    ap.add_argument("-n", type=int, default=20)
    ap.add_argument("--gap", type=int, default=30)
    ap.add_argument("--by", default="faces")
    ap.add_argument("--race", type=int)
    a = ap.parse_args()
    rows = [derive(r) for r in load(a.file, a.race)]
    if a.cmd == "row":
        for r in rows:
            if int(r["tick"]) == a.tick:
                for k, v in r.items():
                    if v:
                        print(f"{k}: {v:.0f}")
        return
    if a.cmd == "worst":
        key = "scene_prims" if a.by == "faces" else "scene_area"
        picked = []
        for r in sorted(rows, key=lambda r: -r[key]):
            if all(abs(r["tick"] - q["tick"]) >= a.gap for q in picked):
                picked.append(r)
                if len(picked) == a.n:
                    break
        print("tick,frame,scene_prims,scene_area,world_prims,grid_prims,char_prims")
        for r in picked:
            print(",".join(f"{r[k]:.0f}" for k in
                           ["tick", "frame", "scene_prims", "scene_area", "world_prims", "grid_prims",
                            "char_prims"]))
        return
    print(f"{len(rows)} ticks")
    print(f"{'column':22}{'median':>9}{'p95':>9}{'worst':>9}")
    cols = ["obj_tested", "obj_far", "obj_drawn_part", "obj_drawn_dec", "poly_seen", "poly_far"]
    for c in CLASSES:
        cols += [c + "_prims"]
    cols += ["part_hidden", "dec_hidden", "part_fog", "dec_fog", "world_prims", "scene_prims", "all_prims"]
    cols += [c + "_area" for c in CLASSES] + ["world_area", "scene_area", "all_area"]
    for c in cols:
        v = [r[c] for r in rows]
        if max(v) == 0:
            continue
        print(f"{c:22}{pct(v, .5):9.0f}{pct(v, .95):9.0f}{max(v):9.0f}")
    tri = [r["part_verts"] + r["dec_verts"] - 2 * r["world_prims"] - r["part_quads"] * 2 - r["dec_quads"] * 2
           for r in rows]
    print(f"{'world tris (non-quad)':22}{pct(tri, .5):9.0f}{pct(tri, .95):9.0f}{max(tri):9.0f}")


if __name__ == "__main__":
    main()
