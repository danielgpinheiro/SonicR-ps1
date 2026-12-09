#!/bin/bash
# P07 WP4: one input log on the console against the oracle's trace.
#
#   tools/ps1/ps1_trace.sh NAME [--ring ROW] [--vsyncs N] [--timeout S] [--bios PATH] [--prof] [--keep]
#   SR_SAVE_CARD=1: skip the save-block comparison (a card-state run: the card's saves feed the block; P14)
#
# --ds runs it in the windowless DuckStation host on the retail BIOS (tools/ps1/ds_boot.sh; the timing of record)
# instead of PCSX-Redux.
# --prof arms the PC sampler (source/ps1/game/pc_sampler.cpp) and prints the functions with the most samples;
# --prof-scene samples the scene's side of race frames instead (the drawing, P08); --prof-fiber samples the game's
# fiber outside race ticks (loads and menus, P11).
# NAME is a log of tests/ps1/inputs (or "attract"; NAME@W-T under a forced weather and time of day), run with the keys
# tools/ps1/logkeys.sh gives it (as tools/ps1/twin_suite.sh does). The script
# writes the run (build/ps1/<kind>/srtest/NAME: RUN.TXT, INPUT.TXT, ARGS.TXT, RING.TXT), masters the gametest disc
# with it, boots it headless (tools/ps1/headless.sh), reads the check words from the RAM dump at the end
# (source/ps1/game/testmode.c) and compares them with `trace.py ck` of the oracle's cached trace and sound log
# (build/twin/ref/<oracle hash>; tools/ps1/twin_suite.sh --only NAME makes it when missing).
# On a trace mismatch it names the first block of 8 rows that differs; --ring ROW then keeps 2 full rows from ROW (P08: 8 before)
# and diffs them field by field against the oracle.
# Exit 0 PASS, 1 FAIL, 2 setup or run problem.
set -uo pipefail
cd "$(dirname "$0")/../.."
# P12e: SR_TRACE_KIND=gametestdbg runs the log on the debug overlay's build (plan D46)
TK=${SR_TRACE_KIND:-gametest}
case "$TK" in gametest | gametestdbg) ;; *) echo "ps1_trace.sh: SR_TRACE_KIND is gametest or gametestdbg" >&2; exit 4 ;; esac
NAME=${1:?usage: ps1_trace.sh NAME [--ring ROW] [--vsyncs N] [--timeout S] [--bios PATH] [--keep]}
shift
RING=; VSYNCS=; TIMEOUT=; KEEP=0; PROF=0; DS=0; HLARGS=()
while [ $# -gt 0 ]; do
    case "$1" in
    --ring) RING=${2:?}; shift 2 ;;
    --vsyncs) VSYNCS=${2:?}; shift 2 ;;
    --timeout) TIMEOUT=${2:?}; shift 2 ;;
    --bios) HLARGS+=(--bios "${2:?}"); shift 2 ;;
    --keep) KEEP=1; shift ;;
    --prof) PROF=1; shift ;;
    --prof-scene) PROF=2; shift ;;
    --prof-fiber) PROF=3; shift ;;
    --ds) DS=1; shift ;;
    *) echo "ps1_trace.sh: unknown option $1" >&2; exit 4 ;;
    esac
done

ORACLE=build/oracle/sonicr_oracle
[ -x $ORACLE ] || make -C source/sdl ORACLE=1 -j8 CC=/usr/bin/clang >/dev/null || exit 2
REF=${SR_TRACE_REF:-build/twin/ref/$(shasum $ORACLE | cut -c1-12)}
if [ ! -s "$REF/$NAME.bin" ] || [ ! -f "$REF/$NAME.sound" ] || [ ! -f "$REF/$NAME.menu" ]; then
    tools/ps1/twin_suite.sh --only "$NAME" >/dev/null 2>&1
    [ -s "$REF/$NAME.bin" ] || { echo "ps1_trace.sh: no oracle trace for $NAME in $REF" >&2; exit 2; }
fi

# the run, as twin_suite.sh runs it (tools/ps1/logkeys.sh: the log's keys; NAME@W-T forces weather W and time of day T)
R=$(tools/ps1/logkeys.sh "$NAME") || exit 4
DIR=build/ps1/$TK/srtest/$NAME
rm -rf "$DIR"; mkdir -p "$DIR"
LOG=tests/ps1/inputs/${NAME%%@*}.txt
{
    echo "game=."
    echo "out=OUT"
    echo "trace=t.bin"
    for kv in ${R#*|}; do
        case "$kv" in input=*) echo "input=SRTEST/INPUT.TXT" ;; *) echo "$kv" ;; esac
    done
} >"$DIR/RUN.TXT"
[ -f "$LOG" ] && cp "$LOG" "$DIR/INPUT.TXT"
: >"$DIR/ARGS.TXT"
[ -n "${R%%|*}" ] && echo "${R%%|*}" >"$DIR/ARGS.TXT"
[ -n "$RING" ] && echo "$RING" >"$DIR/RING.TXT"
[ $PROF -ge 1 ] && echo $PROF >"$DIR/PROF.TXT"
# P08 pictures (tools/ps1/ps1_shots.sh): SR_SHOTS = trace rows, ascending; the scene holds each one 24 vertical blanks
[ -n "${SR_SHOTS:-}" ] && echo "$SR_SHOTS" | tr ',' ' ' >"$DIR/SHOTS.TXT"
# P08 WP7 (tools/ps1/ps1_perf.sh): SR_PACED=1 runs one tick a frame (serial CPU+GPU); SR_REALTIME=1 (PACED=3) runs
# P15b WP3 real-time overlapped CPU+GPU with D64/D66 frameskip
if [ "${SR_REALTIME:-0}" = 1 ]; then echo 3 >"$DIR/PACED.TXT"
elif [ -n "${SR_PACED:-}" ]; then echo "$SR_PACED" >"$DIR/PACED.TXT"
fi
# SR_LOOK="far flat imp [water]" (percentages, 0 = default; water = the water's rows, 2..8): the world's look switches
# (docs/ps1/renderer.md, docs/ps1/look.md §3)
[ -n "${SR_LOOK:-}" ] && echo "$SR_LOOK" >"$DIR/LOOK.TXT"
# P11 WP6: SR_LANG=0..4 (ENG FRE GER ITA SPA) = the front end's language from boot (pictures of each language)
[ -n "${SR_LANG:-}" ] && echo "$SR_LANG" >"$DIR/LANG.TXT"
# P16 (plan D64): SR_FSKIP=1 = Options > Graphics > Frameskip on from boot
[ -n "${SR_FSKIP:-}" ] && echo "$SR_FSKIP" >"$DIR/FSKIP.TXT"
# WP-HW1 (plan D69): SR_CD_TEST="K N" = a CD fault every Nth read run (K: S skip, L late interrupt, D silent drive);
# the run must still equal the oracle, and the CD line must show the fault healed. "l N" = L with the header check off
# (the read before WP-HW1: the proof that a late interrupt spoils the data; it must FAIL)
[ -n "${SR_CD_TEST:-}" ] && echo "$SR_CD_TEST" >"$DIR/CDTEST.TXT"

if [ -n "${SR_CARD_TEST:-}" ]; then
    echo "$SR_CARD_TEST" >"$DIR/CARDTEST.TXT"
    [ "$SR_CARD_TEST" != R ] || cp "$REF/gp_tokens.save" "$DIR/EXPECT.BIN" || exit 2
fi
SRTEST_DIR=$DIR tools/ps1/mkdisc.sh $TK >"$DIR/../mkdisc.log" 2>&1 || { cat "$DIR/../mkdisc.log" >&2; exit 2; }

# the run's length in game frames: its frame limit, or (a race to its finish) the oracle's last traced frame
FRAMES=$(python3 - "$DIR/RUN.TXT" "$REF/$NAME.bin" <<'PY'
import sys
sys.path.insert(0, "tools/ps1")
import trace as tr
k = dict(l.strip().split("=", 1) for l in open(sys.argv[1]) if "=" in l)
t = tr.Trace(sys.argv[2])
last = t.row(t.rows - 1)[t.index["frame"]] if t.rows else 0
print(int(k["frames"]) if int(k["frames"]) < 30000 else last + 300)
PY
)
# up to two vertical blanks a game frame (the ticks run back to back when the logic is fast enough), boot and loads;
# a third for the course loads of menu <-> race trips (P11: the front end takes the course arena, so every race reads
# its course again: menu_roundtrip's ten trips need about 26,000)
[ -n "$VSYNCS" ] || VSYNCS=$(( FRAMES * 3 + 3000 + $(echo "${SR_SHOTS:-}" | tr ',' '\n' | grep -c . ) * 24 ))
[ -n "$TIMEOUT" ] || TIMEOUT=$(( VSYNCS / 20 + 120 ))
OUT=build/ps1/$TK/hl/trace-$NAME
rm -rf "$OUT"; mkdir -p "$(dirname "$OUT")"
if [ $DS -eq 1 ]; then
    rm -rf build/ps1/$TK/ds
    DS_DUMPINTERVAL=${SR_SHOTS:+8} tools/ps1/ds_boot.sh --kind $TK --no-build --fastboot --keep --frames "$VSYNCS" >"$OUT.txt" 2>&1
    RAM=build/ps1/$TK/ds/game/ram.bin
    [ -f "$RAM" ] || { echo "ps1_trace.sh: $NAME: no DuckStation RAM export ($OUT.txt)"; tail -3 "$OUT.txt"; exit 2; }
    mkdir -p "$OUT"
else
tools/ps1/headless.sh --kind $TK --no-build --frames "$VSYNCS" --capture $((VSYNCS - 1)) --ramdump \
    --timeout "$TIMEOUT" --out "$OUT" --watch g_srTrace:11,g_srFiber:4${SR_WATCH:+,$SR_WATCH} "${HLARGS[@]+"${HLARGS[@]}"}" \
    >"$OUT.txt" 2>&1
ST=$?
[ $ST -eq 0 ] || { echo "ps1_trace.sh: $NAME: headless run failed (exit $ST, $OUT.txt)"; tail -3 "$OUT.txt"; exit 2; }
RAM=$(ls "$OUT"/*.ram 2>/dev/null | head -1)
[ -n "$RAM" ] || { echo "ps1_trace.sh: $NAME: no RAM dump in $OUT" >&2; exit 2; }
fi

python3 tools/ps1/trace.py ck "$REF/$NAME.bin" "$REF/$NAME.sound" "$REF/$NAME.menu" >"$OUT/ref_ck.json"
python3 - "$NAME" "$RAM" build/ps1/$TK/sonicr.elf "$OUT/ref_ck.json" "$REF/$NAME.bin" "${RING:-}" "$REF/$NAME.save" <<'PY'
import json, os, struct, subprocess, sys
name, ram, elf, refp, reftrace, ring, refsave = sys.argv[1:8]
sys.path.insert(0, "tools/ps1")
import trace as tr
mem = open(ram, "rb").read()
syms = {}
for line in subprocess.run(["mipsel-none-elf-nm", elf], capture_output=True, text=True, check=True).stdout.split("\n"):
    p = line.split()
    if len(p) == 3: syms[p[2]] = int(p[0], 16)
def words(sym, n):
    a = syms[sym] & 0x1fffff
    return list(struct.unpack_from(f"<{n}I", mem, a))
ref = json.load(open(refp))
w = words("g_srTrace", 11)
done, hcrc, rowb, rows, crc, ringAt, ringRows, sbytes, slines, scrc, dropped = w
tck = words("g_srTraceCk", 1100)
sck = words("g_srSoundCk", 80)
# a console stop (main.cpp stop()) fails the run even after the traced rows ended (P09: one came at the results screen)
stopAt = words("g_srStopMessage", 1)[0] if "g_srStopMessage" in syms else 0
if stopAt:
    a = stopAt & 0x1fffff
    msg = mem[a:mem.index(b"\0", a)].decode("latin-1") if 0x10000 <= a < len(mem) else f"at {stopAt:#x}"
    print(f"{name}: FAIL the console stopped: {msg} (rows {rows}, state {done:#x})")
    if "g_srTestBadBucket" in syms and "lean-path" in msg:
        b = struct.unpack_from("<4i", mem, syms["g_srTestBadBucket"] & 0x1fffff)
        print(f"  bucket {b[0]}, otLast {b[1]}, caller {b[2] & 0xffffffff:#x}, {b[3]} words")
    sys.exit(1)
if not done & 0x100:
    print(f"{name}: FAIL the run did not end (rows {rows}, sound lines {slines}, state {done:#x}); more --vsyncs?")
    sys.exit(1)
bad = []
if done & 0xff:
    bad.append(f"game exited with status {done & 0xff}")
expected_mode = os.getenv("SR_CARD_MODE")
if expected_mode is not None:
    mode, = words("sr_cardMode", 1)
    if mode != int(expected_mode):
        bad.append(f"card mode {mode}, expected {expected_mode}")
if hcrc != ref["header_crc"] or rowb != ref["row_bytes"]: bad.append(f"header (row {rowb} vs {ref['row_bytes']} bytes)")
if rows != ref["rows"]: bad.append(f"rows {rows} vs {ref['rows']}")
first = next((i for i, c in enumerate(ref["trace_ck"]) if i >= len(tck) or tck[i] != c), None)
if first is not None: bad.append(f"trace rows {first * 8}..{first * 8 + 7} differ first (--ring {first * 8})")
elif crc != ref["crc"] and rows == ref["rows"]: bad.append(f"trace rows after {len(ref['trace_ck']) * 8} differ")
if (sbytes, slines, scrc) != (ref["sound_bytes"], ref["sound_lines"], ref["sound_crc"]):
    sf = next((i for i, c in enumerate(ref["sound_ck"]) if sck[i] != c), None)
    bad.append(f"sound log ({slines} lines vs {ref['sound_lines']}; first frames {sf * 256 if sf is not None else '?'}..)")
# P11: the menu log (selection state by frame: which screen, cursor, track, character)
mb, ml, mc = words("g_srMenuLog", 3)
if (mb, ml, mc) != (ref["menu_bytes"], ref["menu_lines"], ref["menu_crc"]):
    mck = words("g_srMenuCk", 80)
    mf = next((i for i, c in enumerate(ref["menu_ck"]) if mck[i] != c), None)
    bad.append(f"menu log ({ml} lines vs {ref['menu_lines']}; first frames {mf * 256 if mf is not None else '?'}..)")
if ring and ringRows:
    t = tr.Trace(reftrace)
    base = syms["g_srTraceRing"] & 0x1fffff
    for k in range(ringRows):
        i = ringAt + k
        if i >= t.rows: break
        got = t.struct.unpack_from(mem, base + k * 1536)
        want = t.row(i)
        diffs = [f"{t.names[j]} {got[j]} vs {want[j]}" for j in range(len(want)) if got[j] != want[j]]
        print(f"  row {i}: " + ("same" if not diffs else "; ".join(diffs[:6])))
tw, tsum, tn = words("g_srTick", 3)
th = struct.unpack_from("<1024H", mem, syms["g_srTickHist"] & 0x1fffff)
def pct(q):
    k, acc = q * tn, 0
    for i, c in enumerate(th):
        acc += c
        if acc >= k: return i
    return len(th) - 1
if tn:
    print(f"  logic per race tick ({tn} ticks, scanlines in the fiber; 525 = one 30 Hz tick): median {pct(0.5)}, "
          f"95th {pct(0.95)}, worst {tw}, mean {tsum / tn:.1f}")
heap, = words("g_srHeapPeak", 1)
fstack = words("g_srFiber", 4)[3]
ms = syms["g_ps1Stack"] & 0x1fffff
mfree = 0
while struct.unpack_from("<I", mem, ms + mfree)[0] == 0x57ACC0DE: mfree += 4
if "g_srCardHeapPeak" in syms:
    print(f"  card I/O heap peak {words('g_srCardHeapPeak', 1)[0]/1024:.1f} KiB")
top = syms.get("__sr_arena_course", 0x80200000)  # P11 WP4: the heap ends at the course arena (front.ld)
print(f"  memory: heap peak {heap / 1024:.1f} KiB above {syms['__heap_start']:#x} (the heap holds "
      f"{(top - syms['__heap_start']) / 1024:.1f}, free {(top - syms['__heap_start'] - heap) / 1024:.1f}), "
      f"game stack free {fstack} B, main stack free {mfree} B")
if "g_srOvlCount" in syms:  # P11 WP4: each load of the front end's overlay (game/testmode.c)
    n, = words("g_srOvlCount", 1)
    rec = words("g_srOvlLoads", 64)
    loads = [rec[(i % 16) * 4:(i % 16) * 4 + 4] for i in range(max(0, n - 16), n)]
    print(f"  overlay: {n} loads; heap in use / break KiB, vertical blanks, course arena used: "
          + ", ".join(f"{u / 1024:.1f}/{b / 1024:.1f} {t} {a}" for u, b, t, a in loads))
if "g_srRacerReads" in syms:  # P12b WP2: the racers' block reads (game/racers.c)
    rr = words("g_srRacerReads", 10)
    print(f"  racer packs: {rr[0]} reads, {rr[1] / 1024:.0f} KiB, {rr[2]} vertical blanks (longest {rr[3]}); "
          f"menus {rr[4]} reads, {rr[5] / 1024:.0f} KiB, {rr[6]} vertical blanks (longest {rr[7]}); "
          f"character select: opening read longest {rr[9]}, reads on a move {rr[8]}")
    if rr[8]:  # P12c WP1 (ledger SR-xx): character select reads its roster when it opens, never on a move
        bad.append(f"character select read the racers on {rr[8]} move(s)")
if "g_srBalloon" in syms:  # P13 WP4 (plan D34): the Balloon mode's balloons (game/objects.c balloons)
    bl = words("g_srBalloon", 6)
    if bl[0] or bl[3]:
        print(f"  balloons: {bl[0]} drawn over the run ({bl[1]} faces, at most {bl[5]} in a frame, {bl[2]} ground "
              f"shadows), faces dropped {bl[3]}, last at row {bl[4]}")
    if bl[3]:
        bad.append(f"{bl[3]} balloon face(s) dropped (SR_LIT_QUADS or the primitive buffer)")
if os.path.exists(refsave) and not os.environ.get("SR_SAVE_CARD"):  # P13 WP2: the save block (unlocks, Grand Prix tables, times) = the oracle's at its stop; P14: a card-state run (SR_SAVE_CARD=1) is fed by its card instead
    sv = open(refsave, "rb").read()
    a = syms["g_saveBlock"] & 0x1fffff
    if mem[a:a + len(sv)] != sv:
        k = next(i for i in range(0, len(sv), 4) if mem[a + i:a + i + 4] != sv[i:i + 4])
        bad.append(f"save block differs from the oracle's at int {k // 4} "
                   f"(console {struct.unpack_from('<i', mem, a + k)[0]}, oracle {struct.unpack_from('<i', sv, k)[0]})")
if "g_srHudMiss" in syms:  # P13 WP4: every HUD piece the game asked for had its page or atlas region (game/hud.c)
    hm, = words("g_srHudMiss", 1)
    if hm:
        bad.append(f"{hm} HUD piece(s) without a page or an ICON01 atlas region (g_srHudMiss)")
if "g_srMenuFrameMiss" in syms:  # P13 WP1: character select's menu packs hold every frame it shows
    mf, = words("g_srMenuFrameMiss", 1)
    if mf:
        bad.append(f"the podium asked {mf} time(s) for a frame its menu pack lacks")
if "g_srDoor" in syms:  # P12c WP2 (plan D44): the ring doors (game/sr_course.c sr_courseDoors)
    dr = words("g_srDoor", 4)
    snd = open(reftrace[:-4] + ".sound").read().split("\n")
    opened = sum(1 for l in snd if " sfx slot=0x21 " in l)  # AnimateTrackGeometry's door SFX, while a door opens
    print(f"  ring doors: {dr[3]} faces in the course pack; groups opened {bin(dr[0]).count('1')} (mask {dr[0]:#x}), "
          f"race frames with a door open {dr[1]}, step TexRefs written {dr[2]}; the oracle's door SFX {opened}")
    if opened and not dr[2]:  # the game opened a door: its faces must have switched
        bad.append(f"the game opened a ring door ({opened} door SFX) but no door face switched to an open step")
if "g_srCoursePage" in syms:  # P12 WP2: particles from a course page (Factory's smoke), the moving emerald shadows
    cp = words("g_srCoursePage", 7)
    print(f"  course-page particles: {cp[0]} drawn (last at row {cp[3]}), {cp[2]} particles / effects on a page the "
          f"console has not got; moving emerald shadows {cp[1]} (last at row {cp[4]}, widest {cp[5]} px at row {cp[6]})")
if "g_srGradPieces" in syms:  # P12 WP3: Regal Ruin's start-line flags drawn from the strips' colours
    gp, = words("g_srGradPieces", 1)
    print(f"  gradient faces (start-line flags): {gp} pieces drawn")
    if name.startswith("race_course3") and not gp:
        bad.append("Regal Ruin's start-line flags were never drawn")
if "g_srTrailGradQuads" in syms:  # P12d (plan D45): the speed-pad ribbon drawn from the strips' colours
    gq, = words("g_srTrailGradQuads", 1)
    gset, = words("g_srTrailGradSet", 1)
    seg = words("g_srAttachTotals", 8)[3]  # ribbon segments game/objects.c built (P09 WP5)
    snd = open(reftrace[:-4] + ".sound").read().split("\n")
    gates = sum(1 for l in snd if " sfx slot=0x1F " in l)  # the type-4 ring pad's SFX (camera_per_track.c)
    print(f"  speed-pad ribbon: {seg} segments built, {gq} drawn from the strips' colours, colours set {gset} time(s); "
          f"the oracle's pad SFX {gates}")
    gw = words("g_srTrailGrad", 14)
    gb = b"".join(w.to_bytes(4, "little") for w in gw)[:54]
    print("    strips (top / bottom RGB, 5-bit): " + " ".join(
        f"{''.join('%x' % (gb[i * 3 + c] >> 1) for c in range(3))}/{''.join('%x' % (gb[27 + i * 3 + c] >> 1) for c in range(3))}"
        for i in range(9)))
    if (gates or seg) and not gq:  # a racer took a pad: its ribbon must be drawn (P12d: it sampled key texels)
        bad.append(f"a racer took a speed pad ({gates} pad SFX, {seg} segments) but no ribbon quad was drawn")
    if gq and not gset:
        bad.append("the ribbon was drawn before the strips' colours were set")
if "g_srLoadIcon" in syms:  # P12b WP3: the loading icon (ui/loading.cpp); high halves = load frames past 250 ms
    li = words("g_srLoadIcon", 4)
    print(f"  load icon: {(li[1] & 0xffff) + (li[2] & 0xffff)} frames shown "
          f"(black {li[1] & 0xffff}, frozen {li[2] & 0xffff}) of {(li[1] >> 16) + (li[2] >> 16) + (li[3] >> 16)} load "
          f"frames past 250 ms; {li[3] >> 16} of them redrawn menu frames (no icon)")
if "g_srCdStat" in syms:  # WP-HW1 (plan D69): the sector-checked reads (platform/cdstat.h)
    cs = words("g_srCdStat", 14)
    print(f"  CD reads: {cs[0]} runs, {cs[1]} sectors; skips {cs[2]}, re-seeks {cs[4]}, behind {cs[3]}, failed runs "
          f"{cs[5]}, aborts {cs[6]}, late {cs[7]}, largest gap {cs[8]} lines, no DRQ {cs[9]}, DataEnd {cs[10]}, out of "
          f"turn {cs[11]}, packs read again {cs[12]}, CD audio waits {cs[13]}")
    kind = (os.environ.get("SR_CD_TEST") or " ")[0]
    if kind == " " and (cs[2] or cs[4] or cs[5] or cs[6] or cs[12] or cs[13]):
        bad.append("CD trouble without a fault injected")
    if kind == "S" and not (cs[2] and cs[4]):
        bad.append("SR_CD_TEST S: no skip healed by a re-seek")
    if kind == "L" and not (cs[2] and cs[4]):  # a stall of 3 periods: the drive skips (DuckStation models it too)
        bad.append("SR_CD_TEST L: no skip after a late data ready")
    if kind == "D" and not (cs[6] and cs[5]):
        bad.append("SR_CD_TEST D: no aborted run")
st = "exit %d" % (done & 0xff)
if bad:
    print(f"{name}: FAIL {st}: " + "; ".join(bad))
    sys.exit(1)
print(f"{name}: PASS ({rows} rows, every 8-row CRC equal, sound log {slines} lines equal, menu log {ml}; {st})")
PY
RES=$?
if [ $PROF -ge 1 ]; then
    python3 - "$RAM" build/ps1/$TK/sonicr.elf $PROF <<'PY'
import struct, subprocess, sys
mem = open(sys.argv[1], "rb").read()
syms, funcs = {}, []
for line in subprocess.run(["mipsel-none-elf-nm", "-S", "--size-sort", "-C", sys.argv[2]], capture_output=True,
                           text=True, check=True).stdout.split("\n"):
    p = line.split(None, 3)
    if len(p) == 4:
        syms[p[3]] = int(p[0], 16)
        if p[2] in "tTwW": funcs.append((int(p[0], 16), int(p[1], 16), p[3]))
a = lambda s: syms[s] & 0x1fffff
hist = struct.unpack_from("<4096H", mem, struct.unpack_from("<I", mem, a("g_srPcHist"))[0] & 0x1fffff)
total, = struct.unpack_from("<I", mem, a("g_srPcSamples"))
per = {}
funcs.sort()
import bisect
starts = [f[0] for f in funcs]
for b, c in enumerate(hist):
    if not c: continue
    lo = 0x80010000 + b * 128
    hi = lo + 128
    # a bucket is shared by the functions it overlaps, in proportion to the bytes of each in it
    i = max(bisect.bisect_right(starts, lo) - 1, 0)
    parts = []
    while i < len(funcs) and funcs[i][0] < hi:
        s0, z, n = funcs[i]
        ov = min(hi, s0 + z) - max(lo, s0)
        if ov > 0: parts.append((ov, n))
        i += 1
    if not parts: parts = [(128, f"?{lo:08x}")]
    tot = sum(o for o, _ in parts)
    for o, n in parts:
        per[n] = per.get(n, 0) + c * o / tot
got = sum(hist)
what = "the scene during races (drawing)" if sys.argv[3] == "2" else "the race logic"
print(f"PC samples: {got} (of {total}); share of {what}:")
for n, c in sorted(per.items(), key=lambda kv: -kv[1])[:30]:
    print(f"  {100 * c / max(got, 1):5.1f} %  {n[:90]}")
print("  (a 128-byte bucket is split between the functions in it, so a small function's share is approximate)")
# D63: SR_PROF_DETAIL="fn1 fn2": each named function's own buckets with the source line at the bucket's start
import os
for want in os.environ.get("SR_PROF_DETAIL", "").split():
    hit = [f for f in funcs if f[2] == want or f[2].startswith(want + "(") or ("::" + want + "(") in f[2]]  # bare C++ name too
    if not hit: continue
    s0, z, n = hit[0]
    print(f"  {n[:60]}: {z} bytes")
    for b in range((s0 - 0x80010000) // 128, (s0 + z - 0x80010000 + 127) // 128):
        c = hist[b]
        if not c: continue
        lo = 0x80010000 + b * 128
        src = subprocess.run(["mipsel-none-elf-addr2line", "-e", sys.argv[2], hex(max(lo, s0))], capture_output=True,
                             text=True).stdout.strip().rsplit("/", 1)[-1]
        print(f"    {lo:08x} {100 * c / max(got, 1):5.2f} %  {src}")
PY
fi
[ $KEEP -eq 1 ] || [ -n "${SR_SHOTS:-}" ] || [ -n "${SR_PACED:-}" ] || [ "${SR_REALTIME:-0}" = 1 ] || rm -rf "$OUT" "$OUT.txt" "$DIR" build/ps1/$TK/ds
[ -n "${SR_SHOTS:-}${SR_PACED:-}" ] || [ "${SR_REALTIME:-0}" = 1 ] && rm -rf "$OUT" "$OUT.txt" "$DIR"   # ps1_shots.sh / ps1_perf.sh read build/ps1/$TK/ds, then delete it
exit $RES
