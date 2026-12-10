#!/bin/bash
# P16 (2026-12-09): a set of input logs through tools/ps1/ps1_trace.sh, one summary line each.
#
#   tools/ps1/all_logs.sh [--quick|--full] [--redux] [--out FILE] [--keep-logs DIR] [ENTRY...]
#
# ENTRY is a log name (tests/ps1/inputs/NAME.txt, "attract", NAME@W-T) or NAME+KN: the log with a CD fault injected
# (SR_CD_TEST="K N", plan D69, ledger SR-005): S = a skipped sector, L = a late data ready, D = a swallowed answer,
# l = L with the header check off (the read before WP-HW1). An "l" entry is the proof run: it must FAIL, and the line
# says PASS when it does.
#   --quick  race_course1 menu_tour menu_roundtrip basic_pause vs_course1 menu_tour+S5        (about 5 min)
#   --full   every tests/ps1/inputs log, attract, menu_tour+S5 +L3 +D25 and the proof menu_tour+l3   (about 1 h)
#   --redux  on PCSX-Redux (--timeout 1500 a log: slow) instead of the DuckStation host (--ds, the timing of record)
# Output: one line per entry, "<PASS|FAIL> <entry> <seconds>s <verdict>", the CD line of the run under it, then a total;
# the same lines go to --out FILE. --keep-logs DIR keeps each run's full output (else in a temporary folder, deleted).
# The DuckStation host is shared with other ports' sessions: a run it refuses is retried every 30 s for SR_HOST_WAIT
# seconds (1800), then reported NOTRUN. Exit 0 when every line is PASS, 1 on any FAIL, 3 when only NOT RUN remain.
# ps1_trace.sh rebuilds gametest when needed: edit no source while this runs.
set -uo pipefail
cd "$(dirname "$0")/../.."
SET=; EMU=(--ds); OUT=; KEEPLOGS=; ENTRIES=()
while [ $# -gt 0 ]; do
    case "$1" in
    --quick) SET=quick; shift ;;
    --full) SET=full; shift ;;
    --redux) EMU=(--timeout 1500); shift ;;
    --out) OUT=${2:?}; shift 2 ;;
    --keep-logs) KEEPLOGS=${2:?}; shift 2 ;;
    -*) echo "all_logs.sh: unknown option $1" >&2; exit 4 ;;
    *) ENTRIES+=("$1"); shift ;;
    esac
done
case "$SET" in
quick) ENTRIES+=(race_course1 menu_tour menu_roundtrip basic_pause vs_course1 menu_tour+S5) ;;
full)
    for f in tests/ps1/inputs/*.txt; do ENTRIES+=("$(basename "$f" .txt)"); done
    ENTRIES+=(attract menu_tour+S5 menu_tour+L3 menu_tour+D25 menu_tour+l3) ;;
esac
[ ${#ENTRIES[@]} -gt 0 ] || { echo "usage: all_logs.sh [--quick|--full] [--redux] [--out FILE] [ENTRY...]" >&2; exit 4; }

if [ -n "$KEEPLOGS" ]; then LOGS=$KEEPLOGS; mkdir -p "$LOGS"; else LOGS=$(mktemp -d); trap 'rm -rf "$LOGS"' EXIT; fi
[ -n "$OUT" ] && : >"$OUT"
say() { echo "$*"; [ -n "$OUT" ] && echo "$*" >>"$OUT"; return 0; }

pass=0; fail=0; notrun=0; WAIT=${SR_HOST_WAIT:-1800}
for e in "${ENTRIES[@]}"; do
    name=${e%%+*}; fault=
    [ "$e" != "$name" ] && { k=${e#*+}; fault="${k:0:1} ${k:1}"; }
    log="$LOGS/${e//[^A-Za-z0-9_@+-]/_}.log"
    t0=$(date +%s)
    for try in $(seq 1 $((WAIT / 30 + 1))); do  # the DuckStation host is shared (GH3): wait for it, up to SR_HOST_WAIT s
        SR_CD_TEST=$fault timeout 1800 tools/ps1/ps1_trace.sh "$name" "${EMU[@]}" >"$log" 2>&1
        rc=$?
        grep -q 'is running (another session); NOT RUN' "$log" || break
        [ "$try" -le $((WAIT / 30)) ] && sleep 30
    done
    secs=$(($(date +%s) - t0))
    if grep -q 'is running (another session); NOT RUN' "$log"; then
        notrun=$((notrun + 1)); say "NOTRUN $e ${secs}s the shared DuckStation host stayed busy"; continue
    fi
    verdict=$(tail -1 "$log" | cut -c1-200)
    cd_line=$(grep -m1 'CD reads:' "$log" | sed 's/^ *//')
    if [ "${fault:0:1}" = l ]; then  # the proof run: the read without the header check must not reach the oracle
        if [ $rc -eq 1 ]; then st=PASS; verdict="the old read fails as required: $verdict"
        else st=FAIL; verdict="the proof run did not fail (exit $rc): the header check is no longer what guards the read"; fi
    elif [ $rc -eq 0 ]; then st=PASS
    else st=FAIL; [ $rc -eq 124 ] && verdict="timed out after 1800 s: $verdict"
    fi
    [ $st = PASS ] && pass=$((pass + 1)) || fail=$((fail + 1))
    say "$st $e ${secs}s $verdict"
    [ -n "$cd_line" ] && say "     $cd_line"
done
say "all_logs: $pass PASS, $fail FAIL, $notrun NOT RUN of ${#ENTRIES[@]}"
[ $fail -eq 0 ] || exit 1
[ $notrun -eq 0 ] || exit 3
