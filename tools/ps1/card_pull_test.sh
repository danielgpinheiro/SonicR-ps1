#!/bin/bash
# Exercise a physical slot-1 ejection after the card ACKs the address byte.
set -eu
cd "$(dirname "$0")/../.."
mkdir -p build
run=$(mktemp -d "$PWD/build/p14-pull.XXXXXX")
trap 'rm -rf "$run"' EXIT
mkdir "$run/disc"
echo 1 >"$run/disc/CARDTIME.TXT"
echo frames=20 >"$run/disc/RUN.TXT"
python3 ../../tests/tools/mkcard.py blank "$run/card.mcd"
cp "$run/card.mcd" "$run/before.mcd"
SRTEST_DIR="$run/disc" tools/ps1/mkdisc.sh gametest >/dev/null
CARD1="$run/card.mcd" CARD_PULL=1 tools/ps1/headless.sh --kind gametest --no-build --frames 1700 \
    --watch g_srCardProbe:4,g_srFrame,g_srFiber:3 --out "$run/emu" --timeout 120 >/dev/null
python3 - "$run/emu/tty.log" <<'PY'
import re
import sys
from pathlib import Path
log = Path(sys.argv[1]).read_text(errors="replace")
if "CARD PULLED during sector write" not in log:
    sys.exit("FAIL: emulator never ejected the card")
row = next(line for line in log.splitlines() if line.startswith("RAM 1700 "))
print(row)
result = int(re.search(r"g_srCardProbe\[2\]=(\d+)", row)[1])
if result == 0:
    sys.exit("FAIL: async write never delivered its completion callback")
if result == 1:
    sys.exit("FAIL: interrupted write returned success")
PY
cmp "$run/before.mcd" "$run/card.mcd"
echo "PASS: interrupted first sector returned an error and preserved the image"
