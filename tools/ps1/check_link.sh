#!/bin/bash
# P02: size of the shared game code for the PlayStation, and where it uses floating point.
# Compiles every file of source/sdl/src that the PS1 build keeps with mipsel-none-elf-gcc -Os (R3000,
# soft float) into build/sizecheck/*.o. A size measurement, not a program: nothing is linked, the
# standard headers are declaration stubs (tools/ps1/sizecheck/include), and per-object sizes include
# functions a link would drop.
# usage: tools/ps1/check_link.sh [--twin] [--keep]   report on stdout; objects deleted unless --keep
#   --twin (P06): the host twin's file set (make -C source/sdl PS1SIM=1 twin-files) with -DSONICR_PS1, the shared
#   code the console links; objects in build/sizecheck_twin (tools/ps1/twin/meminv.py reads them with --keep).
#   It fails when a function outside tools/ps1/twin/float_allow.txt calls soft float (tools/ps1/twin/floatcheck.py).
here="$(cd "$(dirname "$0")" && pwd)"
cd "$here/../.." || exit 2
[ -d source/sdl/src ] || { echo "check_link.sh: not in the port repository" >&2; exit 2; }
keep=0; twin=0
for a in "$@"; do
  case "$a" in --keep) keep=1;; --twin) twin=1;; *) echo "check_link.sh: unknown option $a" >&2; exit 4;; esac
done
out=build/sizecheck; [ $twin = 1 ] && out=build/sizecheck_twin
rm -rf $out
mkdir -p $out
src=source/sdl/src
CC=mipsel-none-elf-gcc
CFLAGS="-c -Os -march=r3000 -mabi=32 -msoft-float -mno-abicalls -fno-pic -G0 -ffunction-sections -fdata-sections
 -ffreestanding -w -Itools/ps1/sizecheck/include -I$src -I$src/sound -I$src/input -I$src/platform
 -DSONICR_PS1_SIZECHECK"
if [ $twin = 1 ]; then
  CFLAGS="$CFLAGS -DSONICR_PS1 -Isource/ps1"
  files=$(make -s -C source/sdl PS1SIM=1 twin-files | tr ' ' '\n' | sed 's|^|source/sdl/|')
else
  files=$(ls $src/*.c $src/sound/*.c $src/input/*.c)
fi
# Desktop-only files: QR code, OpenGL and outline backends, SDL sound (network and platform are in
# directories that are not visited).
: > $out/failed.txt
: > $out/skipped.txt
for f in $files; do
  b="$(basename "$f" .c)"
  [ $twin = 1 ] || case "$b" in
    qrcodegen|r_gl_backend|render_gl|r_soft_backend|sfx_sdl|music_sdl|music_rwops)
      echo "$b.c" >> $out/skipped.txt; continue;;
  esac
  if ! $CC $CFLAGS "$f" -o "$out/$b.o" 2> "$out/$b.err"; then
    echo "$b.c: $(grep -m1 'error' "$out/$b.err" | cut -c1-160)" >> $out/failed.txt
  fi
done
python3 tools/ps1/sizecheck/report.py $out
st=$?
# P06 WP5: in the twin's file set, soft float only in the functions of tools/ps1/twin/float_allow.txt
if [ $twin = 1 ]; then
  python3 -I tools/ps1/twin/floatcheck.py $out tools/ps1/twin/float_allow.txt || st=1
fi
[ $keep = 1 ] || rm -rf $out
exit $st
