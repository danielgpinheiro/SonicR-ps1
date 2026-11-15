#!/bin/bash
# P01 exit gate: every input log twice (traces must be byte-identical), and the attract demos.
#
#   tools/ps1/oracle_gate.sh [--san]
#
# Prints one line per log: name, ticks, laps of player 1, trace SHA-1, SAME / DIFFERENT.
# Exit 0 when every pair is identical and every full race counts 3 laps.
set -uo pipefail
cd "$(dirname "$0")/../.."
SAN=${1:-}
FAIL=0
run() { # tag, unlock, args...
    local tag=$1 unlock=$2; shift 2
    tools/ps1/oracle.sh --tag "$tag" $SAN $unlock --timeout 900 -- trace=t.bin "$@" >/dev/null
}
for f in tests/ps1/inputs/*.txt; do
    name=$(basename "$f" .txt)
    unlock=; grep -q -- '--unlock' "$f" && unlock=--unlock
    extra="frames=1700"; case "$name" in race_*) extra="frames=30000 stop_at_finish=1" ;; esac
    run "gate-$name-a" "$unlock" input="$f" $extra; ra=$?
    run "gate-$name-b" "$unlock" input="$f" $extra; rb=$?
    a=build/oracle/runs/gate-$name-a/t.bin; b=build/oracle/runs/gate-$name-b/t.bin
    sa=$(shasum "$a" | cut -c1-40); sb=$(shasum "$b" | cut -c1-40)
    rows=$(python3 tools/ps1/trace.py info "$a" | sed -n 's/.* \([0-9]*\) rows.*/\1/p' | head -1)
    laps=$(python3 tools/ps1/trace.py print "$a" -f race,p0_lapsCompleted | awk '$1==1{l=$2} END{print l}')
    verdict=SAME; [ "$sa" = "$sb" ] && [ "$ra" = 0 ] && [ "$rb" = 0 ] || { verdict=DIFFERENT; FAIL=1; }
    case "$name" in race_*) [ "$laps" -ge 3 ] || { verdict="$verdict,LAPS"; FAIL=1; } ;; esac
    echo "$name ticks=$rows laps=$laps sha1=$sa $verdict"
    rm -rf "build/oracle/runs/gate-$name-a" "build/oracle/runs/gate-$name-b"
done
# Attract mode: idle from boot until the five demo files have played.
run gate-attract-a "" frames=16000; run gate-attract-b "" frames=16000
a=build/oracle/runs/gate-attract-a/t.bin; b=build/oracle/runs/gate-attract-b/t.bin
sa=$(shasum "$a" | cut -c1-40); sb=$(shasum "$b" | cut -c1-40)
verdict=SAME; [ "$sa" = "$sb" ] || { verdict=DIFFERENT; FAIL=1; }
echo "attract sha1=$sa $verdict"
python3 tools/ps1/trace.py summary "$a" | grep '^race'
rm -rf build/oracle/runs/gate-attract-a build/oracle/runs/gate-attract-b
exit $FAIL
