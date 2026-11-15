#!/bin/bash
# P02: run the five race logs at several far distances with the draw census and the pose trace on.
# usage: tools/ps1/census_sweep.sh [pct ...]       default: 100 75 60 50
# Output: build/census/c<course>_f<pct>.csv (+ c<course>.poses, c<course>.trace.sha1), table on stdout.
# The state trace must be the same at every far distance (the far distance is picture-only).
set -u
here="$(cd "$(dirname "$0")" && pwd)"; root="$(cd "$here/../.." && pwd)"
cd "$root" || exit 2
pcts=("$@"); [ ${#pcts[@]} -eq 0 ] && pcts=(100 75 60 50)
mkdir -p build/census
fail=0
for c in 1 2 3 4 5; do
  unlock=(); [ "$c" = 5 ] && unlock=(--unlock)
  ref=""
  for p in "${pcts[@]}"; do
    tag="sweep_c${c}_f${p}"
    "$here/oracle.sh" --tag "$tag" ${unlock[@]+"${unlock[@]}"} -- input="tests/ps1/inputs/race_course$c.txt" \
      trace=t.bin poses=p.bin census=census.csv stop_at_finish=1 frames=30000 far_pct="$p" >/dev/null 2>&1
    run="build/oracle/runs/$tag"
    h=$(shasum "$run/t.bin" | cut -d' ' -f1)
    [ -z "$ref" ] && ref="$h"
    [ "$h" != "$ref" ] && { echo "course $c far $p: TRACE DIFFERS ($h != $ref)"; fail=1; }
    cp "$run/census.csv" "build/census/c${c}_f${p}.csv"
    [ "$p" = 100 ] && cp "$run/p.bin" "build/census/c${c}.poses"
    echo "$h" > "build/census/c${c}.trace.sha1"
    rm -rf "$run"
    echo "== course $c far $p% trace ${h:0:8}"
    python3 "$here/census_stats.py" summary "build/census/c${c}_f${p}.csv" | \
      grep -E "^(obj_drawn_part|obj_drawn_dec|poly_seen|grid_prims|water_prims|char_prims|world_prims|scene_prims|world_area|scene_area) "
  done
done
exit $fail
