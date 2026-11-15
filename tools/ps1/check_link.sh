#!/bin/bash
# P02: size of the shared game code for the PlayStation, and where it uses floating point.
# Compiles every file of source/sdl/src that the PS1 build keeps with mipsel-none-elf-gcc -Os (R3000,
# soft float) into build/sizecheck/*.o. A size measurement, not a program: nothing is linked, the
# standard headers are declaration stubs (tools/ps1/sizecheck/include), and per-object sizes include
# functions a link would drop.
# usage: tools/ps1/check_link.sh [--keep]          report on stdout; objects deleted unless --keep
here="$(cd "$(dirname "$0")" && pwd)"
cd "$here/../.." || exit 2
[ -d source/sdl/src ] || { echo "check_link.sh: not in the port repository" >&2; exit 2; }
keep=0; [ "${1:-}" = "--keep" ] && keep=1
rm -rf build/sizecheck
mkdir -p build/sizecheck
src=source/sdl/src
CC=mipsel-none-elf-gcc
CFLAGS="-c -Os -march=r3000 -mabi=32 -msoft-float -mno-abicalls -fno-pic -G0 -ffunction-sections -fdata-sections
 -ffreestanding -w -Itools/ps1/sizecheck/include -I$src -I$src/sound -I$src/input -I$src/platform
 -DSONICR_PS1_SIZECHECK"
# Desktop-only files: QR code, OpenGL and outline backends, SDL sound (network and platform are in
# directories that are not visited).
: > build/sizecheck/failed.txt
: > build/sizecheck/skipped.txt
for f in $src/*.c $src/sound/*.c $src/input/*.c; do
  b="$(basename "$f" .c)"
  case "$b" in
    qrcodegen|r_gl_backend|render_gl|r_soft_backend|sfx_sdl|music_sdl|music_rwops)
      echo "$b.c" >> build/sizecheck/skipped.txt; continue;;
  esac
  if ! $CC $CFLAGS "$f" -o "build/sizecheck/$b.o" 2> "build/sizecheck/$b.err"; then
    echo "$b.c: $(grep -m1 'error' "build/sizecheck/$b.err" | cut -c1-160)" >> build/sizecheck/failed.txt
  fi
done
python3 tools/ps1/sizecheck/report.py build/sizecheck
st=$?
[ $keep = 1 ] || rm -rf build/sizecheck
exit $st
