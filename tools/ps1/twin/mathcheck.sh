#!/bin/bash
# P06: build and run tools/ps1/twin/mathcheck.c (the integer maths of source/ps1/sr_imath.c against the oracle's
# double / float expressions; docs/ps1/float-sites.md). usage: tools/ps1/twin/mathcheck.sh [MILLIONS]  (default 4)
set -uo pipefail
cd "$(dirname "$0")/../../.."
mkdir -p build
/usr/bin/clang -O2 -Wall -Wextra -Werror -ffp-contract=off -Isource/ps1 tools/ps1/twin/mathcheck.c source/ps1/sr_imath.c \
    -lm -o build/mathcheck || { echo "mathcheck.sh: build failed"; exit 2; }
build/mathcheck "${1:-4}" | tail -2
st=${PIPESTATUS[0]}
rm -f build/mathcheck
exit $st
