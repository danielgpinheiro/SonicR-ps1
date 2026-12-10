#!/bin/bash
# P17 (plan D70): build the Sonic R PlayStation disc from your own PC install, in one command.
#
#   tools/ps1/build_disc.sh [--debug-overlay] [--music full|none]
#
# Environment (each optional; the defaults are what a checkout inside the author's workspace has):
#   SR_DATA     the Sonic R PC install (default ../SonicR_Data, beside this repository)
#   NUGGET      a nugget checkout, psyqo's home (default ../nugget, beside this repository)
#   MKPSXISO    the mkpsxiso binary (default: mkpsxiso on PATH)
#   PSXAVENC    the psxavenc binary (default: psxavenc on PATH)
#   SR_LICENSE  a PlayStation licence file (e.g. the PsyQ SDK's LICENSEA.DAT): written to the disc's licence sectors,
#               which a real console's cold boot checks; without it the disc is unlicensed (emulators and most
#               optical drive emulators / modded consoles still boot it)
#   CC          the host C compiler for the converter's helper (default cc)
# Steps: the prerequisites, the data check (tools/ps1/check_data.sh against tools/ps1/pc_manifest.txt), the converter
# (tools/ps1/srconv/srconv.py all -> build/ps1data), the game (make -C source/ps1 GAME=1), the disc
# (tools/ps1/mkdisc.sh game, CD audio tracks from the install's music). Result: build/ps1/disc/SonicR.bin + .cue.
# Guide: docs/ps1/build.md.
set -uo pipefail
cd "$(dirname "$0")/../.."
KIND=game; FLAGS=(GAME=1); MUSIC=full
while [ $# -gt 0 ]; do
    case "$1" in
    --debug-overlay) KIND=gamedbg; FLAGS=(GAME=1 DEBUG_OVERLAY=1); shift ;;
    --music) MUSIC=${2:?}; shift 2 ;;
    -h|--help) sed -n '2,20p' "$0"; exit 0 ;;
    *) echo "build_disc.sh: unknown option $1 (see --help)" >&2; exit 4 ;;
    esac
done
case "$MUSIC" in full | none) ;; *) echo "build_disc.sh: --music is full or none" >&2; exit 4 ;; esac

export SR_DATA=${SR_DATA:-../SonicR_Data}
export NUGGET=${NUGGET:-$(pwd)/../nugget}
CC=${CC:-cc}
say() { echo "build_disc: $*"; }
miss=0
need() {  # need WHAT HINT TEST...
    local what=$1 hint=$2; shift 2
    if ! "$@" >/dev/null 2>&1; then echo "build_disc: MISSING $what - $hint" >&2; miss=1; fi
}

# 1. prerequisites
need "the MIPS toolchain (mipsel-none-elf-gcc)" "install it as psyqo's documentation says, and put it on PATH" \
    command -v mipsel-none-elf-gcc
need "nugget at $NUGGET" "git clone https://github.com/pcsx-redux/nugget.git beside this repository, or set NUGGET" \
    test -f "$NUGGET/psyqo/psyqo.mk"
if [ -n "${MKPSXISO:-}" ]; then need "mkpsxiso at $MKPSXISO" "set MKPSXISO to the binary" test -x "$MKPSXISO"
elif [ -x ../mkpsxiso-2.30-Darwin/bin/mkpsxiso ]; then :
else need "mkpsxiso" "install mkpsxiso 2.x and put it on PATH, or set MKPSXISO" command -v mkpsxiso; fi
if [ -n "${PSXAVENC:-}" ]; then need "psxavenc at $PSXAVENC" "set PSXAVENC to the binary" test -x "$PSXAVENC"
elif [ -x ../../third_party/psxavenc/build/psxavenc ]; then :
else need "psxavenc" "build psxavenc and put it on PATH, or set PSXAVENC" command -v psxavenc; fi
need "python3 (3.9 or newer)" "install Python 3" python3 -c 'import sys; sys.exit(sys.version_info < (3, 9))'
need "a host C compiler ($CC)" "install clang or gcc, or set CC" command -v "$CC"
need "make" "install GNU make" command -v make
need "git" "install git (the build stamp is the repository's commit)" command -v git
need "the Sonic R PC install at $SR_DATA" "set SR_DATA to the folder that holds SONICR.EXE" test -d "$SR_DATA"
[ $miss = 0 ] || { echo "build_disc: fix the lines above, then run this again (docs/ps1/build.md)" >&2; exit 2; }
[ -z "${SR_LICENSE:-}" ] || [ -f "$SR_LICENSE" ] || { echo "build_disc: SR_LICENSE: no file $SR_LICENSE" >&2; exit 2; }

# 2. the data
say "checking the game data in $SR_DATA"
mkdir -p build
tools/ps1/check_data.sh "$SR_DATA" >build/check_data.log 2>&1 || {
    echo "build_disc: the data does not match the 1998 PC release this port expects:" >&2
    tail -8 build/check_data.log >&2; exit 3; }

# 3. the converter (its course-1 camera path runs the game's logic on the host once: the oracle, a plain C build)
if [ ! -x build/oracle/sonicr_oracle ]; then
    say "building the host helper (the game's logic, no window)"
    make -C source/sdl ORACLE=1 -j8 CC="$CC" >build/oracle_build.log 2>&1 || {
        echo "build_disc: the host helper did not build (build/oracle_build.log):" >&2; tail -15 build/oracle_build.log >&2
        exit 5; }
fi
say "converting the game's data (about a minute)"
python3 -I tools/ps1/srconv/srconv.py all --data "$SR_DATA" >build/srconv.log 2>&1 || {
    echo "build_disc: the converter failed (build/srconv.log):" >&2; tail -15 build/srconv.log >&2; exit 5; }

# 4. the game
say "compiling the game ($KIND)"
make -C source/ps1 "${FLAGS[@]}" -j8 >build/ps1_build.log 2>&1 || {
    echo "build_disc: the game did not compile (build/ps1_build.log):" >&2; tail -20 build/ps1_build.log >&2; exit 6; }

# 5. the disc
say "mastering the disc (music: $MUSIC)"
MUSIC=$MUSIC tools/ps1/mkdisc.sh "$KIND" >build/mkdisc.log 2>&1 || {
    echo "build_disc: mastering failed (build/mkdisc.log):" >&2; tail -15 build/mkdisc.log >&2; exit 7; }
D=build/ps1/disc
mkdir -p "$D"
rm -f "$D/SonicR.bin" "$D/SonicR.cue"
ln "build/ps1/$KIND/game.bin" "$D/SonicR.bin" 2>/dev/null || cp "build/ps1/$KIND/game.bin" "$D/SonicR.bin"  # a hard link: no second 700 MB
sed 's/"game\.bin"/"SonicR.bin"/' "build/ps1/$KIND/game.cue" >"$D/SonicR.cue"
SUM=$(python3 -c 'import hashlib, sys; h = hashlib.sha256()
with open(sys.argv[1], "rb") as f:
    for b in iter(lambda: f.read(1 << 20), b""): h.update(b)
print(h.hexdigest())' "$D/SonicR.bin")
say "done: $D/SonicR.bin + SonicR.cue ($(wc -c <"$D/SonicR.bin" | tr -d ' ') bytes, sha256 $SUM)"
say "$(grep -o "'SONICR [^']*'" build/mkdisc.log | head -1) $([ -n "${SR_LICENSE:-}" ] && echo licensed || echo "unlicensed (SR_LICENSE not set)")"
