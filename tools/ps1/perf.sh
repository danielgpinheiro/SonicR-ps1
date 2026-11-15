#!/bin/bash
# Frame counters of the measurement build: tools/ps1/perf.sh [OUT.csv] [--frames N] [headless.sh options...]
# Boots the PERF=1 disc headless, writes the counter block (platform/perf.hh) for every vertical blank after the
# boot to OUT.csv (default build/ps1/perf/perf.csv) and prints median / worst of the build and GPU-tail lines.
# Lines are emulator lines: PCSX-Redux models neither the GTE's nor the GPU's real timing (docs/ps1/harness.md).
set -uo pipefail
cd "$(dirname "$0")/../.."
CSV=build/ps1/perf/perf.csv; FRAMES=900; ARGS=()
case "${1:-}" in *.csv) CSV=$1; shift ;; esac
while [ $# -gt 0 ]; do
    case "$1" in
    --frames) FRAMES=${2:?}; shift 2 ;;
    *) ARGS+=("$1"); shift ;;
    esac
done
OUT=build/ps1/perf/hl/perf
[ -d "$OUT" ] && rm -r "$OUT"
tools/ps1/headless.sh --kind perf --frames "$FRAMES" --perf --out "$OUT" ${ARGS[@]+"${ARGS[@]}"} | tail -3
ST=${PIPESTATUS[0]}
[ -f "$OUT/perf.csv" ] || { echo "perf.sh: no counters (exit $ST)"; exit 2; }
cp "$OUT/perf.csv" "$CSV"
rm -r "$OUT"
python3 - "$CSV" <<'PY'
import csv, sys
rows = list(csv.DictReader(open(sys.argv[1])))
seen, per = set(), []
for r in rows:                     # one row per frame, not per vertical blank
    if r['frames'] not in seen:
        seen.add(r['frames']); per.append(r)
per = per[2:]
def stat(k):
    v = sorted(int(r[k]) for r in per)
    return '%d / %d / %d' % (v[len(v) // 2], v[int(len(v) * .95)], v[-1])
print('perf.sh: %d frames; vertical blanks a frame %s; build lines median / 95th / worst %s; GPU tail lines %s; '
      'primitives %s; slow frames %s' % (len(per), sorted(set(r['vsyncs'] for r in per)), stat('build_lines'),
                                         stat('gpu_tail'), stat('prims'), per[-1]['slow']))
print('perf.sh: ' + sys.argv[1])
PY
exit $ST
