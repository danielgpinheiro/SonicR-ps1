#!/bin/bash
# P02 / P15b: run the five race logs (or VS=1: vs_course1..5 + vs_horiz) at several far distances with the draw census.
# usage: [VS=1] tools/ps1/census_sweep.sh [pct ...]       default: 100 75 60 50
# Output: build/census/[vs_]c<course>_f<pct>.csv (+ c<course>.poses, c<course>.trace.sha1), table on stdout.
# The state trace must be the same at every far distance (the far distance is picture-only).
set -u
here="$(cd "$(dirname "$0")" && pwd)"; root="$(cd "$here/../.." && pwd)"
cd "$root" || exit 2
pcts=("$@"); [ ${#pcts[@]} -eq 0 ] && pcts=(100 75 60 50)
VS=${VS:-}
mkdir -p build/census
fail=0
LIST=(1 2 3 4 5)
[ -n "$VS" ] && LIST=(1 2 3 4 5 h)
for c in "${LIST[@]}"; do
  unlock=(); [ "$c" = 5 ] && unlock=(--unlock)
  if [ -n "$VS" ]; then
    if [ "$c" = h ]; then log="tests/ps1/inputs/vs_horiz.txt"; pref="vs_c1h"; else log="tests/ps1/inputs/vs_course$c.txt"; pref="vs_c$c"; fi
  else
    log="tests/ps1/inputs/race_course$c.txt"; pref="c$c"
  fi
  ref=""
  for p in "${pcts[@]}"; do
    tag="sweep_${pref}_f${p}"
    "$here/oracle.sh" --tag "$tag" ${unlock[@]+"${unlock[@]}"} -- input="$log" \
      trace=t.bin poses=p.bin census=census.csv stop_at_finish=1 frames=30000 far_pct="$p" >/dev/null 2>&1
    run="build/oracle/runs/$tag"
    h=$(shasum "$run/t.bin" | cut -d' ' -f1)
    [ -z "$ref" ] && ref="$h"
    [ "$h" != "$ref" ] && { echo "$pref far $p: TRACE DIFFERS ($h != $ref)"; fail=1; }
    cp "$run/census.csv" "build/census/${pref}_f${p}.csv"
    [ "$p" = 100 ] && cp "$run/p.bin" "build/census/${pref}.poses"
    echo "$h" > "build/census/${pref}.trace.sha1"
    rm -rf "$run"
    echo "== $pref far $p% trace ${h:0:8}"
    python3 "$here/census_stats.py" summary "build/census/${pref}_f${p}.csv" | \
      grep -E "^(obj_drawn_part|obj_drawn_dec|poly_seen|grid_prims|water_prims|char_prims|world_prims|scene_prims|world_area|scene_area) "
  done
done
exit $fail
