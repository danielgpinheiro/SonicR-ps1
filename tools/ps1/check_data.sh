#!/bin/bash
# Verify the user's Sonic R data against tools/ps1/pc_manifest.txt (hashes only).
# usage: tools/ps1/check_data.sh [data-dir]      default: ../SonicR_Data (workspace shim)
# exit: 0 same, 1 missing/different files, 2 data folder absent
here="$(cd "$(dirname "$0")" && pwd)"
data="${1:-$here/../../../SonicR_Data}"
exec python3 -I "$here/manifest.py" check "$data" "$here/pc_manifest.txt"
