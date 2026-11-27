#!/bin/bash
# Boot with a private card and compare the cold reads with the host game.
#
#   tools/ps1/card_roundtrip.sh            the timing of record: DuckStation SCPH-101 (tools/ps1/ds_boot.sh)
#   P14_EMU=redux tools/ps1/card_roundtrip.sh   the same on PCSX-Redux when DuckStation is busy
set -eu
cd "$(dirname "$0")/../.."
EMUFLAG=--ds
[ "${P14_EMU:-ds}" = ds ] || EMUFLAG=""
tmp=$(mktemp -d "$PWD/build/card-test.XXXXXX")
tag=$(basename "$tmp")
trap 'rm -rf "$tmp" "build/oracle/runs/$tag"' EXIT
card=$tmp/card.mcd
python3 tools/ps1/srcard.py fill "$card" 2
cp "$card" "$tmp/before.mcd"
for boot in A B; do
    ref=$tmp/ref-$boot
    mkdir "$ref"
    chain=0
    [ "$boot" != B ] || chain=1
    KEEP_SAVES=$chain tools/ps1/oracle.sh --keep --tag "$tag" -- frames=5200 ghostslots=1 input=tests/ps1/inputs/menu_ta.txt trace=t.bin
    run=build/oracle/runs/$tag
    cp "$run/t.bin" "$ref/menu_ta.bin"
    cp "$run/save.bin" "$ref/menu_ta.save"
    cp "$run/menu.log" "$ref/menu_ta.menu"
    cp "$run/sound.log" "$ref/menu_ta.sound"
    CARD2="$card" SR_TRACE_REF="$ref" SR_CARD_MODE=0 tools/ps1/ps1_trace.sh menu_ta $EMUFLAG --vsyncs 24000
    name=$(python3 tools/ps1/srcard.py list "$card" | awk '/^BAHBRW-00009GHO/ { print $1 }')
    python3 tools/ps1/srcard.py extract "$card" "$name" "$tmp/ghost.bin" 0
    cmp "$tmp/ghost.bin" "$run/game/GHOST/G00.GHO"
done
# Keep the ghost test's save-dependent reference separate from the GP fixture.
python3 tools/ps1/srcard.py fill "$card" 2
CARD1="$card" SR_CARD_TEST=W SR_CARD_MODE=0 tools/ps1/ps1_trace.sh gp_tokens $EMUFLAG --vsyncs 40000
CARD2="$card" SR_CARD_TEST=R SR_CARD_MODE=0 tools/ps1/ps1_trace.sh gp_tokens $EMUFLAG --vsyncs 40000
python3 tools/ps1/srcard.py check "$card"
python3 - "$card" "$tmp/before.mcd" <<'PY'
import sys
from pathlib import Path
a,b = (Path(p).read_bytes() for p in sys.argv[1:])
if a[128:384] != b[128:384] or a[8192:3*8192] != b[8192:3*8192]:
    sys.exit("a foreign directory entry or data block changed")
PY
echo "PASS: cold card reads, both ports and foreign saves"
