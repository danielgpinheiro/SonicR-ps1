#!/bin/bash
# The run of a log name, as the suites run it (P09 WP0): prints "unlock|keys".
#
#   tools/ps1/logkeys.sh NAME          NAME = a log of tests/ps1/inputs, "attract", or either with @W-T
#
# - keys: input=<log> and its frame limit (races: to the finish), the log's own "# keys: k=v ..." header lines, and
#   for NAME@W-T the condition: weather=W (0 clear, 1 rain, 2 snow) tod=T (0 sunrise, 1 day, 2 sunset, 3 night),
#   applied where the game has chosen them, before the course loads (oracle/trace.c oracle_race_setup; gametest
#   reads the same run file).
# - unlock: --unlock when the log says so (the game's switch: all courses and characters).
set -uo pipefail
cd "$(dirname "$0")/../.."
NAME=${1:?usage: logkeys.sh NAME[@W-T]}
BASE=${NAME%%@*}
COND=; [[ "$NAME" == *@* ]] && COND=${NAME#*@}
u=; k=
if [ "$BASE" = attract ]; then
    k="frames=16000"
else
    f=tests/ps1/inputs/$BASE.txt
    [ -f "$f" ] || { echo "logkeys.sh: no input log $f" >&2; exit 4; }
    grep -q -- '--unlock' "$f" && u=--unlock
    k="input=$f frames=1700"; case "$BASE" in race_*|vs_*) k="input=$f frames=30000 stop_at_finish=1" ;; esac
    h=$(sed -n 's/^# keys: *//p' "$f" | tr '\n' ' ')
    [ -n "$h" ] && k="$k ${h% }"
fi
if [ -n "$COND" ]; then
    [[ "$COND" =~ ^[0-2]-[0-3]$ ]] || { echo "logkeys.sh: condition $COND is not W-T (W 0-2, T 0-3)" >&2; exit 4; }
    k="$k weather=${COND%-*} tod=${COND#*-}"
fi
echo "$u|$k"
