#!/bin/bash
# Record a full Grand Prix race on one course as an input script, with the oracle's autopilot.
#
#   tools/ps1/record_race.sh COURSE [OUT.txt] [key=value ...]     COURSE = 1..5
#
# 1. An idle race (the player does not move) gives the line of a computer racer: its trace, one lap.
# 2. The autopilot follows that line; the run records every pad word from boot (menus included).
# 3. The recorded script is replayed with the autopilot off: the two traces must be identical.
# Output: OUT.txt (default tests/ps1/inputs/race_courseN.txt). Extra key=value pairs go to the autopilot run
# (lookahead=, deadband=). Exit 0 when the race was completed (3 laps) and the replay matched.
set -uo pipefail
cd "$(dirname "$0")/../.."
C=${1:?course 1..5}
OUT=${2:-tests/ps1/inputs/race_course$C.txt}
shift; [ $# -gt 0 ] && shift
W=build/oracle/record/c$C
mkdir -p "$W" "$(dirname "$OUT")"
# Radiant Emerald is only selectable with the game's --unlock switch (which also changes the default
# character to Super Sonic); the other courses use the game's defaults (Sonic).
UNLOCK=
[ "$C" = 5 ] && UNLOCK=--unlock
# P13 WP0: UNLOCKED=1 = the game's --unlock on any course (all characters, Super Sonic first on character select);
# CHAR=K = K presses of Right on character select; SUB=0..3 = the Time Attack sub-mode (normal, reverse, balloon, tag;
# implies TA=1); REVERSE=1 = the autopilot drives the line backwards (Reverse). Autopilot keys (targets=, jump=,
# balloons=, chase=, detour=, reach=) go after OUT like lookahead=.
[ -n "${UNLOCKED:-}" ] && UNLOCK=--unlock
CHAR=${CHAR:-0}
CHAR2=${CHAR2:-1}
DELAY=${DELAY:-0}   # P13: the drive's presses DELAY frames later (another Random() draw: balloon places)
SUB=${SUB:-}
REVERSE=${REVERSE:-}
RACER=${RACER:-2}
RACER2=${RACER2:-3}
# KEYS="weather=1 tod=3" (P09): run keys of the whole recording (idle, autopilot and replay runs), written into the
# log as a "# keys:" line, which tools/ps1/logkeys.sh gives every later run of it
KEYS=${KEYS:-}
# TA=1 (P11 WP5): the drive is a Time Attack race (normal), on the line of the Grand Prix's racer RACER (the idle
# run is still a Grand Prix: a Time Attack has no computer racer to follow)
TA=${TA:-}
# VS=1 (P15b WP0): 2-player VS race (both bots drive on RACER and RACER2 lines from the GP idle run;
# VS_SUB=0 normal race, 1 balloon; VS_HORIZ=1 switches Options > Game > Split Screen to horizontal top/bottom)
VS=${VS:-}
VS_SUB=${VS_SUB:-0}
VS_HORIZ=${VS_HORIZ:-}
[ -n "$SUB" ] && [ -z "$VS" ] && TA=1

python3 tools/ps1/menu_script.py gp --course "$C" > "$W/menu.txt" || exit 4
DRIVE="$W/menu.txt"
if [ "$CHAR" != 0 ]; then DRIVE="$W/menu_char.txt"; python3 tools/ps1/menu_script.py gp --course "$C" --char-presses "$CHAR" > "$DRIVE" || exit 4; fi
if [ -n "$TA" ]; then DRIVE="$W/menu_ta.txt"; python3 tools/ps1/menu_script.py ta --course "$C" --char-presses "$CHAR" --sub "${SUB:-0}" --delay "$DELAY" > "$DRIVE" || exit 4; fi
if [ -n "$VS" ]; then
    DRIVE="$W/menu_vs.txt"
    HFLAG=(); [ -n "$VS_HORIZ" ] && HFLAG=(--horiz)
    python3 tools/ps1/menu_script.py vs --course "$C" --char-presses "$CHAR" --char2-presses "$CHAR2" --sub "$VS_SUB" ${HFLAG[@]+"${HFLAG[@]}"} --delay "$DELAY" > "$DRIVE" || exit 4
fi
tools/ps1/oracle.sh --tag rec-idle-c$C $UNLOCK --timeout 300 -- frames=9000 input="$W/menu.txt" trace=t.bin $KEYS >/dev/null || exit 1
python3 tools/ps1/trace.py path "build/oracle/runs/rec-idle-c$C/t.bin" --racer "$RACER" > "$W/path.txt" || exit 1
if [ -n "$REVERSE" ]; then tail -r "$W/path.txt" > "$W/path_r.txt" && mv "$W/path_r.txt" "$W/path.txt"; fi
BOT2=()
if [ -n "$VS" ]; then
    python3 tools/ps1/trace.py path "build/oracle/runs/rec-idle-c$C/t.bin" --racer "$RACER2" > "$W/path2.txt" || exit 1
    BOT2=(autopilot2=1 "path2=$W/path2.txt")
fi
tools/ps1/oracle.sh --tag rec-bot-c$C $UNLOCK --timeout 300 -- frames=30000 input="$DRIVE" trace=t.bin \
    autopilot=1 path="$W/path.txt" ${BOT2[@]+"${BOT2[@]}"} record=record.txt stop_at_finish=1 $KEYS "$@" >/dev/null || exit 1
{
    SUBS=(normal reverse balloon tag)
    MODE="Grand Prix"
    [ -n "$TA" ] && MODE="Time Attack (${SUBS[${SUB:-0}]})"
    [ -n "$VS" ] && MODE="VS ($([ "$VS_SUB" = 1 ] && echo balloon || echo race)${VS_HORIZ:+, horiz})"
    echo "# $MODE, course $C, full race recorded by tools/ps1/record_race.sh (autopilot on racer $RACER${VS:+ and P2 on racer $RACER2}${REVERSE:+, reversed}; char presses $CHAR${VS:+/$CHAR2}${*:+; $*})."
    echo "# Run with: tools/ps1/oracle.sh $UNLOCK -- input=<this file> trace=t.bin stop_at_finish=1${KEYS:+ $KEYS}"
    [ -n "$KEYS" ] && echo "# keys: $KEYS"
    cat "build/oracle/runs/rec-bot-c$C/record.txt"
} > "$OUT"
tools/ps1/oracle.sh --tag rec-replay-c$C $UNLOCK --timeout 300 -- frames=30000 input="$OUT" trace=t.bin stop_at_finish=1 $KEYS >/dev/null || exit 1
python3 tools/ps1/trace.py summary "build/oracle/runs/rec-replay-c$C/t.bin" | head -2
python3 tools/ps1/trace.py diff "build/oracle/runs/rec-bot-c$C/t.bin" "build/oracle/runs/rec-replay-c$C/t.bin" || exit 1
LAPS=$(python3 tools/ps1/trace.py print "build/oracle/runs/rec-replay-c$C/t.bin" -f p0_lapsCompleted | tail -1)
LAPS1=0
[ -n "$VS" ] && LAPS1=$(python3 tools/ps1/trace.py print "build/oracle/runs/rec-replay-c$C/t.bin" -f p1_lapsCompleted | tail -1)
FIN=$(python3 tools/ps1/trace.py summary "build/oracle/runs/rec-replay-c$C/t.bin" | sed -nE '1s/.*finished ([0-9]+).*/\1/p')
if [ -n "$VS" ] && [ "$VS_SUB" = 1 ]; then
    [ "$FIN" != 0 ] || { echo "record_race.sh: course $C: the VS balloon race did not finish" >&2; exit 1; }
elif [ -n "$VS" ]; then
    [ "$LAPS" -ge 3 ] || [ "$LAPS1" -ge 3 ] || { echo "record_race.sh: course $C: only $LAPS/$LAPS1 laps completed" >&2; exit 1; }
else
    case "${SUB:-0}" in
    2|3) [ "$FIN" != 0 ] || { echo "record_race.sh: course $C: the race did not finish (balloon / tag)" >&2; exit 1; } ;;
    *) [ "$LAPS" -ge 3 ] || { echo "record_race.sh: course $C: only $LAPS laps completed" >&2; exit 1; } ;;
    esac
fi
rm -rf build/oracle/runs/rec-idle-c$C build/oracle/runs/rec-bot-c$C build/oracle/runs/rec-replay-c$C "$W"
echo "record_race.sh: course $C -> $OUT ($(wc -l < "$OUT") lines)"
