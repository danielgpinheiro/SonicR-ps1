#!/bin/bash
# Masters build/ps1/<kind>/game.bin + game.cue for one build kind (release | test | perf | game | gametest; P12e: gamedbg,
# gametestdbg = game / gametest with the debug overlay, plan D46).
#
#   tools/ps1/mkdisc.sh [KIND]
#
# The disc: SYSTEM.CNF (boots SONICR.EXE; there is no PSX.EXE), SONICR.EXE, VERSION.TXT (the repository's commit),
# TEST.BIN (64 KiB of a fixed pseudo-random sequence; its CRC-32 is baked into build/ps1/<kind>/test_crc.h so the
# EXE proves the disc read) and PAD.BIN (4 MiB, mastered last, so the boot test can seek far and come back).
# P04-A load test: when the converter's output exists (build/ps1data, `srconv.py all`), Resort Island's TEX1N.PAK,
# SKY1DC.PAK and CRS1.PAK go on the disc too, and build/ps1/<kind>/packs.txt lists them with the CRC-32 of the VRAM
# rectangles each uploads (what the TEST build reads back); without them packs.txt is empty.
# No licence data is written unless SR_LICENSE names a licence file (P17: the user's own, e.g. the PsyQ SDK's
# LICENSEA.DAT; the console's cold boot checks the "PS" logo in it, psx-spx cdromformat.md), so emulators and a modified
# console boot the image either way.
# P17 (D70): outside the workspace SR_DATA names the PC install (default ../SonicR_Data), MKPSXISO the mkpsxiso binary
# (default the workspace's, else mkpsxiso on PATH).
# Reproducible: fixed dates (directories too: without one mkpsxiso stamps the build time, P17), no host paths or times
# inside the image.
# The EXE on the disc must be the one just built: the script reads the build stamp out of the EXE and compares it
# with build/ps1/<kind>/srbuild.h, and refuses on a mismatch.
set -eu
cd "$(dirname "$0")/../.."
ROOT=$(pwd)
KIND=${1:-release}
DATA=${SR_DATA:-../SonicR_Data}
case "$KIND" in release) FLAG="" ;; test) FLAG="TEST=1" ;; perf) FLAG="PERF=1" ;; game) FLAG="GAME=1" ;;
gametest) FLAG="GAME=1 TEST=1" ;; gamedbg) FLAG="GAME=1 DEBUG_OVERLAY=1" ;;
gametestdbg) FLAG="GAME=1 TEST=1 DEBUG_OVERLAY=1" ;;
*) echo "mkdisc.sh: unknown kind $KIND" >&2; exit 4 ;; esac
OUT=build/ps1/$KIND
ISO=$OUT/iso
mkdir -p "$ISO"

CRC=$(python3 - "$ISO/TEST.BIN" "$ISO/PAD.BIN" <<'PY'
import sys, zlib
x, out = 0x534F4E52, bytearray()          # a 32-bit linear congruential sequence, seed "SONR"
for _ in range(65536):
    x = (x * 1664525 + 1013904223) & 0xFFFFFFFF
    out.append(x >> 24)
data = bytes(out)
pad = bytes(((i * 31 + 5) & 0xFF) for i in range(65536)) * 64  # 4 MiB
for path, want in ((sys.argv[1], data), (sys.argv[2], pad)):
    try:
        same = open(path, 'rb').read() == want
    except OSError:
        same = False
    if not same:
        open(path, 'wb').write(want)
print('%08x' % (zlib.crc32(data) & 0xFFFFFFFF))
PY
)
HDR=$OUT/test_crc.h
NEW="#define SR_TEST_CRC 0x${CRC}u"
# make compares times to the second: an object built in the same second as the new header would pass for current,
# so the one file that reads the header is removed with it.
if [ ! -f "$HDR" ] || [ "$(cat "$HDR")" != "$NEW" ]; then printf '%s\n' "$NEW" >"$HDR"; rm -f "$OUT/main.o"; fi

# Build (again if the CRC header was new) so the EXE carries this disc's CRC.
if ! make -s --no-print-directory -C source/ps1 $FLAG >"$OUT/make.log" 2>&1; then
    echo "mkdisc.sh: build failed:" >&2; grep -E 'error|Error' -A4 "$OUT/make.log" | head -30 >&2; exit 1
fi

EXE=$OUT/sonicr.ps-exe
WANT=$(sed -n 's/^#define SR_STAMP "\(.*\)"$/\1/p' "$OUT/srbuild.h")
if ! LC_ALL=C grep -a -q -F "$WANT" "$EXE"; then
    echo "mkdisc.sh: $EXE does not carry the stamp '$WANT' of $OUT/srbuild.h; refusing" >&2
    exit 1
fi

DATE=20261115000000
PACKDIR=build/ps1data
PACKS=(TEX1N.PAK SKY1DC.PAK CRS1.PAK)
PACKXML=""
: >"$OUT/packs.txt"
if [ -f "$PACKDIR/TEX1N.PAK" ] && [ -f "$PACKDIR/SKY1DC.PAK" ] && [ -f "$PACKDIR/CRS1.PAK" ]; then
    python3 -I tools/ps1/srconv/srconv.py vramcrc "${PACKS[@]/#/$PACKDIR/}" >"$OUT/packs.txt" || {
        echo "mkdisc.sh: a pack in $PACKDIR does not parse; run srconv.py all" >&2; exit 1; }
    for p in "${PACKS[@]}"; do
        PACKXML="$PACKXML			<file name=\"$p\" type=\"data\" source=\"$ROOT/$PACKDIR/$p\" date=\"$DATE\"/>
"
    done
fi
# P05 lap sweep: the oracle's camera over lap 1 (tools/ps1/campath.py), numbers only; CAM_SRC = another copy
# (world_sweep.sh --emu ds: one with the start-at-boot flag)
CAM=${CAM_SRC:-$PACKDIR/CAM1.BIN}
case "$CAM" in /*) ;; *) CAM=$ROOT/$CAM ;; esac
if [ -f "$CAM" ]; then
    PACKXML="$PACKXML			<file name=\"CAM1.BIN\" type=\"data\" source=\"$CAM\" date=\"$DATE\"/>
"
fi

# P07 game kinds: every course and texture pack at the root (P08: the sky packs in SKY/), and the game's own files mirrored from the user's
# install (tools/ps1/game_disc.py; the data is checked against the manifest first).
GAMEXML=""
case "$KIND" in game | gametest | gamedbg | gametestdbg)
    [ -f "$PACKDIR/CRS5.PAK" ] || { echo "mkdisc.sh: $KIND needs the converter's packs (srconv.py all)" >&2; exit 1; }
    tools/ps1/check_data.sh "$DATA" >"$OUT/check_data.log" 2>&1 || {
        echo "mkdisc.sh: the data does not match the manifest:" >&2; tail -5 "$OUT/check_data.log" >&2; exit 1; }
    for p in $(cd "$PACKDIR" && ls CRS?.PAK TEX??.PAK); do
        case " ${PACKS[*]} " in *" $p "*) continue ;; esac
        PACKXML="$PACKXML			<file name=\"$p\" type=\"data\" source=\"$ROOT/$PACKDIR/$p\" date=\"$DATE\"/>
"
    done
    # P08: every course's skies in SKY/ (45 files at the root would push SYSTEM.CNF out of the root directory's first
    # sector, the only one the retail BIOS reads)
    PACKXML="$PACKXML			<dir name=\"SKY\" date=\"$DATE\">
"
    for p in $(cd "$PACKDIR" && ls SKY???.PAK); do
        PACKXML="$PACKXML				<file name=\"$p\" type=\"data\" source=\"$ROOT/$PACKDIR/$p\" date=\"$DATE\"/>
"
    done
    PACKXML="$PACKXML			</dir>
"
    # P08: the racer packs and the shared pages in CHR/ (srconv.py chars); P13: the menu packs CHM0-9 first, in a row (character select reads its roster in disc order)
    [ -f "$PACKDIR/SHR.PAK" ] || { echo "mkdisc.sh: $KIND needs the racer packs (srconv.py chars)" >&2; exit 1; }
    PACKXML="$PACKXML			<dir name=\"CHR\" date=\"$DATE\">
"
    for p in $(cd "$PACKDIR" && ls CHM?.PAK CHR?.PAK SHR.PAK ICN?.PAK); do
        PACKXML="$PACKXML				<file name=\"$p\" type=\"data\" source=\"$ROOT/$PACKDIR/$p\" date=\"$DATE\"/>
"
    done
    PACKXML="$PACKXML			</dir>
"
    # P10: the effects bank and the replay clips in SND/ (srconv.py sound)
    [ -f "$PACKDIR/SFX.BNK" ] || { echo "mkdisc.sh: $KIND needs the effects bank (srconv.py sound)" >&2; exit 1; }
    PACKXML="$PACKXML			<dir name=\"SND\" date=\"$DATE\">
"
    for p in SFX.BNK RPL1.BNK RPL2.BNK RPL3.BNK RPL4.BNK RPL5.BNK RPL6.BNK; do
        PACKXML="$PACKXML				<file name=\"$p\" type=\"data\" source=\"$ROOT/$PACKDIR/$p\" date=\"$DATE\"/>
"
    done
    PACKXML="$PACKXML			</dir>
"
    # P11: the front end's pages and scenes in UI/ (srconv.py ui)
    [ -f "$PACKDIR/UI.PAK" ] && [ -f "$PACKDIR/FRTEX.PAK" ] || { echo "mkdisc.sh: $KIND needs the front end's packs (srconv.py ui)" >&2; exit 1; }
    PACKXML="$PACKXML			<dir name=\"UI\" date=\"$DATE\">
"
    # the results' decoration + trophies per course and its atlas per variant (Radiant Emerald: no snow)
    for p in UI.PAK UI_ENG.PAK UI_FRE.PAK UI_GER.PAK UI_ITA.PAK UI_SPA.PAK FRONT.PAK FRTEX.PAK TITLE.PAK \
             RES1.PAK RES2.PAK RES3.PAK RES4.PAK RES5.PAK RTX1N.PAK RTX1S.PAK RTX2N.PAK RTX2S.PAK RTX3N.PAK RTX3S.PAK \
             RTX4N.PAK RTX4S.PAK RTX5N.PAK; do
        PACKXML="$PACKXML				<file name=\"$p\" type=\"data\" source=\"$ROOT/$PACKDIR/$p\" date=\"$DATE\"/>
"
    done
    # P11 WP4: the front end's overlay, the section .front of this EXE's link (front.ld), never an older one
    OVL=$OUT/Overlay.front
    [ -s "$OVL" ] && [ ! "$OVL" -ot "$EXE" ] || { echo "mkdisc.sh: $OVL missing or older than $EXE" >&2; exit 1; }
    # WP-HW1 (plan D69): the code followed by its CRC-32 (little endian; ui/overlay.c checks it and reads it again on
    # a mismatch: a console's late CD interrupt can spoil a sector)
    python3 -I -c 'import sys, zlib; d = open(sys.argv[1], "rb").read(); open(sys.argv[2], "wb").write(d + zlib.crc32(d).to_bytes(4, "little"))' \
        "$OVL" "$OUT/FRONT.OVL"
    OVL=$OUT/FRONT.OVL
    PACKXML="$PACKXML				<file name=\"FRONT.OVL\" type=\"data\" source=\"$ROOT/$OVL\" date=\"$DATE\"/>
"
    PACKXML="$PACKXML			</dir>
"
    GAMEXML=$(python3 -I tools/ps1/game_disc.py "$DATA" tools/ps1/game_files.txt "$DATE" 2>"$OUT/game_disc.log") || {
        cat "$OUT/game_disc.log" >&2; exit 1; }
    python3 -I tools/ps1/game_disc.py --sizes "$DATA" >"$ISO/MUSIC.SZ"
    GAMEXML="$GAMEXML
			<file name=\"MUSIC.SZ\" type=\"data\" source=\"$ROOT/$ISO/MUSIC.SZ\" date=\"$DATE\"/>
			<file name=\"CDDA.TOC\" type=\"data\" source=\"$ROOT/$ISO/CDDA.TOC\" date=\"$DATE\"/>
"
    # P10: the soundtrack as CD audio tracks 2-21 (tools/ps1/cdda_toc.py): MUSIC=full links the install's tracks (the
    # game kind's default), MUSIC=short the first 10 s of each (gametest's), MUSIC=none no tracks (CDDA.TOC all zero:
    # the console plays nothing); CDDA.TOC is filled by a second pass below
    MUSIC=${MUSIC:-$([ "${KIND%dbg}" = game ] && echo full || echo short)}
    AUDIOXML=
    [ "$MUSIC" = none ] || AUDIOXML=$(python3 -I tools/ps1/cdda_toc.py tracks "$DATA" "$OUT" "$MUSIC") || exit 1
    TRACKDIR=$([ "$MUSIC" = short ] && echo build/ps1/music-short || echo "$OUT/music")
    python3 -I tools/ps1/cdda_toc.py toc "" "$TRACKDIR" "$ISO/CDDA.TOC"
    # gametest: the run of tools/ps1/ps1_trace.sh (SRTEST_DIR: RUN.TXT, INPUT.TXT, ARGS.TXT, RING.TXT)
    if [ "${KIND%dbg}" = gametest ] && [ -n "${SRTEST_DIR:-}" ]; then
        GAMEXML="$GAMEXML			<dir name=\"SRTEST\" date=\"$DATE\">
"
        for f in "$SRTEST_DIR"/*; do
            GAMEXML="$GAMEXML				<file name=\"$(basename "$f")\" type=\"data\" source=\"$(cd "$(dirname "$f")" && pwd)/$(basename "$f")\" date=\"$DATE\"/>
"
        done
        GAMEXML="$GAMEXML			</dir>
"
    fi ;;
esac

# P11 WP7: the game kinds' file table (tools/ps1/filetable.py), read at boot instead of the directory walk; a zero
# placeholder of its fixed size in the first pass, filled from the image by the last one below
TBLXML=
case "$KIND" in game | gametest | gamedbg | gametestdbg)
    python3 -I tools/ps1/filetable.py blank "$ISO/FILES.TBL"
    TBLXML="			<file name=\"FILES.TBL\" type=\"data\" source=\"$ROOT/$ISO/FILES.TBL\" date=\"$DATE\"/>
" ;;
esac
printf 'BOOT = cdrom:\\SONICR.EXE;1\r\nTCB = 4\r\nEVENT = 10\r\nSTACK = 801FFF00\r\n' >"$ISO/SYSTEM.CNF"
python3 tools/ps1/gen_version.py "$ISO/VERSION.TXT" "$ROOT" >/dev/null

LICXML=
if [ -n "${SR_LICENSE:-}" ]; then
    [ -f "$SR_LICENSE" ] || { echo "mkdisc.sh: SR_LICENSE: no file $SR_LICENSE" >&2; exit 1; }
    LICXML="		<license file=\"$(cd "$(dirname "$SR_LICENSE")" && pwd)/$(basename "$SR_LICENSE")\"/>
"
fi
cat >"$OUT/disc.xml" <<XML
<?xml version="1.0" encoding="UTF-8"?>
<iso_project image_name="$ROOT/$OUT/game.bin" cue_sheet="$ROOT/$OUT/game.cue">
	<track type="data">
		<identifiers system="PLAYSTATION" application="PLAYSTATION" volume="SONICR" volume_set="SONICR" publisher="SONICRPS1" data_preparer="MKPSXISO" creation_date="2026111500000000" modification_date="2026111500000000"/>
${LICXML}		<directory_tree>
			<file name="SYSTEM.CNF" type="data" source="$ROOT/$ISO/SYSTEM.CNF" date="$DATE"/>
${TBLXML}			<file name="SONICR.EXE" type="data" source="$ROOT/$EXE" date="$DATE"/>
			<file name="VERSION.TXT" type="data" source="$ROOT/$ISO/VERSION.TXT" date="$DATE"/>
			<file name="TEST.BIN" type="data" source="$ROOT/$ISO/TEST.BIN" date="$DATE"/>
${PACKXML}${GAMEXML}			<file name="PAD.BIN" type="data" source="$ROOT/$ISO/PAD.BIN" date="$DATE"/>
		</directory_tree>
	</track>
${AUDIOXML:-}
</iso_project>
XML

MK=${MKPSXISO:-../mkpsxiso-2.30-Darwin/bin/mkpsxiso}
[ -x "$MK" ] || MK=$(command -v mkpsxiso) || { echo "mkdisc.sh: no mkpsxiso (set MKPSXISO or put it on PATH)" >&2; exit 1; }
"$MK" -y "$OUT/disc.xml" >"$OUT/mkpsxiso.log" 2>&1 || {
    echo "mkdisc.sh: mkpsxiso failed:" >&2; cat "$OUT/mkpsxiso.log" >&2; exit 1; }
if [ -n "${AUDIOXML:-}" ]; then
    # the second pass: the tracks' places from the cue into CDDA.TOC (same size, so the data track keeps its layout)
    python3 -I tools/ps1/cdda_toc.py toc "$OUT/game.cue" "$TRACKDIR" "$ISO/CDDA.TOC" || exit 1
    "$MK" -y "$OUT/disc.xml" >"$OUT/mkpsxiso.log" 2>&1 || {
        echo "mkdisc.sh: mkpsxiso failed:" >&2; cat "$OUT/mkpsxiso.log" >&2; exit 1; }
    python3 -I tools/ps1/cdda_toc.py toc "$OUT/game.cue" "$TRACKDIR" "$OUT/cdda_check.toc" &&
        cmp -s "$ISO/CDDA.TOC" "$OUT/cdda_check.toc" || { echo "mkdisc.sh: CDDA.TOC moved between passes" >&2; exit 1; }
    rm -f "$OUT/cdda_check.toc"
fi
if [ -n "$TBLXML" ]; then
    # the table of this image, then the image again with it (same size: no LBA moves), then the table of the new image
    # must be the one it carries
    python3 -I tools/ps1/filetable.py write "$OUT/game.bin" "$ISO/FILES.TBL" 2>"$OUT/filetable.log" || {
        cat "$OUT/filetable.log" >&2; exit 1; }
    "$MK" -y "$OUT/disc.xml" >"$OUT/mkpsxiso.log" 2>&1 || {
        echo "mkdisc.sh: mkpsxiso failed:" >&2; cat "$OUT/mkpsxiso.log" >&2; exit 1; }
    python3 -I tools/ps1/filetable.py write "$OUT/game.bin" "$OUT/files_check.tbl" 2>/dev/null &&
        cmp -s "$ISO/FILES.TBL" "$OUT/files_check.tbl" || { echo "mkdisc.sh: FILES.TBL moved between passes" >&2; exit 1; }
    rm -f "$OUT/files_check.tbl"
fi
echo "mkdisc.sh: $KIND '$WANT', TEST.BIN crc 0x$CRC, packs $(wc -l <"$OUT/packs.txt" | tr -d ' '), $(wc -c <"$OUT/game.bin" | tr -d ' ') bytes, sha256 $(shasum -a 256 "$OUT/game.bin" | cut -c1-16)"
