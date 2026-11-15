#!/usr/bin/env python3
"""Racer lighting tables (BIN/OBJECTS/<CHAR>/*.GRD): size and error of smaller storage forms.

usage: grdcheck.py [DATA]

A table is 32 heading directions x vertices x 3 bytes (direction-major; LoadCharacterGouraud in
source/sdl/src/model_load.c). Decision D19 (gate G1, 2026-11-15): keep every direction, store 15-bit
colour. Errors are in steps of 255 against the original bytes. Prints numbers only.
"""
import glob
import os
import sys

here = os.path.dirname(os.path.abspath(__file__))
data = sys.argv[1] if len(sys.argv) > 1 else os.path.join(here, "../../../SonicR_Data")
DEFAULT5 = ("SONIC_H", "TAILS_H", "KNUCK_H", "AMY_H3", "ROBOTNIK")


def lerp_err(rows, n, step):
    tot, cnt, worst = 0, 0, 0
    for d in range(32):
        t = d % step
        if t == 0:
            continue
        a, c = rows[d - t], rows[(d - t + step) % 32]
        for i in range(n * 3):
            e = abs(rows[d][i] - (a[i] * (step - t) + c[i] * t) // step)
            tot += e
            cnt += 1
            worst = max(worst, e)
    return tot / cnt, worst


print("| Table | Vertices | Bytes | 15-bit, 32 directions: bytes, mean / worst | 16 directions + lerp: mean / worst | "
      "8 directions + lerp: mean / worst |")
print("|---|---:|---:|---|---|---|")
sums = {"raw": 0, "555": 0}
for f in sorted(glob.glob(os.path.join(data, "BIN/OBJECTS/*/*.GRD"))):
    b = open(f, "rb").read()
    n = len(b) // 96
    rows = [b[d * n * 3:(d + 1) * n * 3] for d in range(32)]
    e = [abs(x - ((x >> 3) << 3 | (x >> 5))) for x in b[:n * 96]]
    l2, l4 = lerp_err(rows, n, 2), lerp_err(rows, n, 4)
    name = os.path.basename(f)[:-4]
    if name in DEFAULT5:
        sums["raw"] += n * 96
        sums["555"] += n * 64
    print(f"| {name} | {n} | {n * 96:,} | {n * 64:,}, {sum(e) / len(e):.2f} / {max(e)} | "
          f"{l2[0]:.2f} / {l2[1]} | {l4[0]:.2f} / {l4[1]} |")
print(f"default five racers: {sums['raw']:,} bytes as on the PC, {sums['555']:,} at 15 bits "
      f"(saves {sums['raw'] - sums['555']:,})")
