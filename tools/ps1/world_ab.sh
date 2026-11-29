#!/bin/bash
# P05b: the assembly face loops (render/hot.S) against the C reference loops (WORLD_ASM=0) on the 20 poses of
# course 1: the world counters must be identical and the pictures equal pixel for pixel (the build stamp's box
# excepted; world_poses.sh freezes the water ripple in the test build). Pictures go to a scratch directory and are
# deleted after the comparison (game pixels: never in the repository).
#
#   tools/ps1/world_ab.sh [SCRATCH_DIR]      exit 0 = identical
#   AB_CLIP=1 AB_TINT=2 tools/ps1/world_ab.sh   the clip path alone: render/clip.S against world.cpp's cell() (CLIP_ASM=0),
#                                             both under the assembly loops (AB_TINT=2: the faces hot.S hands out)
#   AB_CLIP=2 AB_TINT=2 tools/ps1/world_ab.sh   the same under the C loops: every face through the clip path
cd "$(dirname "$0")/../.." || exit 2
DIR=${1:-${TMPDIR:-/tmp}/sonicr_world_ab}
rm -rf "$DIR"
mkdir -p "$DIR"
fresh() { rm -f build/ps1/test/render/world.o build/ps1/test/render/hot.o build/ps1/test/render/clip.o build/ps1/test/sonicr.elf; }
TINT=()
[ -n "${AB_TINT:-}" ] && TINT=(--poke "g_srWorldTint=$AB_TINT@1")
fresh
A=(SR_AB=1)
[ "${AB_CLIP:-}" = 2 ] && A=(WORLD_ASM=0 CLIP_ASM=1)
env "${A[@]}" tools/ps1/world_poses.sh --kind test --shots --out "$DIR/asm" ${TINT[@]+"${TINT[@]}"} >"$DIR/asm.txt" 2>&1 || { echo "world_ab.sh: asm run failed"; tail -3 "$DIR/asm.txt"; exit 1; }
fresh
REF=(WORLD_ASM=0)
[ -n "${AB_CLIP:-}" ] && REF=(CLIP_ASM=0)
[ "${AB_CLIP:-}" = 2 ] && REF=(WORLD_ASM=0 CLIP_ASM=0)
env "${REF[@]}" tools/ps1/world_poses.sh --kind test --shots --out "$DIR/c" ${TINT[@]+"${TINT[@]}"} >"$DIR/c.txt" 2>&1 || { echo "world_ab.sh: C run failed"; tail -3 "$DIR/c.txt"; exit 1; }
fresh
python3 - "$DIR" <<'PY'
import csv, glob, os, sys
from PIL import Image, ImageChops
d = sys.argv[1]
def rows(k):
    with open(os.path.join(d, k, "poses.csv")) as f:
        return list(csv.DictReader(f))
skip = {"words", "words_most", "back_prims"}  # the build's own buffer use differs by the stamp text only
a, c = rows("asm"), rows("c")
bad = 0
for i, (ra, rc) in enumerate(zip(a, c)):
    diff = {k: (ra[k], rc[k]) for k in ra if k not in skip and ra[k] != rc[k]}
    if diff:
        bad += 1
        print(f"world_ab.sh: pose {i} counters differ {diff}")
if len(a) != len(c):
    bad += 1
for p in sorted(glob.glob(os.path.join(d, "asm", "shot*.png"))):
    q = os.path.join(d, "c", os.path.basename(p))
    A, B = Image.open(p).convert("RGB"), Image.open(q).convert("RGB")
    m = ImageChops.difference(A, B)
    m.paste((0, 0, 0), (160, 200, 320, 240))  # the build stamp
    if m.getbbox():
        bad += 1
        print(f"world_ab.sh: {os.path.basename(p)} differs in {m.getbbox()}")
print(f"world_ab.sh: {len(a)} poses, {'IDENTICAL' if not bad else f'{bad} differences'}")
sys.exit(1 if bad else 0)
PY
ST=$?
rm -rf "$DIR"
exit $ST
