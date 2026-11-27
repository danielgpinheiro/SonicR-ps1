#!/bin/bash
# DuckStation capacity, CRC rejection and drop-oldest checks on disposable images.
set -eu
cd "$(dirname "$0")/../.."
tmp=$(mktemp -d "$PWD/build/card-cases.XXXXXX")
trap 'rm -rf "$tmp"' EXIT
card=$tmp/card.mcd
for mode in raw full ram; do
    case "$mode" in
        raw) python3 tools/ps1/srcard.py raw "$card"; expect=2 ;;
        full) python3 tools/ps1/srcard.py fill "$card" 14; expect=2 ;;
        ram) python3 tools/ps1/srcard.py fill "$card" 12; expect=3 ;;
    esac
    cp "$card" "$tmp/before"
    CARD1="$card" SR_CARD_MODE=$expect tools/ps1/ps1_trace.sh basic_idle --ds
    cmp "$tmp/before" "$card"
done
SR_CARD_MODE=1 tools/ps1/ps1_trace.sh basic_idle --ds
python3 tools/ps1/srcard.py format "$card"
CARD1="$card" SR_CARD_TEST=D tools/ps1/ps1_trace.sh basic_idle --ds --vsyncs 30000
python3 - "$card" <<'PY'
import sys
sys.path.insert(0, "tools/ps1")
import srcard
data = open(sys.argv[1], "rb").read()
name, = [e['name'] for e in srcard.directory(data) if e['name'].startswith("BAHBRW-00009GHO")]
generation, _, slots = srcard.decode(name, srcard.read_file(data, name)['payload'])
if generation != 3 or sorted(slots) != [1, 2]:
    raise SystemExit(f"wrong ghost survivors for generation {generation}: {sorted(slots)}")
PY
cp "$card" "$tmp/previous"
# the card holds the D ghosts: the run's save block is theirs, not the no-card oracle's
CARD1="$card" SR_CARD_TEST=F SR_CARD_MODE=3 SR_SAVE_CARD=1 tools/ps1/ps1_trace.sh basic_idle --ds --vsyncs 12000
python3 - "$tmp/previous" "$card" <<'CHECK'
import sys
sys.path.insert(0, "tools/ps1")
import srcard
def ghost_image(path):
    data = open(path, "rb").read()
    entry, = [e for e in srcard.directory(data) if e['name'].startswith("BAHBRW-00009GHO")]
    return entry, srcard.read_file(data, entry['name'])
if ghost_image(sys.argv[1]) != ghost_image(sys.argv[2]):
    sys.exit("interrupted write changed the committed ghost")
CHECK
python3 tools/ps1/srcard.py format "$card"
CARD1="$card" SR_CARD_TEST=W tools/ps1/ps1_trace.sh gp_tokens --ds --vsyncs 40000
python3 - "$card" <<'PY'
import sys
from pathlib import Path
sys.path.insert(0, "tools/ps1")
import srcard
path = Path(sys.argv[1])
data = bytearray(path.read_bytes())
entry, = [e for e in srcard.directory(data) if e['name'].startswith("BAHBRW-00009SAVE")]
data[entry['blocks'][0]*8192+256+20] ^= 1
path.write_bytes(data)
PY
cp "$card" "$tmp/before"
CARD1="$card" SR_CARD_TEST=C tools/ps1/ps1_trace.sh basic_idle --ds --vsyncs 12000
cmp "$tmp/before" "$card"
echo "PASS: capacity modes, drop-oldest and damaged slot rejection"
