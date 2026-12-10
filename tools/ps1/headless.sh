#!/bin/bash
# Headless PCSX-Redux run for the Sonic R port (adapted from ports/NFSU1-ps1/tools/ps1/headless.sh, which passed
# the workspace's no-focus gate on 2026-11-09 and 2026-11-11).
#
#   tools/ps1/headless.sh --kind test --frames 300 --capture 290 --dump 0,0,320,240 [--input keys.csv]
#
# Windowless: the stock PCSX-Redux in its own TUI mode (-cli), software GPU, interpreter CPU, -2mb, a portable
# instance per run under the run directory, pads driven from Lua, SPU muted, memory cards off, bounded by emulated
# vertical blanks and a wall-clock watchdog, killed by its own PID only. The frontmost application is sampled
# before, once a second during, and after the run; the emulator becoming frontmost fails the run. There is no GUI
# fallback: --gui fails on purpose.
#
# Evidence (no debugger needed):
#   RAM <vsync> cyc <cycles> name=value ...   watched globals read from guest RAM through the linker map (--watch)
#   SONICR ...                                the boot coroutine's TTY lines (printf from frame() is lost)
#   SHOT N / shotN.png                        PCSX.GPU.takeScreenShot (the display area)
#   VBUF N / shotN.K.png                      GP0(C0h) readback of each --dump rectangle (test build only)
#   shotN.ram                                 the 2 MiB of guest RAM (--ramdump)
#   perf.csv                                  --perf: the counter block g_srPerf, one row per vertical blank
#   focus.log                                 one line a second: frontmost application
#
# Options
#   --kind NAME       release (default) | test | perf: which build of build/ps1/<kind>/ to master and boot
#   --frames N        quit after N vertical blanks (default 240)
#   --capture A,B     vertical blanks to screenshot and dump (default: --frames - 1)
#   --dump X,Y,W,H    VRAM rectangle to read back at each capture (repeatable; W <= 320, H <= 256; --kind test)
#   --ramdump         write 2 MiB of guest RAM at the first capture
#   --perf            write perf.csv (every vertical blank from the first one after boot)
#   --input FILE      pad script: lines "vsync,BUTTON+BUTTON" (names: CROSS CIRCLE SQUARE TRIANGLE START SELECT UP
#                     DOWN LEFT RIGHT L1 R1 L2 R2); each line holds until the next; empty = no buttons
#   --poke N=V[@T]    write the 32-bit value V into the global N at every vertical blank from T on, once the EXE is
#                     in RAM (repeatable)
#   --watch A,B:N     globals to print every 60 vertical blanks (default: the boot words); NAME:N prints N words
#   --out DIR         run directory (default build/ps1/<kind>/hl/run-<pid>)
#   --timeout S       wall-clock watchdog (default 90)
#   --bios PATH       BIOS image (default emu/pcsx-redux-16mb/openbios.bin, the workspace's OpenBIOS)
#   --cue PATH        disc to boot instead of build/ps1/<kind>/game.cue
#   --no-build        run the disc as it is
#   --keep            keep the portable instance directory
#   --gui             NOT SUPPORTED
#
# Exit: 0 finished its vertical blanks, 2 emulator/build/port problem or a busy emulator, 3 watchdog, 4 usage,
# 5 focus taken.
set -uo pipefail
cd "$(dirname "$0")/../.."
ROOT=$(pwd)
WS=$(cd ../.. && pwd); [ -d "$WS/emu" ] || WS=$(cd ../../.. && pwd)  # the repo, or the suite's shadow

KIND=release
PERFCSV=0
FRAMES=240
CAPTURE=""
DUMP_RECTS=()
RAMDUMP=0
INPUT=""
NOBUILD=0
OUT=""
WATCHDOG=90
KEEP=0
BIOS_OVERRIDE=""
CUE_OVERRIDE=""
POKES=()
WATCH=${WATCH:-g_srFrame,g_srBootDone,g_srPass,g_srFail,g_srCrc,g_srPad}

while [ $# -gt 0 ]; do
    case "$1" in
    --kind) KIND=${2:?}; shift 2 ;;
    --perf) PERFCSV=1; shift ;;
    --frames) FRAMES=${2:?}; shift 2 ;;
    --capture) CAPTURE=${2:?}; shift 2 ;;
    --dump) DUMP_RECTS+=("${2:?}"); shift 2 ;;
    --ramdump) RAMDUMP=1; shift ;;
    --input) INPUT=${2:?}; shift 2 ;;
    --watch) WATCH=${2:?}; shift 2 ;;
    --poke) POKES+=("${2:?}"); shift 2 ;;
    --out) OUT=${2:?}; shift 2 ;;
    --timeout) WATCHDOG=${2:?}; shift 2 ;;
    --bios) BIOS_OVERRIDE=${2:?}; shift 2 ;;
    --cue) CUE_OVERRIDE=${2:?}; shift 2 ;;
    --no-build) NOBUILD=1; shift ;;
    --keep) KEEP=1; shift ;;
    --gui) echo "headless.sh: the GUI is forbidden; refusing" >&2; exit 4 ;;
    -h | --help) sed -n '2,41p' "$0"; exit 0 ;;
    *) echo "headless.sh: unknown option $1" >&2; exit 4 ;;
    esac
done

case "$KIND" in release | test | perf | game | gametest | gamedbg | gametestdbg) ;; *) echo "headless.sh: unknown kind $KIND" >&2; exit 4 ;; esac
RAM_ARGS=(-2mb)
EMU=/Applications/PCSX-Redux.app/Contents/MacOS/PCSX-Redux
EMUNAME=$(basename "$EMU")
BIOS=${BIOS_OVERRIDE:-$WS/emu/pcsx-redux-16mb/openbios.bin}
[ -x "$EMU" ] || { echo "headless.sh: no emulator at $EMU" >&2; exit 2; }
[ -f "$BIOS" ] || { echo "headless.sh: no BIOS at $BIOS" >&2; exit 4; }
[ -z "$INPUT" ] || [ -f "$INPUT" ] || { echo "headless.sh: no input file $INPUT" >&2; exit 4; }

BUILD=build/ps1/$KIND
[ -n "$CAPTURE" ] || CAPTURE="$((FRAMES - 1))"
[ -n "$OUT" ] || OUT="$BUILD/hl/run-$$"
mkdir -p "$OUT"
OUT=$(cd "$OUT" && pwd)
ISO=${CUE_OVERRIDE:-$ROOT/$BUILD/game.cue}
MAP=$ROOT/$BUILD/sonicr.map

# The disc carries a copy of the EXE: always rebuild it unless told not to (mkdisc rebuilds only what changed).
if [ "${#DUMP_RECTS[@]}" -gt 0 ] && [ "$KIND" != test ]; then
    echo "headless.sh: --dump needs --kind test (the readback buffer is test-only)" >&2; exit 4
fi
if [ "$NOBUILD" -eq 0 ]; then
    if ! tools/ps1/mkdisc.sh "$KIND" >"$OUT/build.log" 2>&1; then
        echo "headless.sh: build failed; last lines of $OUT/build.log:" >&2
        tail -8 "$OUT/build.log" >&2
        exit 2
    fi
fi
[ -f "$ISO" ] || { echo "headless.sh: no $ISO" >&2; exit 4; }
[ -f "$MAP" ] || { echo "headless.sh: no $MAP" >&2; exit 4; }
# --poke writes only once the program is in RAM: its first four words at the EXE's load address (header 0x18, words
# at file offset 0x800). Before that the BIOS shell runs from the same RAM, and a poke from vertical blank 1 overwrote
# its code (SR-004: with the 4 KiB markers g_srWaterStill sat at 0x8003101c, inside the OpenBIOS shell).
EXE_SIG=$(python3 - "$ROOT/$BUILD/sonicr.ps-exe" <<'PY'
import struct, sys
b = open(sys.argv[1], 'rb').read()
print('0x%08x,{%s}' % (struct.unpack_from('<I', b, 0x18)[0], ','.join('0x%08x' % w for w in struct.unpack_from('<4I', b, 0x800))))
PY
) || { echo "headless.sh: cannot read the EXE header of $BUILD/sonicr.ps-exe" >&2; exit 4; }

symbol_addr() { awk -v n="$1" -v q="sr::$1" '$NF == n || $NF == q { print $(NF-1); exit }' "$MAP" 2>/dev/null; }
lua_pairs() {
    local out="" name addr
    local count
    for name in "$@"; do
        count=1
        case "$name" in *:*) count=${name##*:}; name=${name%%:*} ;; esac
        addr=$(symbol_addr "$name")
        if [ -n "$addr" ]; then
            [ -n "$out" ] && out="$out,"
            out="$out'${name##*::}',$addr,$count"
        fi
    done
    printf '%s' "$out"
}
IFS=, read -r -a WATCH_NAMES <<<"$WATCH"
LUA_WATCH=$(lua_pairs "${WATCH_NAMES[@]}")
LUA_SYMS=$(lua_pairs vramRequest vramRect vramBuf vramDone vramSum g_srPerf g_srBootDone)
LUA_POKES=""
for pk in ${POKES[@]+"${POKES[@]}"}; do
    addr=$(symbol_addr "${pk%%=*}")
    [ -n "$addr" ] || { echo "headless.sh: --poke: no symbol ${pk%%=*} in $MAP" >&2; exit 4; }
    val=${pk#*=}; from=0
    case "$val" in *@*) from=${val##*@}; val=${val%%@*} ;; esac
    LUA_POKES="$LUA_POKES{$addr,$val,$from},"
done
LUA_RECTS=""
for r in ${DUMP_RECTS[@]+"${DUMP_RECTS[@]}"}; do
    [ -n "$LUA_RECTS" ] && LUA_RECTS="$LUA_RECTS,"
    LUA_RECTS="$LUA_RECTS{$r}"
done
LUA_INPUT=""
if [ -n "$INPUT" ]; then
    LUA_INPUT=$(awk -F, 'NF >= 1 && $1 ~ /^[0-9]+$/ { b = $2; gsub(/[^A-Z0-9+]/, "", b); printf "{%d,\"%s\"},", $1, b }' "$INPUT")
fi

# Never a second instance: another session's run is not ours to kill.
if pgrep -x "$EMUNAME" >/dev/null 2>&1; then
    echo "headless.sh: $EMUNAME already running (another session); refusing" >&2
    exit 2
fi

# A supplied card image is the persistent medium for a chained test.
card1=false; card2=false
if [ -n "${CARD1:-}" ]; then CARD1=$(realpath "$CARD1") && [ -f "$CARD1" ] || exit 4; card1=true; fi
if [ -n "${CARD2:-}" ]; then CARD2=$(realpath "$CARD2") && [ -f "$CARD2" ] || exit 4; card2=true; fi
INST=$OUT/inst
mkdir -p "$INST"
cat >"$INST/pcsx.json" <<JSON
{"SPU": {"Mute": true}, "emulator": {"Mcd1Inserted": $card1, "Mcd2Inserted": $card2}}
JSON

# The P14 removal test ejects slot 1 on the eighth byte of an actual sector write.
pull_pc=0
if [ "${CARD_PULL:-0}" = 1 ]; then
    pull_pc=$(awk '$NF == "psyqo::MemoryCard::writeStep()" { print $(NF-1); exit }' "$MAP")
    [ -n "$pull_pc" ] && [ "$card1" = true ] || exit 4
fi
cat >"$OUT/run.lua" <<LUA
-- generated by tools/ps1/headless.sh: host isolation, scripted pads, vsync budget, evidence, clean quit
local ffi = require('ffi')
for k = 1, 2 do PCSX.settings.pads[k].PadType = 'Keyboard' end
PCSX.settings.spu.Mute = true
PCSX.settings.emulator.Mcd1Inserted = $card1
PCSX.settings.emulator.Mcd2Inserted = $card2
if $pull_pc ~= 0 then
  PCSX.settings.emulator.Debug.Debug = true
  local bytes = 0
  cardPullHook = PCSX.addBreakpoint($pull_pc, 'Exec', 4, 'card removal', function()
    bytes = bytes + 1
    if bytes == 8 then
      PCSX.settings.emulator.Mcd1Inserted = false
      print('CARD PULLED during sector write')
      PCSX.settings.emulator.Debug.Debug = false
      return false
    end
    return true
  end)
end
local shots = {$CAPTURE}
local frames = $FRAMES
local prefix = '$OUT/shot'
local dumpRects = {$LUA_RECTS}
local RAMDUMP = $RAMDUMP
local PERFCSV = $PERFCSV
local PERFWORDS = 13
local input = {$LUA_INPUT}
local pokes = {$LUA_POKES}
local exeAddr, exeSig = $EXE_SIG
local exeLoaded = false
local mem = PCSX.getMemPtr()

local watchNames, watchAddrs = {}, {}
do
  local list = {$LUA_WATCH}
  for i = 1, #list, 3 do
    for k = 0, list[i + 2] - 1 do
      watchNames[#watchNames + 1] = list[i + 2] > 1 and string.format('%s[%d]', list[i], k) or list[i]
      watchAddrs[#watchAddrs + 1] = list[i + 1] + 4 * k
    end
  end
end
local sym = {}
do
  local list = {$LUA_SYMS}
  for i = 1, #list, 3 do sym[list[i]] = list[i + 1] end
end
local function guest(name)
  if not sym[name] then return nil end
  return ffi.cast('uint8_t*', mem) + (sym[name] % 0x1000000)
end
local function u32(name)
  local p = guest(name)
  return p and ffi.cast('uint32_t*', p)[0] or 0
end
local function watchReport(tag)
  if #watchNames == 0 then return end
  local words = {}
  for i = 1, #watchNames do
    local off = watchAddrs[i] % 0x1000000
    words[i] = string.format('%s=%d', watchNames[i], tonumber(ffi.cast('uint32_t*', mem + off)[0]))
  end
  print(string.format('RAM %s cyc %d %s', tag, tonumber(PCSX.getCPUCycles()), table.concat(words, ' ')))
  io.stdout:flush()
end

-- pads: every listed button pressed while its line is current
local B = PCSX.CONSTS.PAD.BUTTON
local pad = PCSX.SIO0.slots[1].pads[1]
local held = {}
local function applyInput(n)
  for i = #input, 1, -1 do
    if input[i][1] <= n then
      local want = {}
      for name in string.gmatch(input[i][2], '[^+]+') do if B[name] then want[B[name]] = true end end
      for b, _ in pairs(held) do if not want[b] then pad.clearOverride(b) end end
      for b, _ in pairs(want) do if not held[b] then pad.setOverride(b) end end
      held = want
      return
    end
  end
end

local dumpAt, dumpIndex, dumpDeadline = -1, 0, 0
local function requestDump(n)
  if #dumpRects == 0 or not sym.vramRequest then return end
  dumpIndex = 0
  dumpAt = n + 2
  dumpDeadline = n + 240
  local rect = ffi.cast('uint16_t*', guest('vramRect'))
  for i = 0, 3 do rect[i] = dumpRects[1][i + 1] end
  local req = ffi.cast('uint32_t*', guest('vramRequest'))
  req[0] = req[0] + 1
end
local function fetchDump(n)
  local buf = guest('vramBuf')
  if not buf then print(string.format('VBUF %d: no dump buffer', n)) io.stdout:flush() dumpAt = -1 return end
  if u32('vramDone') ~= u32('vramRequest') then
    if n < dumpDeadline then return end
    print(string.format('VBUF %d pending', n)) io.stdout:flush()
    dumpAt = -1
    return
  end
  local rect = dumpRects[dumpIndex + 1]
  local w, h = rect[3], rect[4]
  local stem = string.format('%s%d.%d', prefix, n, dumpIndex)
  local f = io.open(stem .. '.vbuff', 'wb')
  if f then f:write(ffi.string(buf, w * h * 2)); f:close() end
  local m = io.open(stem .. '.vbtxt', 'w')
  if m then m:write(string.format('%d %d %d %d %d\n', rect[1], rect[2], w, h, u32('vramSum'))) m:close() end
  print(string.format('VBUF %d #%d %dx%d at %d,%d sum %d', n, dumpIndex, w, h, rect[1], rect[2], u32('vramSum')))
  io.stdout:flush()
  dumpIndex = dumpIndex + 1
  if dumpIndex >= #dumpRects then
    dumpAt = -1
  else
    local r = ffi.cast('uint16_t*', guest('vramRect'))
    for i = 0, 3 do r[i] = dumpRects[dumpIndex + 1][i + 1] end
    local req = ffi.cast('uint32_t*', guest('vramRequest'))
    req[0] = req[0] + 1
  end
end

local perfFile = nil
if PERFCSV ~= 0 and sym.g_srPerf then
  perfFile = io.open('$OUT/perf.csv', 'w')
  perfFile:write('vsync,frames,vsyncs,slow,build_lines,build_most,gpu_tail,gpu_tail_most,prims,chain_words,stack_free,stack_guard,heap_used,irq_kicks\n')
end
local function perfRow(n)
  if not perfFile or u32('g_srBootDone') == 0 then return end
  local p = ffi.cast('uint32_t*', guest('g_srPerf'))
  local t = {tostring(n)}
  for i = 0, PERFWORDS - 1 do t[#t + 1] = tostring(tonumber(p[i])) end
  perfFile:write(table.concat(t, ',') .. '\n')
end
local ramDone = false
local want, done = {}, {}
for _, f in ipairs(shots) do want[f] = true end
local n = 0
vsyncListener = PCSX.Events.createEventListener('GPU::Vsync', function()
  n = n + 1
  if #input > 0 then applyInput(n) end
  if #pokes > 0 and not exeLoaded then
    local w = ffi.cast('uint32_t*', ffi.cast('uint8_t*', mem) + (exeAddr % 0x1000000))
    exeLoaded = w[0] == exeSig[1] and w[1] == exeSig[2] and w[2] == exeSig[3] and w[3] == exeSig[4]
  end
  for i = 1, exeLoaded and #pokes or 0 do
    if n >= pokes[i][3] then ffi.cast('uint32_t*', ffi.cast('uint8_t*', mem) + (pokes[i][1] % 0x1000000))[0] = pokes[i][2] end
  end
  if n % 60 == 1 then watchReport(n) end
  perfRow(n)
  if dumpAt >= 0 and n >= dumpAt then fetchDump(n) end
  if want[n] and not done[n] then
    done[n] = true
    local ss = PCSX.GPU.takeScreenShot()
    local f = io.open(string.format('%s%d.raw', prefix, n), 'wb')
    if f then f:write(tostring(ss.data)); f:close() end
    local m = io.open(string.format('%s%d.txt', prefix, n), 'w')
    if m then m:write(string.format('%d %d %d\n', ss.width, ss.height, (ss.bpp == 'BPP_24') and 24 or 16)) m:close() end
    print(string.format('SHOT %d %dx%d', n, ss.width, ss.height)) io.stdout:flush()
    if RAMDUMP ~= 0 and not ramDone then
      ramDone = true
      local r = io.open(string.format('%s%d.ram', prefix, n), 'wb')
      if r then r:write(ffi.string(mem, 0x200000)); r:close() end
    end
    requestDump(n)
  end
  if n >= frames and dumpAt < 0 then
    watchReport(n)
    if perfFile then perfFile:close() end
    print(string.format('DONE %d', n)) io.stdout:flush()
    PCSX.quit(0)
  end
end)
LUA

frontmost() { /usr/bin/osascript -l JavaScript -e 'ObjC.import("AppKit"); ObjC.unwrap($.NSWorkspace.sharedWorkspace.frontmostApplication.localizedName)' 2>/dev/null || echo unknown; }

FOCUS=$OUT/focus.log
echo "before $(frontmost)" >"$FOCUS"
LOG=$OUT/tty.log
(
    cd "$INST" && exec /usr/bin/timeout "$WATCHDOG" "$EMU" \
        -cli -testmode -interpreter -portable "$INST" -bios "$BIOS" "${RAM_ARGS[@]}" \
        -memcard1 "${CARD1:-$INST/mc1.mcd}" -memcard2 "${CARD2:-$INST/mc2.mcd}" \
        -no-webserver -iso "$ISO" -run -stdout -dofile "$OUT/run.lua"
) >"$LOG" 2>&1 &
PID=$!
cleanup() { kill "$PID" 2>/dev/null; }
trap cleanup INT TERM

ticks=0
while kill -0 "$PID" 2>/dev/null; do
    sleep 0.25
    ticks=$((ticks + 1))
    [ $((ticks % 4)) -eq 0 ] && echo "during $(frontmost)" >>"$FOCUS"
done
wait "$PID"
STATUS=$?
echo "after $(frontmost)" >>"$FOCUS"
trap - INT TERM

echo "--- headless $KIND: $EMUNAME ${RAM_ARGS[*]}, $FRAMES vsyncs, watchdog ${WATCHDOG}s, run $OUT"
grep -aE '^(SONICR|RAM|SHOT|DONE|VBUF|HANG|CRASH|ABORT)' "$LOG" || true
FOCUS_BAD=$(grep -c -E "$EMUNAME|PCSX" "$FOCUS" || true)
echo "--- status: exit $STATUS, focus samples $(wc -l <"$FOCUS" | tr -d ' '), emulator frontmost in $FOCUS_BAD; $(head -1 "$FOCUS") / $(tail -1 "$FOCUS")"

# A hung run can write megabytes a second of emulator log: keep a bounded window.
if [ "$(wc -c <"$LOG")" -gt 4000000 ]; then
    /usr/bin/python3 - "$LOG" <<'PYEOF'
import sys
p = sys.argv[1]
lines = open(p, 'rb').readlines()
out = lines[:20000] + [b'--- %d lines elided ---\n' % (len(lines) - 40000)] + lines[-20000:]
open(p, 'wb').writelines(out)
PYEOF
    echo "--- log compacted (>4 MB of emulator output)"
fi

shopt -s nullglob
for raw in "$OUT"/shot*.raw "$OUT"/shot*.vbuff; do
    /usr/bin/python3 "$ROOT/tools/ps1/rawshot.py" "$raw"
done

[ "$KEEP" -eq 0 ] && [ -d "$OUT/inst" ] && rm -r -- "$OUT/inst"

if [ "$FOCUS_BAD" -gt 0 ]; then echo "headless.sh: THE EMULATOR TOOK FOCUS during the run" >&2; exit 5; fi
if [ "$STATUS" -eq 124 ]; then echo "headless.sh: watchdog after ${WATCHDOG}s" >&2; exit 3; fi
[ "$STATUS" -eq 0 ] || { echo "headless.sh: emulator exit $STATUS" >&2; exit 2; }
exit 0
