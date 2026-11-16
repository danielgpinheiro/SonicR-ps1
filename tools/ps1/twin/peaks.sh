#!/bin/bash
# P06 WP3: pool high-water marks over every input log. Runs the twin suite with SR_TWIN_PEAKS=1
# (source/sdl/twin/peaks_twin.c) and prints, per pool, the largest extent any log reached, with the log.
#   tools/ps1/twin/peaks.sh [twin_suite.sh options]      (the suite's verdict lines go to stderr)
set -uo pipefail
cd "$(dirname "$0")/../../.."
SR_TWIN_PEAKS=1 tools/ps1/twin_suite.sh --keep "$@" >&2
st=$?
python3 - <<'PY'
import glob, os, re
best = {}
for f in sorted(glob.glob("build/oracle/runs/twin-twin-*/stdout.txt")):
    log = os.path.basename(os.path.dirname(f))[len("twin-twin-"):]
    for line in open(f, errors="replace"):
        m = re.match(r"peak (\S+) (\d+) of (\d+) \(([\d.]+)\) (\d+) of (\d+)", line)
        if m and (m.group(1) not in best or int(m.group(5)) > best[m.group(1)][0]):
            best[m.group(1)] = (int(m.group(5)), int(m.group(6)), float(m.group(4)), log)
print(f"{'pool':<26} {'peak':>8} {'of':>8} {'share':>7}  log")
for k, (u, n, fr, log) in best.items():
    print(f"{k:<26} {u:>8} {n:>8} {fr:>7.1%}  {log}")
PY
rm -rf build/oracle/runs/twin-twin-*
exit $st
