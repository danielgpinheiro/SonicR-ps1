#!/bin/bash
# One picture of the display: tools/ps1/shot.sh OUT.png [--kind K] [--at VSYNC] [headless.sh options...]
# Boots the disc headless, saves the display area at the given vertical blank (default 590) and deletes the run.
set -uo pipefail
cd "$(dirname "$0")/../.."
PNG=${1:?usage: shot.sh OUT.png [--kind K] [--at VSYNC] [options]}; shift
KIND=release; AT=590; ARGS=()
while [ $# -gt 0 ]; do
    case "$1" in
    --kind) KIND=${2:?}; shift 2 ;;
    --at) AT=${2:?}; shift 2 ;;
    *) ARGS+=("$1"); shift ;;
    esac
done
OUT=build/ps1/$KIND/hl/shot
[ -d "$OUT" ] && rm -r "$OUT"
tools/ps1/headless.sh --kind "$KIND" --frames $((AT + 5)) --capture "$AT" --out "$OUT" ${ARGS[@]+"${ARGS[@]}"} | tail -4
ST=${PIPESTATUS[0]}
[ -f "$OUT/shot$AT.png" ] && cp "$OUT/shot$AT.png" "$PNG" && echo "shot.sh: $PNG"
rm -r "$OUT"
exit $ST
