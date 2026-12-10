#!/bin/bash
# The retail SCPH-101 BIOS memory-card screen with a card image (P14: title and icon).
#
#   tools/ps1/card_bios.sh CARD OUTDIR
#
# Boots the BIOS with no disc, enters MEMORY CARD, and selects the first file so its title reaches the screen's
# information panel. Frames: 620 Cross (the BIOS menu), 900 Left (the file grid), 950/1000/1050 Down, 1100 Cross
# (select); a capture every 30 vertical blanks from 30. The workspace's windowless DuckStation host (never while another run holds
# it), software renderer, NTSC-U, card in slot 1. Exit: 0 done, 2 busy/missing, 3 host failure.
set -uo pipefail
cd "$(dirname "$0")/../.."
WS=$(cd ../.. && pwd); [ -d "$WS/emu" ] || WS=$(cd ../../.. && pwd)  # the repo, or the suite's shadow
CARD=${1:?usage: card_bios.sh CARD OUTDIR}
OUT=${2:?usage: card_bios.sh CARD OUTDIR}
[ -f "$CARD" ] || { echo "card_bios.sh: no $CARD" >&2; exit 2; }
CARD=$(realpath "$CARD")   # the host moves its data root: a relative path would not resolve
# The workspace's GH3 host needs a disc; this is the stock DuckStation regtest host with a "BIOS" boot-path patch,
# built once into build/ps1/bios-host (see the P14 report for the recipe).
HOST=${BIOS_HOST:-$PWD/build/ps1/bios-host/duckstation-regtest}
[ -x "$HOST" ] || { echo "card_bios.sh: no $HOST (BIOS_HOST=...)" >&2; exit 2; }
for name in DuckStation duckstation-regtest; do
    if pgrep -x "$name" >/dev/null 2>&1; then echo "card_bios.sh: $name is running (another session); NOT RUN" >&2; exit 2; fi
done
mkdir -p "$OUT"
[ -n "${CARD_BIOS_KEEP:-}" ] || rm -f "$OUT"/frame_*.png
/usr/bin/timeout 180 "$HOST" -frames 1600 -dumpdir "$OUT" -dumpinterval 30 -renderer Software -console -log Info \
    -setting Main/EmulationSpeed=0 -setting GPU/UseThread=false -setting BIOS/PatchFastBoot=false \
    -setting "BIOS/SearchDirectory=$WS/data/bios" -setting BIOS/PathNTSCU=SCPH101.BIN \
    -setting Console/Region=NTSC-U -setting Pad1/Type=DigitalController \
    -setting MemoryCards/Card1Type=Shared -setting "MemoryCards/Card1Path=$CARD" \
    -input 620:1:Cross:1 -input 625:1:Cross:0 \
    -input 900:1:Left:1 -input 905:1:Left:0 \
    -input 950:1:Down:1 -input 955:1:Down:0 \
    -input 1000:1:Down:1 -input 1005:1:Down:0 \
    -input 1050:1:Down:1 -input 1055:1:Down:0 \
    -input 1100:1:Cross:1 -input 1105:1:Cross:0 BIOS >"$OUT/host.log" 2>&1
status=$?
[ $status -eq 0 ] || { echo "card_bios.sh: host exit $status (see $OUT/host.log)" >&2; exit 3; }
find "$OUT" -name 'frame_*.png' | grep -q . || { echo "card_bios.sh: no frames in $OUT" >&2; exit 3; }
echo "card_bios.sh: $(find "$OUT" -name 'frame_*.png' | wc -l | tr -d ' ') frames in $OUT"
