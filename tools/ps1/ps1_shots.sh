#!/bin/bash
# P08 pictures: the console's race frames beside the converter's preview of the same camera.
#
#   tools/ps1/ps1_shots.sh NAME ROW[,ROW...] [OUTDIR]
#   tools/ps1/ps1_shots.sh --ref NAME fFRAME[,fFRAME...] [OUTDIR]   (P11: menu frames, by the oracle's frame number)
#
# Runs input log NAME in gametest on the windowless DuckStation host (ps1_trace.sh --ds, so the trace parity is
# checked in the same run) with SRTEST/SHOTS.TXT = the trace rows: at each one the scene holds the picture for
# 24 vertical blanks with a tag (a white cell and the shot number in 6 cells) and records the camera it drew with
# (g_srShotCam). ps1_shots.py picks each shot's dump by its tag, renders `srconv preview` at the recorded camera and
# writes one sheet per shot (preview left, console right) to OUTDIR (default: the session scratch directory given
# by $SR_SCRATCH, else build/ps1/shots). Game pictures: never commit them; delete them when read.
#
# --ref (P09): the left picture is the game's own frame of the same row instead, drawn textured by the reference
# build of the oracle (`make -C source/sdl ORACLE=1 REFPIC=1`, source/sdl/oracle/refpic.c; built when missing),
# scaled from 640x480 to 320x240. NAME may carry a forced condition, NAME@W-T (tools/ps1/logkeys.sh).
set -uo pipefail
cd "$(dirname "$0")/../.."
TK=${SR_TRACE_KIND:-gametest} # P12e: SR_TRACE_KIND=gametestdbg takes the pictures on the debug overlay's build (ps1_trace.sh)
REFMODE=0
[ "${1:-}" = --ref ] && { REFMODE=1; shift; }
NAME=${1:?usage: ps1_shots.sh [--ref] NAME ROW[,ROW...] [OUTDIR]}
ROWS=${2:?usage: ps1_shots.sh [--ref] NAME ROW[,ROW...] [OUTDIR]}
OUTDIR=${3:-${SR_SCRATCH:-build/ps1/shots}}
mkdir -p "$OUTDIR"
SR_SHOTS=$ROWS tools/ps1/ps1_trace.sh "$NAME" --ds
TR=$?
REFDIR=
if [ $REFMODE -eq 1 ]; then
    PIC=build/oracle-pic/sonicr_oracle
    [ -x $PIC ] || make -C source/sdl ORACLE=1 REFPIC=1 -j8 CC=/usr/bin/clang >/dev/null || exit 2
    REF=build/twin/ref/$(shasum build/oracle/sonicr_oracle | cut -c1-12)
    # P11: f<N> entries are already the oracle's frames (menu frames have no trace row)
    case $ROWS in f*) FRAMES=$(echo "$ROWS" | tr -d f) ;; *)
    FRAMES=$(python3 - "$REF/$NAME.bin" "$ROWS" <<'PY'
import sys
sys.path.insert(0, "tools/ps1")
import trace as tr
t = tr.Trace(sys.argv[1])
print(",".join(str(t.row(int(r))[t.index["frame"]]) for r in sys.argv[2].split(",")))
PY
) ;; esac
    R=$(tools/ps1/logkeys.sh "$NAME") || exit 4
    U=${R%%|*}; KEYS=${R#*|}
    LAST=${FRAMES##*,}
    TAG=shots-ref-${NAME//@/.}
    # shellcheck disable=SC2086
    ORACLE_BIN=$PIC tools/ps1/oracle.sh --tag "$TAG" $U --timeout 600 -- $KEYS dump=$FRAMES frames=$((LAST + 1)) >/dev/null 2>&1
    REFDIR=build/oracle/runs/$TAG
    echo "ps1_shots: reference frames $FRAMES (rows $ROWS)"
fi
python3 tools/ps1/ps1_shots.py build/ps1/$TK/ds/game build/ps1/$TK/sonicr.elf "$NAME" "$ROWS" "$OUTDIR" \
    ${REFDIR:+"$REFDIR" "$FRAMES"}
SH=$?
[ -n "$REFDIR" ] && rm -rf "$REFDIR"
[ -n "${SR_KEEPDS:-}" ] || rm -rf build/ps1/$TK/ds
[ $TR -eq 0 ] && [ $SH -eq 0 ]
