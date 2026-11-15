# P03 report — psyqo skeleton, disc, harness

Date: 2026-11-15. Brief: `PS1/docs/ports/sonic-r/execution/p03-psyqo-skeleton-and-harness.md`.
Result: **done.** The first PlayStation program of the port boots from its disc in PCSX-Redux (OpenBIOS and
SCPH-101) and in DuckStation (SCPH-101, full BIOS intro), runs its demo at 30 Hz, and is built, run, captured,
measured and debugged by scripts that never show a window. No game code yet.

## Pins

As `docs/ps1/pins.md` (nugget moved to `400f25b0c` since P00; the windowless DuckStation host is new). Commits on
`ps1`: `871faf2` (program, disc, harness) and the commit that carries this report.

## What exists

- `source/ps1/`: `Makefile` + `build.mk` (psyqo through the shim `ports/nugget`, one build directory per kind:
  release, `TEST=1`, `PERF=1`), `main.cpp` (application, boot coroutine, `sr::stop`), `demo.cpp` (the scene),
  `platform/` — main stack in `.bss` with guard words and low-water mark, lost-IRQ guard, pad 1 reader, three
  arenas as `.bss` pools with high-water marks, the frame-counter block, the ordering-table clear, the VRAM
  readback (test build only).
- The demo: a rotating cube of six Gouraud-shaded 4-bit textured quads (raw GP0 3Ch words — the world renderer's
  primitive) through the GTE (`RTPT`, `NCLIP`, `RTPS`, `AVSZ4`) into a 1,024-bucket ordering table; five status
  cells; build stamp and pad word as text; a frame every two vertical blanks.
- `tools/ps1/`: `mkdisc.sh`, `gen_build.sh`, `gen_version.py`, `headless.sh`, `run.sh`, `selftest.sh`, `shot.sh`,
  `perf.sh`, `ds_boot.sh`, `gdb_run.sh`, `rawshot.py`, `gpu_time.py`; `tests/ps1/gdb/boot_words.gdb`.
  How to use each: `docs/ps1/harness.md`.

Sizes (release): `.text` 44,724, `.data` 12,620, `.bss` 733,468 (of it the arena pools 688,128 and the stack
16,384); EXE 57,344 bytes; image 5,016,816 bytes (4 MiB of it `PAD.BIN`).

## Commands that ran (on the committed tree `871faf2`)

```bash
make -C source/ps1 dist            # twice, with `make clean` and the iso folder removed in between
tools/ps1/run.sh --kind release --no-build
tools/ps1/run.sh --kind release --no-build --bios ../../data/bios/SCPH101.BIN --frames 1500
make -C source/ps1 test
tools/ps1/perf.sh --frames 900
tools/ps1/ds_boot.sh --kind release --no-build
tools/ps1/gdb_run.sh tests/ps1/gdb/boot_words.gdb --no-build
tools/ps1/oracle_gate.sh           # nothing under source/sdl changed
```

## Exit gate

| Check | Result | Evidence |
|---|---|---|
| Boots in PCSX-Redux (OpenBIOS) | **PASS** | `run.sh`: boot words done, pass `1f` fail `00`, 87 frames in 600 vertical blanks. Picture looked at: five green cells, the cube with its checker texture and per-vertex colours, stamp and pad text |
| Boots through SCPH-101, no `-exe` | **PASS** | PCSX-Redux with `--bios SCPH101.BIN`: PASS, 537 frames in 1,500 vertical blanks. DuckStation regression-test host, "Using BIOS: SCPH-101 (v4.5 05-25-00 A)", fast boot off: PASS, 398 frames in 1,800, TTY shows `BOOT = cdrom:\SONICR.EXE;1` and the boot lines; picture looked at: same content |
| Reproducible image | **PASS** | two clean builds: SHA-256 `4fd45637ecd18f67…13e5` both times |
| Counters plausible | **PASS** with a note | 230 frames: every frame 2 vertical blanks; build 6 / 6 / 6 emulator lines (median / 95th / worst); 8–9 primitives (clear, five cells, 2–3 visible cube faces). GPU tail 1 line in the measurement build (0 would also be "the emulator's GPU is instant": see the note) |
| CD read | **PASS** | CRC-32 of `TEST.BIN` `84bb105d` = the host's, in both emulators; long seek to LBA 2,132 and back OK |
| Stack and arenas | **PASS** | 15,372 of 16,384 stack bytes never written, guard intact, `$sp` inside the `.bss` array (GDB: `800cfc98` in `800cbcd0..800cfcd0`); arenas report bytes, most used and one refused allocation (the test's own); heap 256 bytes |
| Pad | **PASS** | scripted CROSS+START then UP read back as `80004008`, `80000010` |
| Stop path | **PASS** | `g_srTestStop` poked: message set, TTY line, frames stop, red screen with the two text lines (looked at) |
| `make test` | **PASS** | `run.sh: PASS`, `selftest.sh: pad and stop path PASS` |
| Release carries no test code | **PASS** | no `g_srTest*`, `g_srPerfBuild`, `vramBuf` symbol in the release ELF (the test ELF has 3); `make dist` checks it. `platform/vramread.cpp` is not compiled outside `TEST=1` |
| GDB from a script, no window | **PASS** | `gdb_run.sh`: breakpoint on the 41st frame, boot words and counters printed |
| No focus | **PASS** | every run's focus log: the emulator frontmost in 0 samples (PCSX-Redux `-cli`, DuckStation host, GDB run) |
| Oracle untouched | **PASS** | `oracle_gate.sh`: 11 of 11 SAME |
| Cleanup | **PASS** | run directories, pictures, CSVs deleted; `emu/pcsx-redux-sonicr` empty; `build/ps1` holds the three build directories and `dist/` (43 MB) |

## Differences from the brief and the approved plan

1. **Font**: psyqo's built-in system font (`Font<8>::uploadSystemFont`), not a font drawn for this port. It is not
   game data and costs nothing to keep; an own font comes with the HUD (P09) if the look needs it.
2. **CD lost-answer recovery** (`PS1/docs/ports/rsdk-common/40-cd-lost-answer-recovery.md`): it repairs the XA and
   stream actions' waits, which do not exist yet. P03 has the lost-IRQ guard and bounded retries of the reset and
   the ISO9660 parse; the recovery itself lands with the drivers that need it (P04 loader, P10 music).
3. **`shot.sh`** uses the emulator's own screenshot through Lua, not the web server; the fixed instance has no web
   server at all (port 8107 is unused).
4. **DuckStation**: the windowless regression-test host found on disk (built for the GH3 port) instead of the
   application's batch mode, which opens a window. Its runs are too short for a "during" focus sample (2 samples).
5. **GPU price**: `gpu_time.py` (the workspace's newer tool, with psx-spx's measured timings) is copied instead of
   `gpu_cost.py`, and is not run yet — a cube is not worth pricing; P05 wires it to the world's ordering table.
6. **Release inertness** is checked by symbols and by not compiling the test-only file, not by comparing hashes
   with the test sources removed (the build stamp marks a changed tree, so the hashes could not be equal).

## Found on the way

- A header generated after the first compile is invisible to `make` (`__has_include` leaves no dependency): the
  release EXE kept a zero CRC and failed its own CD test. `gen_build.sh` now creates `test_crc.h` with a default
  and `mkdisc.sh` removes `main.o` when the value changes. `run.sh` caught it.
- psyqo flips as soon as a vertical blank has passed since the last flip, so "return after the first vertical
  blank" gives a tearing 60 Hz flip, not 30 Hz: `frame()` waits until two have passed.
- The stack's low-water scan (3,800 words) cost 27 emulator lines when it ran every frame: every 32nd frame now,
  and after the build time is taken.
- DuckStation's default display crops rows at the top and bottom that PCSX-Redux shows (the status cells and the
  last text line are cut): the HUD needs a safe area (P09).
- The disc has no licence data. Both emulators boot it with the retail BIOS; a console needs the licensed variant
  the other ports make (P17).

## Not done here (by plan)

Audio tracks on the disc (P10), any game file (P04), the fiber for the screen loops (P07), arena sizes from the
measured working set (P06: the pools are placeholders of 64 / 512 / 96 KiB).

## Next

P04 (converter `srconv`: course packs, textures, characters) — its plan is presented in plan mode first.
