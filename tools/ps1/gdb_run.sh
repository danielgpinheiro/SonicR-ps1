#!/bin/bash
# A GDB batch script against the port's own PCSX-Redux instance, with no window.
#
#   tools/ps1/gdb_run.sh SCRIPT.gdb [--kind release|test|perf] [--no-build] [--timeout S]
#
# Starts the stock PCSX-Redux in -cli mode on the portable instance ../pcsx-redux-sonicr (GDB port 3347, no web
# server, -2mb, OpenBIOS, muted), paused at reset; runs SCRIPT through tools/gdbw (gdb 18 cannot attach to the
# stub directly) with the build's ELF loaded; then kills its own emulator PID and empties the instance folder.
# The script must contain `target remote localhost:3347` and should end with `kill` / `quit`.
# Refuses when a PCSX-Redux is already running or the port is taken. Exit: gdb's, or 2 busy / build, 5 focus taken.
set -uo pipefail
cd "$(dirname "$0")/../.."
ROOT=$(pwd)
WS=$(cd ../.. && pwd); [ -d "$WS/emu" ] || WS=$(cd ../../.. && pwd)  # the repo, or the suite's shadow
SCRIPT=${1:?usage: gdb_run.sh SCRIPT.gdb [--kind K] [--no-build] [--timeout S]}; shift
KIND=release; NOBUILD=0; WATCHDOG=90
while [ $# -gt 0 ]; do
    case "$1" in
    --kind) KIND=${2:?}; shift 2 ;;
    --no-build) NOBUILD=1; shift ;;
    --timeout) WATCHDOG=${2:?}; shift 2 ;;
    *) echo "gdb_run.sh: unknown option $1" >&2; exit 4 ;;
    esac
done
EMU=/Applications/PCSX-Redux.app/Contents/MacOS/PCSX-Redux
INST=$WS/emu/pcsx-redux-sonicr
PORT=3347
BUILD=build/ps1/$KIND
[ -f "$SCRIPT" ] || { echo "gdb_run.sh: no $SCRIPT" >&2; exit 4; }
[ -d "$INST" ] || { echo "gdb_run.sh: no instance folder $INST (run PS1/tools/shim.sh)" >&2; exit 2; }
if pgrep -x PCSX-Redux >/dev/null 2>&1 || nc -z localhost "$PORT" 2>/dev/null; then
    echo "gdb_run.sh: PCSX-Redux is running or port $PORT is taken (another session); refusing" >&2; exit 2
fi
if [ "$NOBUILD" -eq 0 ]; then tools/ps1/mkdisc.sh "$KIND" >/dev/null || exit 2; fi
echo '{"SPU": {"Mute": true}, "emulator": {"Mcd1Inserted": false, "Mcd2Inserted": false}}' >"$INST/pcsx.json"
frontmost() { /usr/bin/osascript -e 'tell application "System Events" to get name of first application process whose frontmost is true' 2>/dev/null || echo unknown; }
FOCUS=$ROOT/$BUILD/gdb_focus.log
echo "before $(frontmost)" >"$FOCUS"
(
    cd "$INST" && exec /usr/bin/timeout "$WATCHDOG" "$EMU" -cli -testmode -interpreter -debugger -portable "$INST" \
        -bios "$WS/emu/pcsx-redux-16mb/openbios.bin" -2mb -memcard1 "$INST/mc1.mcd" -memcard2 "$INST/mc2.mcd" \
        -no-webserver -gdb -gdb-port "$PORT" -iso "$ROOT/$BUILD/game.cue" -stdout
) >"$ROOT/$BUILD/gdb_emu.log" 2>&1 &
PID=$!
trap 'kill "$PID" 2>/dev/null' INT TERM EXIT
for _ in $(seq 1 40); do nc -z localhost "$PORT" 2>/dev/null && break; sleep 0.25; done
if ! nc -z localhost "$PORT" 2>/dev/null; then
    echo "gdb_run.sh: the GDB server did not open port $PORT; last emulator lines:" >&2
    tail -5 "$ROOT/$BUILD/gdb_emu.log" >&2; ST=2
else
    echo "during $(frontmost)" >>"$FOCUS"
    /usr/bin/timeout "$WATCHDOG" tools/gdbw --batch -ex "file $BUILD/sonicr.elf" -x "$SCRIPT" 2>&1 | grep -v -E '^\[|^warning: No executable|^Reading symbols|^$'
    ST=${PIPESTATUS[0]}
fi
echo "after $(frontmost)" >>"$FOCUS"
kill "$PID" 2>/dev/null; wait "$PID" 2>/dev/null
trap - INT TERM EXIT
# The instance folder stays, its contents go (PS1/AGENTS.md "Cleanup after runs").
find "$INST" -mindepth 1 -delete
BAD=$(grep -c -E 'PCSX' "$FOCUS" || true)
echo "--- gdb_run: gdb exit $ST, emulator frontmost in $BAD of $(wc -l <"$FOCUS" | tr -d ' ') samples"
rm -f "$FOCUS" "$ROOT/$BUILD/gdb_emu.log"
[ "$BAD" -gt 0 ] && exit 5
exit $ST
