# tools/ps1 — host tools of the PS1 port

| Tool | Purpose |
|---|---|
| `manifest.py` | writes `pc_manifest.txt` (path, size, SHA-256) from the user's game data |
| `check_data.sh` | verifies a data folder against `pc_manifest.txt` |

Later phases add the oracle wrapper, the trace tool, the census, the converter `srconv` and the emulator harness.
No tool writes into the game data folder.
