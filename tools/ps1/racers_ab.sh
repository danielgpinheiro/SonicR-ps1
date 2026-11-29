#!/bin/bash
# P16 round 7 (step D2): the racers' limbs in assembly (render/racers_hot.S) against racers.cpp's C reference
# (RACERS_ASM=0). Each input log runs paced (one tick a frame, SR_PACED=2) on the gametest kind of both builds
# (DuckStation host); the racers' primitive words of every race frame, folded into g_srRacerAb (links relative to the
# buffer) with the frame, word and face counts, must be identical, and the logs' traces must pass (ps1_trace.sh's own
# verdict).
#
# The objects' words are folded the same way (g_srObjAb) and compared too. AB_VAR names the switch built 1 against 0
# (default RACERS_ASM).
#
#   [AB_VAR=NAME] tools/ps1/racers_ab.sh [LOG...]      exit 0 = identical (default: every race log)
cd "$(dirname "$0")/../.." || exit 2
LOGS=("$@")
[ ${#LOGS[@]} -gt 0 ] || LOGS=(race_course1 race_course2 race_course3 race_course4 race_course5 race_course1_rain
    race_ta_reverse race_ta_tag race_ta_balloon replay_course1 race_char0 race_char3 race_char5 race_char8)
ELF=build/ps1/gametest/sonicr.elf
RAM=build/ps1/gametest/ds/game/ram.bin
VAR=${AB_VAR:-RACERS_ASM}
fresh() { rm -f build/ps1/gametest/render/racers.o build/ps1/gametest/render/racers_hot.o build/ps1/gametest/demo.o \
    build/ps1/gametest/game/objects.o "$ELF"; }
words() {
    python3 - "$ELF" "$RAM" <<'PY'
import struct, subprocess, sys
elf, ram = sys.argv[1:]
nm = subprocess.run(["mipsel-none-elf-nm", elf], capture_output=True, text=True).stdout
at = lambda n: next(int(l.split()[0], 16) for l in nm.splitlines() if l.endswith(" " + n)) & 0x1fffff
b = open(ram, "rb").read()
print(" ".join("%08x" % w for w in struct.unpack_from("<6I", b, at("g_srRacerAb")) + struct.unpack_from("<3I", b, at("g_srObjAb"))))
PY
}
bad=0; LOG_TMP=$(mktemp)
for log in "${LOGS[@]}"; do
    r=()
    for asm in 1 0; do
        fresh
        if ! env "$VAR=$asm" SR_PACED=2 tools/ps1/ps1_trace.sh "$log" --ds --keep --vsyncs 200000 --timeout 1500 >"$LOG_TMP" 2>&1; then
            echo "$log $VAR=$asm: trace FAILED"; tail -3 "$LOG_TMP"; bad=1
        fi
        r+=("$(words)")
        rm -rf build/ps1/gametest/ds
    done
    # the verdict skips word 0 (absolute links: the prim buffer's address differs between the builds' .bss)
    if [ "${r[0]#* }" = "${r[1]#* }" ]; then echo "$log IDENTICAL ${r[0]}"; else echo "$log DIFFERENT asm ${r[0]} c ${r[1]}"; bad=1; fi
done
rm -f "$LOG_TMP"
fresh
exit $bad
