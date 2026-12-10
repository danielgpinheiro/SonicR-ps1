#!/bin/bash
# Second opinion: boot the disc through the retail SCPH-101 BIOS in DuckStation, with no window.
#
#   tools/ps1/ds_boot.sh [--kind release|test|perf|game|gametest|gamedbg|gametestdbg] [--frames N] [--no-build] [--fastboot] [--keep]
#
# Runs the workspace's windowless DuckStation regression-test host (emu/duckstation-gh3-headless/
# duckstation-regtest: stock emulation core, software renderer, null audio, no window; built for the GH3 port) —
# never the DuckStation application, and never while either is already running (another session's run).
# The BIOS intro runs in full unless --fastboot. Evidence: the host's RAM export at the end of the run (the boot
# words and the counter block, read through `nm`), its frame dumps (PNG) and the frontmost application sampled
# every second. DS_CAPTURE=PATH.wav records the console's audio output (the SPU's mix, CD audio included; the host's
# audio-only capture, emulated time; P10). Exit: 0 pass, 1 a check failed, 2 busy / missing / host error, 3 watchdog, 5 focus taken.
set -uo pipefail
cd "$(dirname "$0")/../.."
ROOT=$(pwd)
WS=$(cd ../.. && pwd); [ -d "$WS/emu" ] || WS=$(cd ../../.. && pwd)  # the repo, or the suite's shadow
KIND=release; FRAMES=1800; NOBUILD=0; FAST=false; KEEP=0
while [ $# -gt 0 ]; do
    case "$1" in
    --kind) KIND=${2:?}; shift 2 ;;
    --frames) FRAMES=${2:?}; shift 2 ;;
    --no-build) NOBUILD=1; shift ;;
    --fastboot) FAST=true; shift ;;
    --keep) KEEP=1; shift ;;
    *) echo "ds_boot.sh: unknown option $1" >&2; exit 4 ;;
    esac
done
HOST=$WS/emu/duckstation-gh3-headless/duckstation-regtest
BIOSDIR=$WS/data/bios
[ -x "$HOST" ] || { echo "ds_boot.sh: no $HOST" >&2; exit 2; }
[ -f "$BIOSDIR/SCPH101.BIN" ] || { echo "ds_boot.sh: no $BIOSDIR/SCPH101.BIN" >&2; exit 2; }
for name in DuckStation duckstation-regtest; do
    if pgrep -x "$name" >/dev/null 2>&1; then echo "ds_boot.sh: $name is running (another session); NOT RUN" >&2; exit 2; fi
done
BUILD=build/ps1/$KIND
if [ "$NOBUILD" -eq 0 ]; then tools/ps1/mkdisc.sh "$KIND" >/dev/null || exit 2; fi
OUT=$ROOT/$BUILD/ds
[ -d "$OUT" ] && rm -r "$OUT"
mkdir -p "$OUT"

CARD_SETTINGS=()
for slot in 1 2; do
    var=CARD$slot
    path=${!var:-}
    if [ -n "$path" ]; then
        path=$(realpath "$path") && [ -f "$path" ] || exit 4
        CARD_SETTINGS+=(-setting "MemoryCards/Card${slot}Type=Shared" -setting "MemoryCards/Card${slot}Path=$path")
    else
        CARD_SETTINGS+=(-setting "MemoryCards/Card${slot}Type=None")
    fi
done

frontmost() { /usr/bin/osascript -l JavaScript -e 'ObjC.import("AppKit"); ObjC.unwrap($.NSWorkspace.sharedWorkspace.frontmostApplication.localizedName)' 2>/dev/null || echo unknown; }
echo "before $(frontmost)" >"$OUT/focus.log"
/usr/bin/timeout $((FRAMES / 20 > 120 ? FRAMES / 20 : 120)) "$HOST" -frames "$FRAMES" -dumpdir "$OUT" -dumpinterval ${DS_DUMPINTERVAL:-$((FRAMES - 2))} -renderer Software \
    -console -log Info -setting Main/EmulationSpeed=0 -setting GPU/UseThread=false \
    -setting "BIOS/SearchDirectory=$BIOSDIR" -setting BIOS/PathNTSCU=SCPH101.BIN -setting "BIOS/PatchFastBoot=$FAST" \
    -setting BIOS/TTYLogging=true "${CARD_SETTINGS[@]}" ${DS_SETTINGS:-} ${DS_CAPTURE:+-capture "$DS_CAPTURE"} "$ROOT/$BUILD/game.cue" >"$OUT/run.log" 2>&1 &
PID=$!
trap 'kill "$PID" 2>/dev/null' INT TERM
ticks=0
while kill -0 "$PID" 2>/dev/null; do
    sleep 0.25
    ticks=$((ticks + 1))
    [ $((ticks % 4)) -eq 0 ] && echo "during $(frontmost)" >>"$OUT/focus.log"
done
wait "$PID"; ST=$?
echo "after $(frontmost)" >>"$OUT/focus.log"
trap - INT TERM
FOCUS_BAD=$(grep -c -i -E 'duckstation' "$OUT/focus.log" || true)
grep -a -E 'SONICR' "$OUT/run.log" "$OUT"/game/*.log 2>/dev/null | sed 's/^[^:]*://' | sort -u | head -12
echo "--- ds_boot $KIND: exit $ST, $FRAMES frames, focus samples $(wc -l <"$OUT/focus.log" | tr -d ' '), DuckStation frontmost in $FOCUS_BAD"
[ "$FOCUS_BAD" -gt 0 ] && { echo "ds_boot.sh: THE EMULATOR TOOK FOCUS" >&2; exit 5; }
[ "$ST" -eq 124 ] && { echo "ds_boot.sh: watchdog" >&2; exit 3; }
[ -f "$OUT/game/ram.bin" ] || { echo "ds_boot.sh: no RAM export (host exit $ST; see $OUT/run.log)" >&2; exit 2; }
python3 - "$OUT/game/ram.bin" "$BUILD/sonicr.elf" "$BUILD/packs.txt" "$KIND" <<'PY'
import struct, subprocess, sys
ram = open(sys.argv[1], 'rb').read()
sym = {}
for line in subprocess.check_output(['mipsel-none-elf-nm', sys.argv[2]], text=True).splitlines():
    f = line.split()
    if len(f) == 3: sym[f[2]] = int(f[0], 16)
def u32(name, i=0):  # a symbol the kind does not have reads as 0
    return struct.unpack_from('<I', ram, (sym[name] & 0x1FFFFF) + 4 * i)[0] if name in sym else 0
game = sys.argv[4] in ('game', 'gametest', 'gamedbg', 'gametestdbg')  # P11 WP7: the game kinds skip the bench's CD and load tests (main.cpp)
perf = [u32('g_srPerf', i) for i in range(13)]
frame, done, ok, fail, crc = (u32(n) for n in ('g_srFrame', 'g_srBootDone', 'g_srPass', 'g_srFail', 'g_srCrc'))
print('ds_boot: frames %d, boot done %d, pass %02x fail %02x, crc %08x, vertical blanks a frame %d, slow %d, '
      'build lines %d (most %d), GPU tail %d (most %d), stack free %d, guard %d, IRQ kicks %d'
      % (frame, done, ok, fail, crc, perf[1], perf[2], perf[3], perf[4], perf[5], perf[6], perf[9], perf[10], perf[12]))
bad = []
if done != 1: bad.append('boot not done')
try:
    packs = [l.split()[0] for l in open(sys.argv[3]) if l.strip()]
except OSError:
    packs = []
if fail or (not game and ok != (0x3f if packs else 0x1f)): bad.append('boot tests')
for row, name in enumerate([] if game else packs):  # g_srLoad[row][0] = status, [1] = bytes, [2] read vbl, [3] check vbl (pack.hh)
    st, size, rd, ck = (u32('g_srLoad', 7 * row + k) for k in range(4))
    print('ds_boot: load %s status %d, %d bytes, read %d vbl, check %d vbl' % (name, st, size, rd, ck))
    if st != 1: bad.append('%s status %d' % (name, st))
if frame < 30: bad.append('frame counter')
if not game and perf[1] != 2: bad.append('frame is not 2 vertical blanks')
# P16 WP0: a game kind boots to the front end, which flips once a vertical blank (60 Hz menus), and with no card and no
# input it waits on the "No memory card" warning — measured 1 vblank a frame and build lines 6 on game and gamedbg,
# while the bench/demo kinds reach their 30 Hz race (2). The assertion is the demo kinds' pacing, not the game's.
if perf[10]: bad.append('stack guard')
print('ds_boot: ' + ('FAIL: ' + '; '.join(bad) if bad else 'PASS'))
sys.exit(1 if bad else 0)
PY
R=$?
ls "$OUT"/game/*.png 2>/dev/null | tail -1
[ "$KEEP" -eq 0 ] && [ $R -eq 0 ] && { mkdir -p "$BUILD/ds_last"; cp "$(ls "$OUT"/game/*.png | tail -1)" "$BUILD/ds_last/frame.png" 2>/dev/null; rm -r "$OUT"; }
exit $R
