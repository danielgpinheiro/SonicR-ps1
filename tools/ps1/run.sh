#!/bin/bash
# Boot check: masters the disc of one build kind, boots it headless and judges the boot words.
#
#   tools/ps1/run.sh [--kind release|test|perf] [--bios PATH] [--frames N] [--no-build]
#
# Pass = the run ended by itself, the emulator never took focus, g_srBootDone = 1, every boot test passed
# (g_srPass = 0x1f, g_srFail = 0), the frame counter advanced, the stack guard is intact and no frame after the
# boot took more than two vertical blanks. The run directory is deleted on a pass and kept on a failure.
# Exit: 0 pass, 1 a check failed, otherwise headless.sh's exit code.
set -uo pipefail
cd "$(dirname "$0")/../.."
KIND=release; FRAMES=600; ARGS=()
while [ $# -gt 0 ]; do
    case "$1" in
    --kind) KIND=${2:?}; shift 2 ;;
    --frames) FRAMES=${2:?}; shift 2 ;;
    --bios) ARGS+=(--bios "${2:?}"); shift 2 ;;
    --no-build) ARGS+=(--no-build); shift ;;
    *) echo "run.sh: unknown option $1" >&2; exit 4 ;;
    esac
done
OUT=build/ps1/$KIND/hl/run
[ -d "$OUT" ] && rm -r "$OUT"
tools/ps1/headless.sh --kind "$KIND" --frames "$FRAMES" --perf --out "$OUT" \
    --watch g_srFrame,g_srBootDone,g_srPass,g_srFail,g_srCrc ${ARGS[@]+"${ARGS[@]}"} >"build/ps1/$KIND/run.txt" 2>&1
ST=$?
grep -aE '^(SONICR|---|headless)' "build/ps1/$KIND/run.txt"
[ $ST -eq 0 ] || { echo "run.sh: FAIL (headless.sh exit $ST; see build/ps1/$KIND/run.txt and $OUT)"; exit $ST; }
python3 - "build/ps1/$KIND/run.txt" "$OUT/perf.csv" <<'PY'
import csv, re, sys
last = [l for l in open(sys.argv[1], errors='replace') if l.startswith('RAM ')][-1]
w = dict(m.groups() for m in re.finditer(r'(\w+)=(\d+)', last))
rows = list(csv.DictReader(open(sys.argv[2])))
bad = []
if w.get('g_srBootDone') != '1': bad.append('boot not done')
if w.get('g_srPass') != '31' or w.get('g_srFail') != '0': bad.append('boot tests pass=%s fail=%s' % (w.get('g_srPass'), w.get('g_srFail')))
if int(w.get('g_srFrame', 0)) < 30: bad.append('frame counter %s' % w.get('g_srFrame'))
if not rows: bad.append('no counter rows')
else:
    tail = rows[len(rows) // 2:]
    if any(r['stack_guard'] != '0' for r in rows): bad.append('stack guard broken')
    if int(tail[-1]['slow']) != int(tail[0]['slow']): bad.append('slow frames in the second half')
    if set(r['vsyncs'] for r in tail) != {'2'}: bad.append('frame is not 2 vertical blanks: %s' % sorted(set(r['vsyncs'] for r in tail)))
    print('run.sh: frames %s, build lines %s (most %s), GPU tail %s (most %s), primitives %s, stack free %s, heap %s'
          % (tail[-1]['frames'], tail[-1]['build_lines'], tail[-1]['build_most'], tail[-1]['gpu_tail'],
             tail[-1]['gpu_tail_most'], tail[-1]['prims'], tail[-1]['stack_free'], tail[-1]['heap_used']))
print('run.sh: ' + ('FAIL: ' + '; '.join(bad) if bad else 'PASS'))
sys.exit(1 if bad else 0)
PY
ST=$?
[ $ST -eq 0 ] && rm -r "$OUT"
exit $ST
