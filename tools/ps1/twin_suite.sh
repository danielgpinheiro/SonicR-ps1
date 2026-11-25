#!/bin/bash
# P06 trace suite: the host twin (build/twin/sonicr_twin, `make -C source/sdl PS1SIM=1`) against the oracle on every
# input log of tests/ps1/inputs and on the attract demos: state trace and sound log. One line per log: PASS, or the
# first differing tick and field (or sound line).
#
#   tools/ps1/twin_suite.sh [--build] [--jobs N] [--only NAME[,NAME]] [--keep]     (NAME@W-T: under a forced
#   weather and time of day, tools/ps1/logkeys.sh; never part of the default set)
#
# - The oracle's traces are cached in build/twin/ref/<SHA-1 of the oracle binary>/ (a later run only reruns the twin);
#   the oracle itself is never changed by P06 (tools/ps1/oracle_gate.sh proves it repeatable).
# - Tolerances: tools/ps1/trace_tol.txt (empty = exact; plan D25 forbids one on a race-result field).
# - The twin reads the course packs from $SONICR_PS1DATA (default build/ps1data, `srconv.py all`).
# - --build rebuilds the oracle and the twin first. Run output is deleted at the end unless --keep.
# Exit 0 when every log passes.
set -uo pipefail
cd "$(dirname "$0")/../.."
JOBS=6
ONLY=
KEEP=0
BUILD=0
while [ $# -gt 0 ]; do
    case "$1" in
    --jobs) JOBS=${2:?}; shift 2 ;;
    --only) ONLY=${2:?}; shift 2 ;;
    --keep) KEEP=1; shift ;;
    --build) BUILD=1; shift ;;
    -h|--help) sed -n '2,12p' "$0"; exit 0 ;;
    *) echo "twin_suite.sh: unknown option $1" >&2; exit 4 ;;
    esac
done
if [ $BUILD -eq 1 ]; then
    make -C source/sdl ORACLE=1 -j8 CC=/usr/bin/clang >/dev/null || { echo "twin_suite.sh: oracle build failed"; exit 2; }
    make -C source/sdl PS1SIM=1 -j8 CC=/usr/bin/clang >/dev/null || { echo "twin_suite.sh: twin build failed"; exit 2; }
fi
ORACLE=build/oracle/sonicr_oracle
TWIN=${TWIN_BIN:-build/twin/sonicr_twin}   # TWIN_BIN=build/twin-san/sonicr_twin: the SAN=1 build
for b in $ORACLE $TWIN; do [ -x $b ] || { echo "twin_suite.sh: $b missing (--build)"; exit 2; }; done
tools/ps1/check_data.sh "${SONICR_DATA:-../SonicR_Data}" >/dev/null || { echo "twin_suite.sh: game data not intact"; exit 2; }
export ORACLE_SKIP_CHECK=1
# the twin reads the course packs srconv wrote (python3 -I tools/ps1/srconv/srconv.py all)
export SONICR_PS1DATA="${SONICR_PS1DATA:-$PWD/build/ps1data}"
[ -f "$SONICR_PS1DATA/CRS1.PAK" ] || { echo "twin_suite.sh: no packs in $SONICR_PS1DATA (srconv.py all)"; exit 2; }
REF=build/twin/ref/$(shasum "$ORACLE" | cut -c1-12)
mkdir -p "$REF"

# name, unlock flag, run keys
LOGS=()
for f in tests/ps1/inputs/*.txt; do
    n=$(basename "$f" .txt)
    LOGS+=("$n|$(tools/ps1/logkeys.sh "$n")") || exit 4
done
LOGS+=("attract|$(tools/ps1/logkeys.sh attract)")
# a log under a forced condition (P09): --only NAME@W-T (tools/ps1/logkeys.sh)
for n in ${ONLY//,/ }; do
    [[ "$n" == *@* ]] && { r=$(tools/ps1/logkeys.sh "$n") || exit 4; LOGS+=("$n|$r"); }
done
want() { [ -z "$ONLY" ] || [[ ",$ONLY," == *",$1,"* ]]; }

run() { # binary-kind name unlock keys
    local kind=$1 n=$2 u=$3 keys=$4 tag
    tag=twin-$kind-${n//@/.}   # (oracle.sh tags: no @)
    if [ "$kind" = ref ]; then
        tools/ps1/oracle.sh --tag "$tag" $u --timeout 900 -- trace=t.bin $keys >/dev/null 2>&1
        local st=$?
        [ $st -eq 0 ] && cp "build/oracle/runs/$tag/t.bin" "$REF/$n.bin" && cp "build/oracle/runs/$tag/sound.log" "$REF/$n.sound" \
            && cp "build/oracle/runs/$tag/menu.log" "$REF/$n.menu" && cp "build/oracle/runs/$tag/save.bin" "$REF/$n.save"
        rm -rf "build/oracle/runs/$tag"
        return $st
    fi
    # TWIN_FILES=<dir>: each twin run logs the files the game opens to <dir>/<log>.files (P07, tools/ps1/twin/files.sh)
    SR_TWIN_FILES=${TWIN_FILES:+$TWIN_FILES/$n.files} ORACLE_BIN=$TWIN tools/ps1/oracle.sh --tag "$tag" $u --timeout 900 -- trace=t.bin $keys >/dev/null 2>&1
}

# 1. references missing from the cache, 2. the twin, both $JOBS at a time
for kind in ref twin; do
    for row in "${LOGS[@]}"; do
        IFS='|' read -r n u keys <<<"$row"
        want "$n" || continue
        [ "$kind" = ref ] && [ -s "$REF/$n.bin" ] && [ -f "$REF/$n.sound" ] && [ -f "$REF/$n.menu" ] && [ -f "$REF/$n.save" ] && continue
        while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do sleep 0.2; done
        run $kind "$n" "$u" "$keys" &
    done
    wait
done

FAIL=0
for row in "${LOGS[@]}"; do
    IFS='|' read -r n u keys <<<"$row"
    want "$n" || continue
    t=build/oracle/runs/twin-twin-${n//@/.}/t.bin
    if [ ! -s "$REF/$n.bin" ]; then echo "$n: FAIL (no oracle trace)"; FAIL=1; continue; fi
    if [ ! -s "$t" ]; then
        echo "$n: FAIL (twin run: $(tail -1 build/oracle/runs/twin-twin-${n//@/.}/stdout.txt 2>/dev/null))"; FAIL=1; continue
    fi
    out=$(python3 tools/ps1/trace.py diff "$REF/$n.bin" "$t" --tol-file tools/ps1/trace_tol.txt --max 3)
    if [ $? -ne 0 ]; then echo "$n: FAIL ${out%%$'\n'*}"; FAIL=1; continue; fi
    # the sound log (effects and music by frame) must be identical too
    if ! cmp -s "$REF/$n.sound" "build/oracle/runs/twin-twin-${n//@/.}/sound.log"; then
        echo "$n: FAIL sound log: $(diff "$REF/$n.sound" "build/oracle/runs/twin-twin-${n//@/.}/sound.log" | sed -n 2p)"; FAIL=1; continue
    fi
    # P11: and the menu log (the selection state by frame)
    if ! cmp -s "$REF/$n.menu" "build/oracle/runs/twin-twin-${n//@/.}/menu.log"; then
        echo "$n: FAIL menu log: $(diff "$REF/$n.menu" "build/oracle/runs/twin-twin-${n//@/.}/menu.log" | sed -n 2p)"; FAIL=1; continue
    fi
    # P13 WP2: and the save block at the stop (unlocks, Grand Prix tables, times)
    if ! cmp -s "$REF/$n.save" "build/oracle/runs/twin-twin-${n//@/.}/save.bin"; then
        echo "$n: FAIL save block: $(cmp "$REF/$n.save" "build/oracle/runs/twin-twin-${n//@/.}/save.bin" 2>&1 | head -1)"; FAIL=1; continue
    fi
    # every integer-maths call was compared with the oracle's expression in the run (twin/imath_twin.c)
    im=$(grep -h '^imath: atan2' "build/oracle/runs/twin-twin-${n//@/.}/stdout.txt" | sed 's/^imath: //; s/, 0 differ//')
    echo "$n: PASS (${out#equal: }, sound log $(wc -l <"$REF/$n.sound" | tr -d ' ') lines, menu log $(wc -l <"$REF/$n.menu" | tr -d ' '); ${im:-imath: no report})"
done
[ $KEEP -eq 1 ] || for row in "${LOGS[@]}"; do IFS='|' read -r n _ _ <<<"$row"; rm -rf "build/oracle/runs/twin-twin-${n//@/.}"; done
echo "twin_suite.sh: $([ $FAIL -eq 0 ] && echo PASS || echo FAIL)"
exit $FAIL
