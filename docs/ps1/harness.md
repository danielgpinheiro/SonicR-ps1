# Harness — building, running and measuring the PlayStation program

Everything here runs without a window, muted, and never takes focus: each script samples the frontmost
application before, during and after its run and fails (exit 5) if an emulator was ever in front. No script has a
GUI fallback. The scripts check for another session's emulator themselves (`pgrep -x PCSX-Redux`, `DuckStation`,
`duckstation-regtest`) and refuse when one is up; they kill only the PID they started.

## Build

```bash
make -C source/ps1                # release EXE: build/ps1/release/sonicr.ps-exe (+ .elf, .map)
make -C source/ps1 TEST=1         # test build:   build/ps1/test/   (VRAM readback buffer, g_srTestStop hook)
make -C source/ps1 PERF=1         # measurement:  build/ps1/perf/   (GPU tail wait, counters on screen)
make -C source/ps1 disc [TEST=1|PERF=1]   # + game.bin / game.cue beside the EXE
make -C source/ps1 dist           # the release disc, refused if the EXE has a test / perf symbol: build/ps1/dist/
make -C source/ps1 test           # tools/ps1/selftest.sh, then `twin`
make -C source/ps1 twin           # host only (5 s): tools/ps1/twin_suite.sh --build + tools/ps1/twin/mathcheck.sh 1
make -C source/ps1 clean [TEST=1|PERF=1]
```

- One directory per build kind, so objects of two kinds never mix. `build/ps1/<kind>/srbuild.h`
  (`tools/ps1/gen_build.sh`) carries the kind and the build stamp `SONICR <kind> <commit>[+]` (`+` = uncommitted
  changes under `source/ps1` or `tools/ps1`); every source includes it.
- `tools/ps1/mkdisc.sh <kind>` masters the disc: `SYSTEM.CNF` (boots `SONICR.EXE`; no `PSX.EXE`), `SONICR.EXE`,
  `VERSION.TXT`, `TEST.BIN` (64 KiB, its CRC-32 baked into the EXE through `test_crc.h`), `PAD.BIN` (4 MiB, for
  the long-seek test). It refuses an EXE whose stamp is not the one of `srbuild.h`. Fixed dates: the image is
  reproducible (two clean builds, same SHA-256). No licence data is written; a disc for a console gets it the way
  the other ports' licensed discs do (P17).
- The linker warnings "uses -msoft-float … uses -mhard-float" are expected: psyqo's library is built without the
  flag and contains no floating-point code.

## Host twin (P06)

The game's logic as the console compiles it (`SONICR_PS1`), on the oracle's null platform: `make -C source/sdl
PS1SIM=1` → `build/twin/sonicr_twin` (`SAN=1`: `build/twin-san`). It needs the course packs in `build/ps1data`
(`srconv.py all`). Report: `docs/ps1/p06-report.md`.

```bash
tools/ps1/twin_suite.sh [--build] [--only NAME] [--keep]   # every input log + attract: trace, sound log and menu log (P11) = oracle
TWIN_BIN=build/twin-san/sonicr_twin tools/ps1/twin_suite.sh # the same on the sanitizer twin
tools/ps1/twin/mathcheck.sh [MILLIONS]                     # source/ps1/sr_imath.c vs the oracle's expressions
tools/ps1/check_link.sh --twin [--keep]                    # MIPS sizes; fails on float outside twin/float_allow.txt
python3 -I tools/ps1/twin/meminv.py [--md|--small]         # arrays, sizes, readers (after check_link --keep)
tools/ps1/twin/peaks.sh                                    # pool peaks over every log
```

- The oracle's traces are cached in `build/twin/ref/<12 hex of the oracle's SHA-1>` (kept; delete the old hash
  directory after a rebuild, once its traces compared equal with `diff -rq`). The run output is deleted.
- Exit codes of a twin run: 3 a pool overflowed its PS1 capacity (`SR_POOL_CHECK`), 4 an integer-maths call
  differed from the oracle's expression (`twin/imath_twin.c`).

## The game on the console (P07)

`make -C source/ps1 GAME=1` builds the shared game code (the twin's file set with the `SR_NODRAW` data set, plan D27)
on its fiber: `build/ps1/game/`. `GAME=1 TEST=1` adds the oracle layer (its run file, input script, trace and sound
log, unchanged) and the test mode: `build/ps1/gametest/`. Neither carries the P05 world bench. Report:
`docs/ps1/p07-report.md`; memory: `docs/ps1/memory-map.md`.

```bash
make -C source/ps1 GAME=1 [TEST=1] && tools/ps1/mkdisc.sh game      # the game disc (course packs + data dirs)
tools/ps1/ps1_trace.sh NAME [--ring ROW] [--prof] [--bios PATH] [--keep]   # one input log on the console vs the oracle
python3 -I tools/ps1/memmap.py [build/ps1/<kind>/sonicr.map] [--md]   # the image by origin, heap left at 2 MiB
python3 tools/ps1/trace.py ck TRACE SOUND                           # the check numbers the console computes
```

- The game disc mirrors the install's data directories (`tools/ps1/game_disc.py`; `tools/ps1/game_files.txt`
  lists the files the NODRAW twin opens, all checked present) and the course packs at the root. The music tracks
  are not on it: `MUSIC.SZ` gives their sizes and the CD device serves them as zeros (CD audio is P10).
- `ps1_trace.sh` writes the run to the disc's `SRTEST` directory (`RUN.TXT` = the oracle's run file, `INPUT.TXT`,
  `ARGS.TXT`, optional `RING.TXT` / `PROF.TXT`), masters the gametest disc, runs it headless and reads from the RAM
  dump: a CRC-32 of the trace every 8 rows, of the sound log and (P11) the menu log every 256 frames, the row count, the done word
  (`source/ps1/game/testmode.c`). They are compared with `trace.py ck` of the oracle's cached trace. On a
  mismatch it names the first 8-row block; `--ring ROW` keeps 8 full rows from there and prints the fields that
  differ. Ticks run back to back (not paced by the vertical blank): a full race takes 2–4 minutes.
- It also prints the logic's cost (scanlines spent in the game's fiber per race tick: median, 95th, worst; 525
  lines = one 30 Hz tick) and the memory marks (heap peak, both stacks' free bytes).
- `--prof` arms the PC sampler (`source/ps1/game/pc_sampler.cpp`, root counter 0, randomised period) and prints
  the functions with the most samples. It found the title screen's soft-double logo and the stack scan in P07.
  `--prof-scene` samples the scene's side of race frames, and `--prof-fiber` samples the fiber outside race ticks
  (loads and menus, P11).
- The run's vertical blanks default to three a game frame plus 3,000. Since P11 every race reads its course again
  after the menus, so `menu_roundtrip`'s ten trips need about 26,000. "The run did not end" with the drive still
  reading in `duckstation.log` means the budget ran out (`--vsyncs N`), not a hang.
- Never rebuild `build/ps1/gametest` (nor edit `ps1_trace.sh`) while a run uses it: the disc and the ELF whose
  symbols are read must be the same build, and bash reads a running script as it goes.

## The look (P09)

What the console draws is set against a textured picture of the game's own frame. Report: `docs/ps1/p09-report.md`;
each effect's treatment and numbers: `docs/ps1/look.md`.

```bash
make -C source/sdl ORACLE=1 REFPIC=1 -j8 CC=/usr/bin/clang     # build/oracle-pic/sonicr_oracle: dump= frames textured
tools/ps1/ps1_shots.sh --ref NAME[@W-T] ROW[,ROW...] [OUTDIR]   # console frame (right) beside the reference (left)
tools/ps1/ps1_shots.sh --ref NAME fFRAME[,fFRAME...] [OUTDIR]   # P11: menu frames, by the oracle's presented frame (menu.log's numbers)
SR_LANG=0..4 tools/ps1/ps1_shots.sh ...   # P11 WP6: the console's language from boot (SRTEST/LANG.TXT; ps1_trace.sh too)
tools/ps1/logkeys.sh NAME[@W-T]                                 # the keys a log runs with (header keys + condition)
SR_LOOK="far flat imp water" tools/ps1/ps1_perf.sh NAME[@W-T]   # paced costs; water = reflection rows (8, 6 ...)
python3 -I tools/ps1/srconv/srconv.py check                     # includes the mask-bit (STP) rule since P09 WP5
```

- **REFPIC** (`source/sdl/oracle/refpic.c`) rasterises only the frames listed in `dump=`, with the GL backend's
  texture environments, blends and depth test; its traces are the oracle's (`tools/ps1/oracle_gate.sh` with it). It
  departs from the game in one place found so far: the lightning flash (look.md §2).
- **Conditions.** `NAME@W-T` forces weather W (0 clear, 1 rain, 2 snow) and time of day T (0 sunrise, 1 day, 2 sunset,
  3 night) where the game chose them, before the course loads; the oracle and gametest read the same run file, so
  `ps1_trace.sh`, `ps1_shots.sh`, `ps1_perf.sh` and `twin_suite.sh --only` take the name as it is. A log's
  `# keys:` header carries its own (the rain and snow logs: `weather=1` / `weather=2`).
- **Shots.** `--ref` takes the frame number of each row from the cached oracle trace (`build/twin/ref/<oracle hash>`)
  and runs the REFPIC build to that frame. Rows the console holds during a load have no picture ("no dump with its
  tag"). The attract demos are two-player split screen in the reference; the console draws viewport 0 until P15.
- **Test counters** (gametest, read from the RAM dump with `--keep`): `g_srEnvCost` (the demo "R": frames, lines
  summed, worst), `g_srAttachTotals` (the racers' balls, items, shields, ribbon segments over the run, and the last
  trace row of each), `g_srWaterRows` (the reflection's rows, set by `SR_LOOK`'s fourth field).

## Run

| Script | What it does | Example |
|---|---|---|
| `tools/ps1/headless.sh` | The runner. Stock PCSX-Redux `-cli -testmode -interpreter -2mb`, OpenBIOS, a portable instance per run inside the run directory, pads from a script, pokes and watches of globals through the linker map, screenshots, VRAM readback (test build), RAM dump, counter CSV. `--help` lists the options | `tools/ps1/headless.sh --kind test --frames 600 --capture 590 --dump 0,0,320,240 --perf` |
| `tools/ps1/run.sh` | Boot check with a verdict: boot words, five boot tests, 30 Hz, stack guard. Deletes its run on a pass. With the packs on the disc the scene is the P05 world bench, whose frames still run over in PCSX-Redux: slow frames are then a `WARN` line, not a failure, until P05 WP9 | `tools/ps1/run.sh --kind release` · retail BIOS: `tools/ps1/run.sh --bios ../../data/bios/SCPH101.BIN --frames 1500` |
| `tools/ps1/selftest.sh` | `make test`: `run.sh --kind test`, then scripted pad input read back and the stop screen | `make -C source/ps1 test` |
| `tools/ps1/shot.sh` | One picture of the display | `tools/ps1/shot.sh /path/out.png --kind release --at 590` |
| `tools/ps1/perf.sh` | Measurement build, counter block per vertical blank → CSV, median / 95th / worst | `tools/ps1/perf.sh --frames 900` |
| `tools/ps1/ds_boot.sh` | Second opinion: retail SCPH-101 BIOS (full intro) in the windowless DuckStation regression-test host `emu/duckstation-gh3-headless/duckstation-regtest`; reads the boot words and counters from its RAM export | `tools/ps1/ds_boot.sh --kind release`; `DS_SETTINGS="-setting CPU/RecompilerICache=true"` adds host settings (here: the instruction-cache model, off by default); `DS_CAPTURE=PATH.wav` records the console's audio output (P10; scratch only, delete after) |
| `tools/ps1/cdacheck.py` | P10: the drive's CD audio plays (source/ps1/audio/cdda.cpp's log) against the oracle's music events — the tracks in order, no read that cut music the game still wanted, the play start times | after `ps1_trace.sh NAME --ds --keep`: `python3 -I tools/ps1/cdacheck.py build/ps1/gametest/ds/game/ram.bin build/ps1/gametest/sonicr.elf build/twin/ref/<hash>/NAME.sound` |
| `MUSIC=full\|short\|none` (`mkdisc.sh`, `ps1_trace.sh`) | P10: the game kinds' CD audio tracks 2–21 (`tools/ps1/cdda_toc.py`): `full` links the install's tracks (the `game` kind's default, 585 MB), `short` their first 10 s (gametest's default, cached in `build/ps1/music-short`), `none` no tracks; `CDDA.TOC` (exact starts and lengths) is written by a second mastering pass | `MUSIC=none tools/ps1/ps1_trace.sh race_course1 --ds` (a run without music, for load-time comparisons) |
| `tools/ps1/isofiles.py` | the files of a disc image with their sectors: a logged LBA to its file | `python3 -I tools/ps1/isofiles.py build/ps1/gametest/game.bin 4379` |
| `tools/ps1/filetable.py` | P11 WP7: the game kinds' file table `FILES.TBL` (hash, LBA, size per file, 16 KiB), written by `mkdisc.sh` from the mastered image and mastered again (it fails if an LBA moved); the boot reads it instead of walking the ISO directories (about 10 s of seeks on DuckStation) | `python3 -I tools/ps1/filetable.py write build/ps1/game/game.bin /tmp/t.tbl` |
| `tools/ps1/sndcheck.py` | P10: the effects in an audio capture of a gametest run — key-ons per slot = the sound log's, none in silence, and the expected track (every key-on's sample decoded from `SFX.BNK` at its vertical blank) correlated with the capture: peak within 20 ms, at least 0.85 | `DS_CAPTURE=$SCRATCH/c.wav tools/ps1/ps1_trace.sh race_course1 --ds --keep`, then `python3 -I tools/ps1/sndcheck.py $SCRATCH/c.wav build/ps1/gametest/ds/game/ram.bin build/ps1/gametest/sonicr.elf build/twin/ref/<hash>/race_course1.sound`; delete the capture and `build/ps1/gametest/ds` after |
| `tools/ps1/gdb_run.sh` | A GDB batch script on the port's own instance (`emu/pcsx-redux-sonicr`, GDB 3347, `-cli`), through `tools/gdbw`; empties the instance afterwards | `tools/ps1/gdb_run.sh tests/ps1/gdb/boot_words.gdb` |
| `tools/ps1/world_poses.sh` | P05 bench: every pose of `tests/ps1/poses/course1.csv` in one run (pose i poked at blank 721 + 60 i), the world counters per pose → `poses.csv`; fails on a dropped object. `--shots`: a picture per pose (game pixels: never commit, delete after viewing) | `tools/ps1/world_poses.sh --shots` |
| `tools/ps1/world_sweep.sh` | P05 lap sweep: lap 1 of course 1 along the oracle's camera (`CAM1.BIN`, `python3 -I tools/ps1/campath.py`), one pose per frame on the PERF build; per-frame CPU lines, GPU tail and the world's sections from `g_srLap` / `g_srLapSec` in the end-of-run RAM dump → `lap.csv` (per frame: CPU lines, GPU tail and, since P05c, the sections: faces, clip, objects, grid + backdrop, grid tests / corners / tiles) + median / 95th / worst. `--emu redux` (default, pokes) or `--emu ds` (the windowless DuckStation host on SCPH-101, the timing of record: a disc with a start-at-boot copy of the path, rebuilt to the ordinary one after; the switches ride in that copy's header: word 3 bit 0 start, byte 1 `--exp`, byte 2 `--far`, byte 3 `--fade`, byte 10 `--flat`, byte 11 `--lod`, byte 9 `--imp`). Also prints the lap's primitive-buffer peak and the lap means of the PERF counters (faces per loop, lines per loop, clip-path cycles). The lap's frame 0 carries the course bind | `tools/ps1/world_sweep.sh --emu ds [--far 50] [--flat 40] [--lod 30] [--imp 40] [--exp N]` |
| `tools/ps1/srconv/impostor.py` | P05d: `report` = per course and switch share, the whole decorations past their switch along the camera path and what one 4-bit page of impostor views covers (host only); `pairs` = mesh against impostor at the first lap frame past each switch, a picture (game pixels: scratch only, delete after). `srconv all` builds the impostors of every course with a `build/ps1data/CAMn.BIN` | `python3 -I tools/ps1/srconv/impostor.py report 1 3 [--y 40] [--nv 8]`, `... pairs 1 --png $SCRATCH` |
| `tools/ps1/occl/occl.py` | P05c host estimate (no emulator, no pictures): the converted course pack drawn into a depth buffer along a camera path (`CAMn.BIN`, `campath.py --course N --out build/occl/CAMn.BIN`): the share of in-view faces in objects wholly hidden, a per-cell PVS's share (`--pvs S`: 360° visibility per cell of S units), decoration faces past 30–60 % of far and those in whole decorations (impostor candidates). Writes `build/occl/` (delete after) | `python3 -I tools/ps1/occl/occl.py --course 1 [--step 2] [--pvs 512] [--cam FILE]` |
| `tools/ps1/world_ab.sh` | P05b: the assembly face loops against the C reference loops (`WORLD_ASM=0`) on the 20 poses, test builds with the water ripple frozen: counters and pictures (the stamp box excepted) must be identical; pictures in a scratch directory, deleted at the end; exit 0 = identical. Run after any change to `hot.S` or the C loops | `tools/ps1/world_ab.sh [SCRATCH_DIR]` |
| `tools/ps1/rawshot.py` | Raw captures → PNG, with non-black and colour counts (called by `headless.sh`) | |
| `tools/ps1/gpu_time.py` | Prices an ordering table from a RAM dump with psx-spx's measured GPU timings (copied from the NFSU1 port; **not run yet**: first used in P05, when a frame is worth pricing) | |

Exit codes of `headless.sh`: 0 ran its vertical blanks, 2 emulator / build problem or a busy emulator, 3 watchdog,
4 usage, 5 focus taken.

## What the program reports

Only the boot coroutine can write to the TTY (`printf` from `frame()` is lost under psyqo), so the evidence is in
RAM words the runner reads through `sonicr.map`:

| Symbol | Meaning |
|---|---|
| `g_srBootDone` | 1 when every boot test has reported |
| `g_srPass`, `g_srFail` | one bit per test of `sr::Test` (`source/ps1/demo.hh`): arena, CD CRC, CD long seek, stack, cube drawn, pack load (P04-A; set only when the disc carries the packs, `build/ps1/<kind>/packs.txt`). All pass = `0x1f` / `0`, or `0x3f` with the packs |
| `g_srLoad` | 3 rows × 7 words (`source/ps1/pack.hh`): status (1 = OK), bytes, read / check / upload vertical blanks, VRAM readback CRC (test build), course-arena high-water mark — of `TEX1N`, `SKY1DC`, `CRS1`; the boot also prints them as `SONICR load:` lines |
| `g_srCrc` | CRC-32 of `TEST.BIN` as read from the disc |
| `g_srFrame` | frames drawn |
| `g_srPad` | pad 1: bit 31 connected, bit n = `psyqo::AdvancedPad::Button` n pressed (Select 0, Start 3, Up 4, Right 5, Down 6, Left 7, L2 8, R2 9, L1 10, R1 11, Triangle 12, Circle 13, Cross 14, Square 15) |
| `g_srPerf[13]` | the counter block, `source/ps1/platform/perf.hh`: frames, vertical blanks a frame, slow frames, build lines (and most), GPU tail lines (and most; PERF build), primitives, chain words, stack bytes never written, guard broken, heap bytes, IRQ kicks |
| `g_srArena[3][4]` | per arena (resident, course, screen): bytes, used, most used, refused allocations |
| `g_srStopMessage` | non-zero after `sr::stop()` (red screen with the message; also on the TTY) |
| `g_srTestStop` | test build: poke 1 to take the stop path |
| `g_srPose` | P05 bench: the pose of `course1.csv` drawn (default 0) |
| `g_srWorld[28]` | the world renderer's counts of the last frame, `source/ps1/render/world.hh` `WorldWord`: objects, drawn, faces, flat, back, far, near, big, dropped, buffer words (and most), pose, split, clip-path primitives, clip drops, clip cells, rotating decorations, ground-grid blocks, tiles, tiles on the clip path and their clip cells, backdrop horizon (+ 0x8000), panorama scroll, backdrop primitives, faded faces, rows under the fade band, fade variant drawn, faces drawn by the lean loops |
| `g_srWorldTint` | test build: 1 draws the clip path's primitives red (which faces took it), 2 sends every face through the clip path (a crack that goes away is a fast / clip path mismatch) |
| `g_srPose = 65535` | lap mode: plays `CAM1.BIN` one pose per frame (`kPoseLap`); `g_srLap[1200]`, `g_srLapCount`, PERF `g_srLapSec[1200][2]` |
| `g_srExp` | PERF build, WP9 experiment: 1 skips the face loops; in the strip loop 3 stops each face after the far test, 4 after the back-face test, 5 after the screen test; 6 skips the decoration faces, 7 the track faces (where the face time goes) |
| `g_srFlatPct` | test and PERF builds: reserve step 1 of the ladder, faces wholly past this % of the far distance drawn flat-textured (0 = off) |
| `g_srWorldFade` | test and PERF builds: the distance fade variant (WP8): 0 the default (2), 1 cull at the fog end only, 2 + vertex colours towards the horizon tone, 3 + the semi-transparent band (`world_poses.sh --poke g_srWorldFade=3@700`) |

## Reading the numbers

- A "line" is one horizontal-blank period of root counter 1 (63.56 µs, 2,152 CPU cycles; 263 a field, 526 a
  30 Hz frame).
- **Emulator lines are not console lines.** PCSX-Redux's interpreter charges a flat cost per instruction and
  models neither GTE, multiply / divide nor RAM latency, and its GPU finishes a chain almost at once (the GPU tail
  of the demo is 0–1 lines). CPU costs are converted and GPU chains priced with the workspace's figures
  (`PS1/docs/3d/00-hardware/budgets.md`) from P05 on; DuckStation is the second opinion, the console the last.
- The first frame after the boot's CD reads is counted as slow (the blocking read holds the frame loop); `run.sh`
  judges only the second half of a run.

## Rules for run output

`build/ps1/<kind>/hl/`, `ds/`, `run.txt`, `perf.csv` and pictures are per-run output: read them, put the numbers
in the phase report, delete them with explicit paths (in zsh a glob that matches nothing aborts the whole
command). `build/ps1/dist/` and the three build directories' images stay. The instance folder
`emu/pcsx-redux-sonicr` is emptied by `gdb_run.sh`; `headless.sh` never touches it.

## P12b additions

- `ps1_trace.sh` prints two more lines when the symbols exist (test kinds):
  - `racer packs`: the racers' block reads (`g_srRacerReads`, game/racers.c). In all, and in the menus: reads, KiB,
    vertical blanks, the longest. Character select reads its roster once, at the first move.
  - `load icon`: the loading icon's frames (`g_srLoadIcon`, ui/loading.cpp). How many were shown on black and on frozen
    frames, out of the load frames past 250 ms, and how many of those were redrawn menu frames (no icon).
- Pictures of loads: `DS_DUMPINTERVAL=6 tools/ps1/ds_boot.sh --kind gametest --no-build --fastboot --keep --frames N`
  after a `ps1_trace.sh NAME --ds --keep` run dumps a frame every 6 vertical blanks. The dump is the 320 × 224 the
  DuckStation host shows: screen rows 8–231. Delete `build/ps1/gametest/ds` after.
- `tools/ps1/sfxspec.py`: where an effect's high end goes (see `docs/ps1/sfx-banks.md`, P12b).

## P12e additions (the debug overlay)

- Kinds `gamedbg` and `gametestdbg` (`make -C source/ps1 GAME=1 [TEST=1] DEBUG_OVERLAY=1`): the game and gametest
  kinds with the debug overlay (`docs/ps1/debug-overlay.md`). `mkdisc.sh`, `headless.sh` and `ds_boot.sh` take them;
  `ps1_trace.sh` and `ps1_shots.sh` run on `gametestdbg` with `SR_TRACE_KIND=gametestdbg` (their files go to
  `build/ps1/gametestdbg/`).
- The overlay's `[PERF]` line goes to the BIOS TTY once a second: `ds_boot.sh --keep` keeps it in
  `build/ps1/<kind>/ds/run.log` (DuckStation's TTY logging is on). Delete `build/ps1/<kind>/ds` after.

## P13 additions (roster and modes)

- `ps1_trace.sh` fails a run, besides the trace, sound log and menu log, on:
  - `g_srMenuFrameMiss`: character select asked a menu racer pack (`CHMn.PAK`) for a frame it does not hold;
  - `g_srHudMiss`: a HUD piece with no page or no ICON01 atlas region (`game/hud.c`);
  - a dropped balloon face (`g_srBalloon[3]`: `SR_LIT_QUADS` or the primitive buffer). The `balloons:` line gives
    balloons drawn, faces, the most faces in a frame, ground shadows;
  - the save block: the console's `g_saveBlock` at the end of the run against the oracle's `save.bin`
    (`build/twin/ref/<hash>/<log>.save`), with the first int that differs.
- `tools/ps1/record_race.sh`: `UNLOCKED=1`, `CHAR=K`, `TA=1`, `SUB=0..3` (Time Attack normal / reverse / balloon /
  tag), `REVERSE=1`, `RACER=R`, `DELAY=D`; the autopilot keys after OUT (`docs/ps1/oracle-fields.md`).
- `tools/ps1/route.py`: searches, with the oracle, for a detour from the AI racers' lines that collects given objects
  (candidate line points at the object's height, jump patterns `tjump=300`, `tjump=150`, none). It found 2 of Resort
  Island's 5 tokens and none of the Chaos Emeralds; `gp_tokens` uses the `warp=` test aid instead (plan D50).
- `tools/ps1/menu_script.py ta --sub S`: Time Attack normal / reverse / balloon / tag.
- The Options' Game page is item 5 of the main options list (five Downs from Times): the difficulty is its first item.

## P16 additions (2026-12-09)

```bash
tools/ps1/all_logs.sh --quick                  # race_course1 menu_tour menu_roundtrip basic_pause vs_course1 menu_tour+S5 (~1 min)
tools/ps1/all_logs.sh --full                   # every log, attract, the CD fault runs and the proof run (~45 min)
tools/ps1/all_logs.sh --redux menu_tour        # on PCSX-Redux (~20 min a log)
tools/ps1/all_logs.sh race_course2 menu_tour+L3 --out $SCRATCH/s.txt   # names; NAME+KN = SR_CD_TEST "K N"
```
- One line per entry: `PASS|FAIL|NOTRUN NAME SECONDSs VERDICT`, the run's `CD reads:` line under it, then a total.
  Exit 0 all PASS, 1 a FAIL, 3 only NOT RUN left.
- `NAME+KN` injects a CD fault into every Nth read run (`SR_CD_TEST`, `source/ps1/game/testmode.c` →
  `platform/cdread.cpp`, test kinds only):
  - `S` = a sector read as a skip (the re-seek);
  - `L` = a data ready served ~3 sector periods late (DuckStation then skips like a console);
  - `D` = an acknowledge swallowed (the abort and retry);
  - `l` = `L` with the header check off, the read before WP-HW1. It must FAIL, and its line then says PASS.
- `ps1_trace.sh` prints `CD reads:` (`g_srCdStat`, `platform/cdstat.h`) and fails a run with skips, re-seeks,
  failures, aborts, pack re-reads or CD audio waits when no fault was injected.
- The windowless DuckStation host is shared with the GH3 port: `all_logs.sh` retries a refused run every 30 s for
  `SR_HOST_WAIT` seconds (1800), then reports NOTRUN.
- The workspace suite runs these from a shadow copy (`PS1/tests/drivers/sonicr.py`, `tests/run.py --port sonicr`).
  `ds_boot.sh`, `headless.sh`, `card_bios.sh`, `full_sweep.sh` and `gdb_run.sh` find the workspace (`WS`) from the
  repo or, one level further up, from `work/shadow/sonicr`.
