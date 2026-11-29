#!/bin/bash
# P08 WP7: one input log on the console, paced (one game tick a frame, two vertical blanks), with each race frame's
# costs recorded; the trace is still checked against the oracle's (ps1_trace.sh --ds).
#
#   tools/ps1/ps1_perf.sh NAME [CSV]
#
# Runs gametest on the windowless DuckStation host (SCPH-101, its timing is the one of record) with SRTEST/PACED.TXT,
# reads g_srPerfRec from the RAM export and writes CSV (default build/ps1/perf_NAME.csv): per race frame, lines
# (64 us, 263 a vertical blank) of logic, world, racers, objects, HUD, CPU total, the frame's GPU tail (its chain,
# waited out at the next frame's start: the measurement run does not overlap them), vertical blanks, primitive
# words, racer faces and world objects dropped for want of room. Then a summary (median / 95th / worst).
# SR_LOOK="far flat imp [water]" sets the world's look switches for the run (ps1_trace.sh).
set -euo pipefail
cd "$(dirname "$0")/../.."
NAME=${1:?usage: ps1_perf.sh NAME [CSV]}
CSV=${2:-build/ps1/perf_$NAME.csv}
rm -rf build/ps1/gametest/ds
# D63: the record runs with DuckStation's I-cache model on (the default charges no instruction fetch at all, so code
# that misses the 4 KiB cache looked free: Regal Ruin clear 662 -> 697 lines with it). SR_ICACHE=0 measures without.
if [ "${SR_ICACHE:-1}" = 1 ]; then export DS_SETTINGS="-setting CPU/RecompilerICache=true ${DS_SETTINGS:-}"; fi
if [ "${SR_REALTIME:-0}" = 1 ]; then
    SR_REALTIME=1 tools/ps1/ps1_trace.sh "$NAME" --ds --vsyncs "${VSYNCS:-200000}" --timeout 1500
else
    SR_PACED=1 tools/ps1/ps1_trace.sh "$NAME" --ds --vsyncs "${VSYNCS:-200000}" --timeout 1500
fi
python3 -I tools/ps1/ps1_perf.py build/ps1/gametest/sonicr.elf build/ps1/gametest/ds/game/ram.bin "$CSV"
rm -rf build/ps1/gametest/ds
