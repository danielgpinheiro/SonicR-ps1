# P00 report — repository, pins, data manifest, shims, emulator instance

Date: 2026-11-15. Brief: `PS1/docs/ports/sonic-r/execution/p00-repo-pins-and-data.md`.
Result: **done** — every line of the exit gate has evidence below. No game or PS1 code was written.

## Pins

See `docs/ps1/pins.md`. Upstream `jnmartin84/sonic-r` @ `f131026`; nugget `319571167d0c` (the brief expected
`8a116567`: nugget tracks upstream, the pin file holds the real value); `mipsel-none-elf-gcc` 16.2.0; host compiler
Apple clang 21.0.0 (`/usr/bin/clang`); SDL2 2.32.74, SDL2_mixer 2.8.2, miniupnpc 2.3.3; PCSX-Redux
0.1-12490-gd38183754.

## Commands that ran

```bash
git clone ../Dreamcast/sonic-r ports/SonicR-ps1        # origin -> local-dc, + upstream, branch ps1 @ f131026
gh repo create danielgpinheiro/SonicR-ps1 --private     # remote fork
tools/shim.sh && tools/shim.sh --check                  # workspace root
python3 -I tools/ps1/manifest.py write ../SonicR_Data
tools/ps1/check_data.sh ../SonicR_Data
brew install miniupnpc
make -C source/sdl -j8 CC=/usr/bin/clang                # compile only, never launched
python3 tools/check_docs.py; python3 tools/rewrite_refs.py --check   # workspace root
```

## Exit gate

| Line | Result | Evidence |
|---|---|---|
| Repo at the pin, on `ps1`, pushed private | PASS | `git log`: `ed20b8e`, `eff1d3d` on top of `f131026`; `gh repo view --json visibility` → `PRIVATE` |
| Data complete | PASS | `check: 666 expected, 0 missing, 0 different, 0 extra` (game 646 files / 86,140,655 bytes; music 20 files / 584,921,448 bytes) |
| Music present (blocker B1) | PASS | 20 `.son` tracks in `SOUND/MUSIC` = 55.3 min of CD audio; B1 closed in the plan |
| Shims and docs | PASS | `shim: 201 links OK`; `check_docs: OK (76 numbered documents, 52 indexes, shims intact)`; `rewrite_refs: 0 file(s) to rewrite` |
| Upstream desktop build compiles | PASS | 359 objects, 0 warnings, link OK, binary 7,961,160 bytes, 9 s wall at `-j8`; not launched |
| No game bytes in git | PASS | 527 tracked files, none from the data folder; the manifest holds paths, sizes and hashes only |
| Emulator ports free and claimed | PASS | GDB 3347 / web 8107, instance `emu/pcsx-redux-sonicr` (empty), recorded in both `AGENTS.md` |

RAM / VRAM / SPU / frame time: not applicable in this phase.

## Differences from the brief, and decisions

- **File count**: the plan measured 658 files / 87,965,713 bytes; the manifest has 646 / 86,140,655. The difference
  is exactly the excluded shells (`Docs` 9 files, `Setup.exe`, two `.DS_Store`). No game file is missing.
- **Music path**: the tracks are in `SOUND/MUSIC/`, the source reads `MUSIC/` at the data root. No file is moved;
  the converter (P04) and the oracle's data clone (P01) handle the path.
- **Host compiler**: Homebrew clang 23 (first on PATH) fails the upstream `-Werror` build on
  `-Wunused-but-set-global`. The build uses `CC=/usr/bin/clang`; no source change. Objects of the two compilers must
  not be mixed (ASan runtime mismatch at link).
- **Process** (user, 2026-11-15): a plan per phase in plan mode, then autonomous with commit + push per verified
  step; plan D15 updated.
- Private remote created now (plan Q1 answered).

## Cleanup

Deleted `source/sdl/build/` (18 MB of objects and the binary) and `build/p00-upstream-make.txt`. The emulator
instance was never used. Nothing was written into the data folder.

## Next step

P01 — host oracle: the desktop build made headless and deterministic, input logs, per-tick state trace. Its plan
is presented in plan mode first.
