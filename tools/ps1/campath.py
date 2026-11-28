#!/usr/bin/env python3
"""campath: the oracle's camera over lap 1 of a race -> CAMn.BIN for the P05 lap sweep (tools/ps1/world_sweep.sh).

    python3 -I tools/ps1/campath.py [--course N] [--out build/ps1data/CAM1.BIN] [--no-run]

Runs the oracle (tools/ps1/oracle.sh, tag campathN) on tests/ps1/inputs/race_courseN.txt with a state trace and
a pose trace. Lap 1 runs from the first tick after the countdown (intro_countdown 0) to the tick where racer 0's
lapsCompleted first reaches 1. Then it writes one pose per tick. Numbers only, no game bytes: the camera the game
computed. The file goes to build/ps1data (ignored), beside the packs, and mkdisc.sh puts it on the disc.

File: "SRCM", u32 count, u32 course, u32 0, then count rows of 32 bytes: i32 x, y, z, i16 m[9] (the view
matrix rows x / y / z, 4.12, as poses.h), u16 farClip.
"""
import os
import shutil
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "tools/ps1"))
from trace import Trace  # noqa: E402

USED = (0, 4, 8, 1, 5, 9, 2, 6, 10)


def main():
    args = sys.argv[1:]
    course = int(args[args.index("--course") + 1]) if "--course" in args else 1
    out = args[args.index("--out") + 1] if "--out" in args else os.path.join(ROOT, f"build/ps1data/CAM{course}.BIN")
    tag = f"campath{course}"
    run = os.path.join(ROOT, "build/oracle/runs", tag)
    if "--no-run" not in args:
        r = subprocess.run([os.path.join(ROOT, "tools/ps1/oracle.sh"), "--tag", tag, "--",
                            f"input=tests/ps1/inputs/race_course{course}.txt", "trace=t.bin", "poses=p.bin",
                            "stop_at_finish=1", "frames=30000"], cwd=ROOT, capture_output=True, text=True)
        if r.returncode:
            sys.exit(f"campath: oracle.sh failed ({r.returncode})\n{r.stdout[-2000:]}{r.stderr[-2000:]}")
    t, p = Trace(os.path.join(run, "t.bin")), Trace(os.path.join(run, "p.bin"))
    ti = t.index
    start = end = None
    for i in range(t.rows):
        r = t.row(i)
        if r[ti["race"]] != 1:
            continue
        if start is None and r[ti["intro_countdown"]] == 0:
            start = r[ti["tick"]]
        if start is not None and r[ti["p0_lapsCompleted"]] >= 1:
            end = r[ti["tick"]]
            break
    if start is None or end is None:
        # A course whose input log never completes a lap (race_course4/5: the scripted run crashes or stalls, trace
        # `p0_lapsCompleted` stays 0) still has a usable camera: every tick the log raced, countdown over.
        start = next((t.row(i)[ti["tick"]] for i in range(t.rows)
                      if t.row(i)[ti["race"]] == 1 and t.row(i)[ti["intro_countdown"]] == 0), None)
        end = t.row(t.rows - 1)[ti["tick"]] if t.rows else None
        if start is None or end is None or end <= start:
            sys.exit("campath: lap 1 not found in the trace, and no race frames either")
        print(f"campath: course {course}: no lap in the log, using its race frames {start}..{end}")
    pi = p.index
    rows = []
    for i in range(p.rows):
        r = p.row(i)
        if start <= r[pi["tick"]] < end:
            m = [r[pi[f"view{k}"]] for k in USED]
            rows.append(struct.pack("<iii9hH", r[pi["cam_x"]], r[pi["cam_y"]], r[pi["cam_z"]], *m, r[pi["far_clip"]]))
    os.makedirs(os.path.dirname(out), exist_ok=True)
    with open(out, "wb") as f:
        f.write(b"SRCM" + struct.pack("<III", len(rows), course, 0))
        f.write(b"".join(rows))
    print(f"campath: course {course}, lap 1 ticks {start}..{end - 1}, {len(rows)} poses, "
          f"{16 + 32 * len(rows)} bytes -> {os.path.relpath(out, ROOT)}")
    if "--keep" not in args:
        shutil.rmtree(run)


if __name__ == "__main__":
    main()
