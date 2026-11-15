#!/bin/bash
# `make -C source/ps1 test`: the TEST=1 build's checks, headless.
#   1. tools/ps1/run.sh --kind test: boots, the five boot tests, 30 Hz, stack guard.
#   2. scripted pad: CROSS+START, then UP, read back from g_srPad (bit n = psyqo AdvancedPad::Button n).
#   3. the stop path: g_srTestStop poked -> sr::stop() -> message set, frames stop, the screen is two colours.
# Exit 0 when all pass. Run directories are deleted on a pass.
set -uo pipefail
cd "$(dirname "$0")/../.."
tools/ps1/run.sh --kind test || exit 1
OUT=build/ps1/test/hl/self
[ -d "$OUT" ] && rm -r "$OUT"
mkdir -p "$OUT"
printf '480,CROSS+START\n540,UP\n' >"$OUT/keys.csv"
tools/ps1/headless.sh --kind test --no-build --frames 720 --capture 715 --input "$OUT/keys.csv" \
    --poke g_srTestStop=1@600 --watch g_srFrame,g_srPad,g_srStopMessage --out "$OUT" >"$OUT/out.txt" 2>&1
ST=$?
[ $ST -eq 0 ] || { echo "selftest.sh: FAIL (headless.sh exit $ST, $OUT/out.txt)"; exit $ST; }
python3 - "$OUT/out.txt" <<'PY'
import re, sys
text = open(sys.argv[1], errors='replace').read()
ram = {}
for line in text.splitlines():
    if line.startswith('RAM '):
        ram[int(line.split()[1])] = dict((k, int(v)) for k, v in re.findall(r'(\w+)=(\d+)', line))
bad = []
if ram[481]['g_srPad'] != 0x80004008: bad.append('pad at 481: %08x, expected CROSS+START 80004008' % ram[481]['g_srPad'])
if ram[541]['g_srPad'] != 0x80000010: bad.append('pad at 541: %08x, expected UP 80000010' % ram[541]['g_srPad'])
if ram[541]['g_srStopMessage'] != 0: bad.append('stopped too early')
if ram[720]['g_srStopMessage'] == 0: bad.append('no stop message')
if ram[720]['g_srFrame'] != ram[661]['g_srFrame']: bad.append('frames went on after the stop')
if 'SONICR STOP: test: the allocation-failure path' not in text: bad.append('no stop line on the TTY')
if not re.search(r'shot715\.raw .* colours=2\b', text): bad.append('stop screen is not two colours')
print('selftest.sh: pad and stop path ' + ('FAIL: ' + '; '.join(bad) if bad else 'PASS'))
sys.exit(1 if bad else 0)
PY
ST=$?
[ $ST -eq 0 ] && rm -r "$OUT"
exit $ST
