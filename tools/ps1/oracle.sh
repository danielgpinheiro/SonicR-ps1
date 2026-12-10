#!/bin/bash
# Run the host oracle (build/oracle/sonicr_oracle) on a private copy of the PC game.
#
#   tools/ps1/oracle.sh [--tag NAME] [--timeout S] [--keep] [--keep-saves] [--san] [--unlock] -- key=value ...
#
# Example (boot, idle on the title until the first attract demo ends):
#   tools/ps1/oracle.sh --tag attract -- frames=4000 trace=trace.bin
#
# - Checks the data first (tools/ps1/check_data.sh).
# - The game folder is an APFS clone of ../SonicR_Data (cp -c: copy on write), so nothing the game writes
#   reaches the user's install. The files the game itself writes (settings, key maps, ghosts) are removed from the clone so every run starts from the defaults (--keep-saves keeps them).
#   The clone is deleted when the run ends unless --keep.
# - --unlock passes the game's own --unlock switch (all courses and characters selectable).
# - The oracle is a plain command-line process: no window, no audio device, no focus change, virtual clock.
# - key=value pairs go to the run file (docs/ps1/oracle-fields.md). input= and path= are resolved against the
#   current directory; record=, trace=, poses= are written into the run folder.
# - Output: build/oracle/runs/<tag>/ (run.txt, oracle.log, sound.log, stdout.txt, traces, pictures).
# Exit: the oracle's status (0 done, 3 internal stop); 124 wall-clock timeout; 2 data or build missing; 4 usage.
set -uo pipefail
START_DIR=$PWD
cd "$(dirname "$0")/../.."
ROOT=$PWD

TAG=run
TIMEOUT=300
KEEP=0
CHAIN=${KEEP_SAVES:-0}
KEEP_SAVES=0
BIN_DIR=build/oracle
GAME_ARGS=
while [ $# -gt 0 ]; do
    case "$1" in
    --tag) TAG=${2:?}; shift 2 ;;
    --timeout) TIMEOUT=${2:?}; shift 2 ;;
    --keep) KEEP=1; shift ;;
    --keep-saves) KEEP_SAVES=1; shift ;;
    --san) BIN_DIR=build/oracle-san; shift ;;
    --unlock) GAME_ARGS=--unlock; shift ;;
    --) shift; break ;;
    -h|--help) sed -n '2,18p' "$0"; exit 0 ;;
    *) echo "oracle.sh: unknown option $1" >&2; exit 4 ;;
    esac
done
case "$TAG" in *[!A-Za-z0-9._-]*|'') echo "oracle.sh: bad tag" >&2; exit 4 ;; esac

BIN=${ORACLE_BIN:-$BIN_DIR/sonicr_oracle}
[ -x "$BIN" ] || { echo "oracle.sh: $BIN missing (make -C source/sdl ORACLE=1 -j8 CC=/usr/bin/clang)" >&2; exit 2; }
DATA=${SONICR_DATA:-${SR_DATA:-../SonicR_Data}}  # P17: SR_DATA as mkdisc.sh / srconv.py
if [ "${ORACLE_SKIP_CHECK:-0}" != 1 ]; then
    tools/ps1/check_data.sh "$DATA" >/dev/null || { echo "oracle.sh: game data not intact ($DATA)" >&2; exit 2; }
fi

RUN=$ROOT/build/oracle/runs/$TAG
# Chained runs reuse only this tag's private clone. Explicitly reject path components.
case "$TAG" in .|..) echo "oracle.sh: bad tag" >&2; exit 4 ;; esac
if [ "$CHAIN" = 1 ] && [ -d "$RUN/game" ]; then
    find "$RUN" -mindepth 1 -maxdepth 1 ! -name game -exec rm -rf {} +
    KEEP_SAVES=1
else
    rm -rf "$RUN"
    mkdir -p "$RUN"
    # APFS clone (cp -c) on macOS; a plain copy elsewhere (P17: builds on Linux)
    cp -c -R "$DATA/" "$RUN/game" 2>/dev/null || { rm -rf "$RUN/game"; cp -R "$DATA/" "$RUN/game"; } ||
        { echo "oracle.sh: copy of the game folder failed" >&2; exit 2; }
fi
[ "$CHAIN" = 1 ] && KEEP=1
if [ -n "$(find "$RUN/game" -type l -print -quit)" ]; then
    echo "oracle.sh: the clone contains symlinks (writes could reach the install)" >&2
    rm -rf "$RUN/game"
    exit 2
fi
# The source reads the music from MUSIC/ at the data root; the user's copy has it in SOUND/MUSIC.
if [ -d "$RUN/game/SOUND/MUSIC" ] && [ ! -d "$RUN/game/MUSIC" ]; then
    mv "$RUN/game/SOUND/MUSIC" "$RUN/game/MUSIC"
fi
if [ "$KEEP_SAVES" -eq 0 ]; then
    # Files the game writes (list established in docs/ps1/oracle-fields.md).
    find "$RUN/game" -maxdepth 3 \( -iname 'SONICR.INF' -o -iname 'JOYSTICK.INF' -o -iname '*.GHO' \
        -o -iname 'debug.log' \) -type f -delete
fi

{
    echo "game=$RUN/game"
    echo "out=$RUN"
    for kv in "$@"; do
        case "$kv" in
        input=/*|path=/*|path2=/*) echo "$kv" ;;
        input=*|path=*|path2=*) echo "${kv%%=*}=$START_DIR/${kv#*=}" ;;
        *=*) echo "$kv" ;;
        *) echo "oracle.sh: not key=value: $kv" >&2; exit 4 ;;
        esac
    done
} > "$RUN/run.txt" || exit 4

SR_ORACLE_RUN="$RUN/run.txt" timeout "$TIMEOUT" "$BIN" $GAME_ARGS >"$RUN/stdout.txt" 2>&1
STATUS=$?
[ "$KEEP" -eq 1 ] || rm -rf "$RUN/game"
echo "oracle.sh: $TAG exit $STATUS ($RUN)"
exit $STATUS
