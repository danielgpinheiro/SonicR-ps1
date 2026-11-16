#!/bin/bash
# Every pose of tests/ps1/poses/course1.csv on the console in one headless run (P05 bench): the world counters
# per pose -> OUT/poses.csv, a picture per pose with --shots (game pixels: keep them out of the repository).
#
#   tools/ps1/world_poses.sh [--kind test|perf|release] [--shots] [--out DIR] [--no-build] [headless.sh options]
#   WATCH=g_srWorldLines:6 tools/ps1/world_poses.sh --kind perf    # more globals on the same lines (PERF: laps)
#
# Pose i is poked into g_srPose at vertical blank T0 + 60 i and read 60 blanks later (the runner prints the
# watched words every 60), after 30 frames on the same pose. The boot (load test, three packs from the CD) takes
# about 680 blanks, so T0 = 721.
cd "$(dirname "$0")/../.." || exit 2
KIND=test
OUT=
SHOTS=0
ARGS=()
while [ $# -gt 0 ]; do
    case "$1" in
    --kind) KIND=${2:?}; shift 2 ;;
    --out) OUT=${2:?}; shift 2 ;;
    --shots) SHOTS=1; shift ;;
    *) ARGS+=("$1"); shift ;;
    esac
done
OUT=${OUT:-build/ps1/$KIND/hl/poses}
N=$(($(grep -cv '^#' tests/ps1/poses/course1.csv) - 1))
T0=721
POKES=()
# the test build's water ripple restarts every frame: pictures independent of the frame count (build comparisons)
[ "$KIND" = test ] && POKES+=(--poke "g_srWaterStill=1@1")
CAPS=
for ((i = 0; i < N; i++)); do
    POKES+=(--poke "g_srPose=$i@$((T0 + 60 * i))")
    CAPS=$CAPS${CAPS:+,}$((T0 + 60 * i + 50))
done
END=$((T0 + 60 * N + 1))
[ -d "$OUT" ] && rm -r "$OUT"
mkdir -p "$(dirname "$OUT")"
CAPARG=()
[ $SHOTS -eq 1 ] && CAPARG=(--capture "$CAPS")
tools/ps1/headless.sh --kind "$KIND" --frames "$END" "${CAPARG[@]}" "${POKES[@]}" --timeout 600 \
    --watch "g_srPose,g_srWorld:28${WATCH:+,$WATCH}" --out "$OUT" ${ARGS[@]+"${ARGS[@]}"} >"$OUT.txt" 2>&1
ST=$?
grep -aE '^---' "$OUT.txt"
[ $ST -eq 0 ] || { echo "world_poses.sh: FAIL (headless.sh exit $ST; see $OUT.txt)"; exit $ST; }
python3 - "$OUT.txt" "$OUT/poses.csv" "$T0" "$N" <<'PY'
import re, sys
names = ["objects", "drawn", "faces", "flat", "back", "far", "near", "big", "dropped", "words", "words_most", "pose",
         "split", "slow_prims", "clip_drop", "cells", "rotated", "grid_blocks", "grid_tiles",
         "grid_slow", "grid_cells", "horizon", "scroll", "back_prims", "fogged", "band_rows", "fade", "easy", "impostors"]
t0, n = int(sys.argv[3]), int(sys.argv[4])
rows = {}
for l in open(sys.argv[1], errors="replace"):
    m = re.match(r"RAM (\d+) ", l)
    if not m:
        continue
    v = int(m.group(1))
    if (v - t0) % 60 or not 0 < (v - t0) // 60 <= n:
        continue
    w = [int(x) for x in re.findall(r"g_srWorld\[\d+\]=(\d+)", l)]
    rows[(v - t0) // 60 - 1] = w
bad = []
with open(sys.argv[2], "w") as f:
    f.write(",".join(names) + "\n")
    for i in range(n):
        w = rows.get(i)
        if w is None or w[11] != i:
            bad.append(f"pose {i} not read")
            continue
        f.write(",".join(map(str, w)) + "\n")
        if w[8]:
            bad.append(f"pose {i}: {w[8]} objects dropped")
most = max((rows[i][10] for i in rows), default=0)
faces = max((rows[i][2] for i in rows), default=0)
print(f"world_poses.sh: {len(rows)} poses, most faces {faces}, most buffer words {most}, -> {sys.argv[2]}")
print("world_poses.sh:", "FAIL " + "; ".join(bad) if bad else "PASS")
sys.exit(1 if bad else 0)
PY
