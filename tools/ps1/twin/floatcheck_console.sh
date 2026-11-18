#!/bin/bash
# P07: tools/ps1/twin/floatcheck.py on a console kind's shared-code objects (build/ps1/<kind>/game_src, built first).
#   tools/ps1/twin/floatcheck_console.sh [game|gametest]
set -eu
cd "$(dirname "$0")/../../.."
K=${1:-game}
[ -d build/ps1/$K/game_src ] || { echo "floatcheck_console.sh: build/ps1/$K has no game objects (make -C source/ps1 GAME=1)"; exit 2; }
D=$(mktemp -d)
trap 'rm -rf "$D"' EXIT
for o in build/ps1/$K/game_src/*.o; do
    b=$(basename "$o" .o); b=${b#src_}; b=${b#sound_}; b=${b#input_}; b=${b#oracle_}; b=${b#twin_}
    ln -s "$PWD/$o" "$D/$b.o"
done
python3 -I tools/ps1/twin/floatcheck.py "$D" tools/ps1/twin/float_allow.txt
