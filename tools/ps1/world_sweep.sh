#!/bin/bash
# P05 lap sweep: lap 1 of course 1 along the oracle's camera (CAM1.BIN, tools/ps1/campath.py), one pose per frame
# at 30 Hz, on the measurement build; per-frame CPU (build lines) and GPU tail -> OUT/lap.csv and a summary
# (median / 95th / worst). The table g_srLap is read from the RAM dump taken at the end of the run.
#
#   tools/ps1/world_sweep.sh [--emu redux|ds] [--out DIR] [--far PCT] [--fade N] [--flat PCT] [--lod PCT] [--imp PCT] [--exp N] [--no-build]
#
# --flat PCT: reserve step 1 (G1 ladder), faces wholly past PCT % of the far distance drawn flat-textured.
# --lod PCT: ground blocks wholly past PCT % of the far distance drawn from the LOD page (P05b; 100 = off).
# --imp PCT: whole decorations with an impostor drawn as one quad past PCT % of the far distance (P05d; 100 = off).
#
# redux: PCSX-Redux headless (pictures-grade timing: ~2 cycles an instruction, no RAM latency).
# ds:    the windowless DuckStation host on the retail BIOS (the timing of record; tools/ps1/ds_boot.sh).
# The RAM dump is deleted after reading (game state, never kept).
cd "$(dirname "$0")/../.." || exit 2
EMU=redux
OUT=
FAR=
FADE=
FLAT=
LOD=
IMP=
EXP=0
NOBUILD=0
while [ $# -gt 0 ]; do
    case "$1" in
    --emu) EMU=${2:?}; shift 2 ;;
    --out) OUT=${2:?}; shift 2 ;;
    --far) FAR=${2:?}; shift 2 ;;
    --fade) FADE=${2:?}; shift 2 ;;
    --exp) EXP=${2:?}; shift 2 ;;
    --flat) FLAT=${2:?}; shift 2 ;;
    --lod) LOD=${2:?}; shift 2 ;;
    --imp) IMP=${2:?}; shift 2 ;;
    --no-build) NOBUILD=1; shift ;;
    *) echo "world_sweep.sh: unknown option $1" >&2; exit 4 ;;
    esac
done
[ -f build/ps1data/CAM1.BIN ] || { echo "world_sweep.sh: no build/ps1data/CAM1.BIN (python3 -I tools/ps1/campath.py)" >&2; exit 2; }
OUT=${OUT:-build/ps1/perf/sweep-$EMU}
[ -d "$OUT" ] && rm -r "$OUT"
mkdir -p "$OUT"
N=$(python3 -c "import struct;print(struct.unpack_from('<I',open('build/ps1data/CAM1.BIN','rb').read(),4)[0])")
T0=721
END=$((T0 + 3 * N + 120))
if [ "$NOBUILD" -eq 0 ]; then make -C source/ps1 PERF=1 disc -j8 >"$OUT/build.log" 2>&1 || { echo "world_sweep.sh: build failed ($OUT/build.log)"; exit 2; }; fi
ELF=build/ps1/perf/sonicr.elf
POKES=(--poke "g_srPose=65535@$T0")
[ -n "$FAR" ] && POKES+=(--poke "g_srFarPct=$FAR@1")
[ -n "$FADE" ] && POKES+=(--poke "g_srWorldFade=$FADE@1")
[ "$EXP" != 0 ] && POKES+=(--poke "g_srExp=$EXP@1")
[ -n "$FLAT" ] && POKES+=(--poke "g_srFlatPct=$FLAT@1")
[ -n "$LOD" ] && POKES+=(--poke "g_srLodPct=$LOD@1")
[ -n "$IMP" ] && POKES+=(--poke "g_srImpPct=$IMP@1")
if [ "$EMU" = redux ]; then
    tools/ps1/headless.sh --kind perf --no-build --frames "$((END + 1))" --capture "$END" --ramdump "${POKES[@]}" \
        --timeout 900 --watch "g_srLapCount" --out "$OUT/run" >"$OUT/run.txt" 2>&1
    ST=$?
    RAM=$(ls "$OUT"/run/shot*.ram 2>/dev/null | head -1)
else
    # the DuckStation host takes no pokes: a copy of the path flagged to start at boot, on a disc made for this run
    # header word 3: bit 0 start at boot, byte 1 experiment, byte 2 far percent, byte 3 fade variant (0 = default);
    # byte 10 (the course word's third byte): --flat; byte 11: --lod; byte 9: --imp
    python3 -c "import sys;d=bytearray(open('build/ps1data/CAM1.BIN','rb').read());d[12]|=1;d[13]=int(sys.argv[2]);d[14]=int(sys.argv[3] or 0);d[15]=int(sys.argv[4] or 0);d[10]=int(sys.argv[5] or 0);d[11]=int(sys.argv[6] or 0);d[9]=int(sys.argv[7] or 0);open(sys.argv[1],'wb').write(d)" "$OUT/cam_auto.bin" "$EXP" "$FAR" "$FADE" "$FLAT" "$LOD" "$IMP"
    CAM_SRC=$OUT/cam_auto.bin tools/ps1/mkdisc.sh perf >"$OUT/disc.log" 2>&1 || { echo "world_sweep.sh: mkdisc failed"; exit 2; }
    tools/ps1/ds_boot.sh --kind perf --no-build --fastboot --keep --frames "$((3 * N + 900))" >"$OUT/run.txt" 2>&1
    ST=0
    grep -q "ds_boot: frames" "$OUT/run.txt" || ST=1
    RAM=build/ps1/perf/ds/game/ram.bin
    [ -f "$RAM" ] || RAM=
fi
grep -aE '^---|^ds_boot: frames' "$OUT/run.txt"
[ $ST -eq 0 ] && [ -n "$RAM" ] || { echo "world_sweep.sh: FAIL (run exit $ST; see $OUT/run.txt)"; exit 1; }
python3 - "$ELF" "$RAM" "$OUT/lap.csv" <<'PY'
import struct, subprocess, sys
elf, ram, out = sys.argv[1:4]
syms = {}
for l in subprocess.run(["/opt/homebrew/bin/mipsel-none-elf-nm", elf], capture_output=True, text=True).stdout.split("\n"):
    f = l.split()
    if len(f) == 3: syms[f[2]] = int(f[0], 16)
data = open(ram, "rb").read()
def word(a): return struct.unpack_from("<I", data, (a & 0x1fffff))[0]
n = word(syms["g_srLapCount"])
rows = [word(syms["g_srLap"] + 4 * i) for i in range(n)]
sec = [tuple(word(syms["g_srLapSec"] + 12 * i + 4 * k) for k in range(3)) for i in range(n)] if "g_srLapSec" in syms else []
cpu = [r & 0xffff for r in rows]
gpu = [r >> 16 for r in rows]
with open(out, "w") as f:
    f.write("frame,build_lines,gpu_tail" + (",faces,clip,objects,grid_backdrop,grid_tests,grid_corners,grid_tiles" if sec else "") + "\n")
    for i, (c, g) in enumerate(zip(cpu, gpu)):
        extra = ""
        if sec:
            a, b, d = sec[i]
            extra = f",{a & 0xffff},{a >> 16},{b & 0xffff},{b >> 16},{d & 0x3ff},{(d >> 10) & 0x3ff},{(d >> 20) & 0x3ff}"
        f.write(f"{i},{c},{g}{extra}\n")
def stat(v):
    s = sorted(v)
    return f"{s[len(s)//2]} / {s[min(len(s)-1, len(s)*95//100)]} / {s[-1]}" if s else "-"
over = sum(1 for c, g in zip(cpu, gpu) if c + g > 526)
if sec:
    parts = {"faces": [a & 0xffff for a, b, c in sec], "clip": [a >> 16 for a, b, c in sec],
             "objects+transforms": [b & 0xffff for a, b, c in sec], "grid+backdrop": [b >> 16 for a, b, c in sec],
             "grid tests": [c & 0x3ff for a, b, c in sec], "grid corners": [(c >> 10) & 0x3ff for a, b, c in sec],
             "grid tiles": [(c >> 20) & 0x3ff for a, b, c in sec],
             "backdrop": [(b >> 16) - (c & 0x3ff) - ((c >> 10) & 0x3ff) - ((c >> 20) & 0x3ff) for a, b, c in sec]}
    print("world_sweep.sh: sections median / 95th / worst: " + "; ".join(f"{k} {stat(v)}" for k, v in parts.items()))
ls_ = syms.get("g_srLapSum")
if ls_ and n:
    names = ["objects", "drawn_obj", "faces", "flat", "back", "far", "near", "big", "dropped", "words", "words_most",
             "pose", "split", "slow_prims", "clip_drop", "cells", "rotated", "grid_blocks", "grid_tiles", "grid_slow",
             "grid_cells", "horizon", "scroll", "back_prims", "fogged", "band_rows", "fade", "easy", "impostors",
             "in_strip_hot", "in_deco_hot", "in_strip_easy", "in_deco_easy",
             "lines_strip_hot", "lines_deco_hot", "lines_strip_easy", "lines_deco_easy", "lines_faceout",
             "cyc_slowface", "cyc_corners", "cyc_leaf", "cyc_emit", "cyc_frustum", "cyc_edges", "cyc_faceout", "slowface_calls"]
    keep = [k for k in range(len(names)) if names[k] not in ("words_most", "pose", "horizon", "scroll", "fade")]
    print("world_sweep.sh: per frame (lap mean): " + ", ".join(f"{names[k]} {word(ls_ + 4 * k) / n:.1f}" for k in keep))
wd = syms.get("g_srWorld")
if wd:
    print(f"world_sweep.sh: primitive buffer words, most of any frame {word(wd + 4 * 10)}; dropped objects {word(wd + 4 * 8)}")
print(f"world_sweep.sh: {n} frames; build lines median / 95th / worst {stat(cpu)}; GPU tail {stat(gpu)}; "
      f"frames over 526 lines (CPU + tail) {over} -> {out}")
sys.exit(0 if n > 0 else 1)
PY
ST=$?
rm -f "$OUT"/run/*.ram "$OUT/cam_auto.bin"
if [ "$EMU" = ds ]; then
    rm -rf build/ps1/perf/ds
    tools/ps1/mkdisc.sh perf >/dev/null 2>&1 # the ordinary perf disc again
fi
exit $ST
