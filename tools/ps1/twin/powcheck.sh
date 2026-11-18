#!/bin/bash
# P07: tools/ps1/twin/powcheck.c on the host (seconds): the console powf gives the host's integer gains.
set -eu
cd "$(dirname "$0")/../../.."
D=build/powcheck; mkdir -p $D
sed -e 's/^double sqrt(/double sr_sqrt(/' -e 's/(float)sqrt(/(float)sr_sqrt(/' -e 's/\* sqrt((double)x)/* sr_sqrt((double)x)/' \
    -e 's/^double cos(/double sr_cos(/' -e 's/^float sqrtf(/float sr_sqrtf(/' -e 's/^float powf(/float sr_powf(/' \
    -e '/#include "include\/math.h"/d' source/ps1/libc/sr_math.c >$D/sr_math_host.c
/usr/bin/clang -O1 -ffp-contract=off -o $D/powcheck tools/ps1/twin/powcheck.c $D/sr_math_host.c -lm
st=0; $D/powcheck || st=$?
rm -rf $D
exit $st
