#!/bin/bash
# P08 pictures: the console's race frames beside the converter's preview of the same camera.
#
#   tools/ps1/ps1_shots.sh NAME ROW[,ROW...] [OUTDIR]
#
# Runs input log NAME in gametest on the windowless DuckStation host (ps1_trace.sh --ds, so the trace parity is
# checked in the same run) with SRTEST/SHOTS.TXT = the trace rows: at each one the scene holds the picture for
# 24 vertical blanks with a tag (a white cell and the shot number in 6 cells) and records the camera it drew with
# (g_srShotCam). ps1_shots.py picks each shot's dump by its tag, renders `srconv preview` at the recorded camera and
# writes one sheet per shot (preview left, console right) to OUTDIR (default: the session scratch directory given
# by $SR_SCRATCH, else build/ps1/shots). Game pictures: never commit them; delete them when read.
set -uo pipefail
cd "$(dirname "$0")/../.."
NAME=${1:?usage: ps1_shots.sh NAME ROW[,ROW...] [OUTDIR]}
ROWS=${2:?usage: ps1_shots.sh NAME ROW[,ROW...] [OUTDIR]}
OUTDIR=${3:-${SR_SCRATCH:-build/ps1/shots}}
mkdir -p "$OUTDIR"
SR_SHOTS=$ROWS tools/ps1/ps1_trace.sh "$NAME" --ds
TR=$?
python3 tools/ps1/ps1_shots.py build/ps1/gametest/ds/game build/ps1/gametest/sonicr.elf "$NAME" "$ROWS" "$OUTDIR"
SH=$?
[ -n "${SR_KEEPDS:-}" ] || rm -rf build/ps1/gametest/ds
[ $TR -eq 0 ] && [ $SH -eq 0 ]
