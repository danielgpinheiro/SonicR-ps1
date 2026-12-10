# AGENTS.md — Sonic R → PlayStation port

Entry point for any agent working in `PS1/ports/SonicR-ps1`. Read this, then the plan and the brief of the phase
you are executing. Don't design or debug from memory.

## What this is

A port of **Sonic R** (Traveller's Tales / Sega, PC release of 1998) to an **unmodified PlayStation** (2 MiB RAM,
1 MiB VRAM, 512 KiB SPU RAM) on psyqo, at 320×240 and **30 fps locked** (the game's own 30 Hz step, no frame
skip). This repository is the decompilation `jnmartin84/sonic-r` (pinned `f131026`) with the PS1 work on branch
`ps1`.

- Plan of record: `PS1/docs/ports/sonic-r/77-sonic-r-ps1-port-plan.md` (decisions D1–D16, budgets, gates, risks).
- Phase briefs P00–P17: `PS1/docs/ports/sonic-r/execution/README.md`.
- Phase reports: `docs/ps1/pNN-report.md` here. Pins: `docs/ps1/pins.md`.
- Skill: `sonicr-ps1-port` (workspace `.claude/skills/`).

What is reused and what is not (plan D4): the game's logic, rules, AI, camera and screen flow are the
decompilation's C in `source/sdl/src`, changed as little as possible behind `SONICR_PS1`. The renderer, the memory
model, audio, file I/O and saves are PS1-native. The race is not drawn through the `R_*` immediate-mode API.

## Layout

| Path | What |
|---|---|
| `source/sdl/src/` | shared game code (upstream); desktop SDL build = the reference |
| `source/dc/` | upstream's Dreamcast backend: prior art for a console port, not built here |
| `source/ps1/` | the PlayStation program: `Makefile` + `build.mk` (one build directory per kind under `build/ps1/`), `main.cpp` (boot, load test), `demo.cpp` (P03 scene), `pack.*` (pack reader), `gen/srpack.h` (generated), `platform/` (stack, IRQ guard, pad, arenas, counters, ordering-table clear, VRAM readback) |
| `source/sdl/oracle/` | the host oracle's own files (headless platform, mixer stand-in, traces, autopilot); only built with `ORACLE=1` |
| `tools/ps1/` | host tools: manifest, data check, oracle wrapper / gate / trace reader / race recorder, the converter `srconv/`, the harness |
| `tools/gdbw`, `tools/gdbrelay.py` | GDB wrapper for PCSX-Redux (gdb 18 cannot attach directly); used by `tools/ps1/gdb_run.sh` |
| `source/ps1/render/` | the world renderer (P05): `renderer.md` |
| `docs/ps1/` | pins, phase reports, `asset-format.md` (the packs), `renderer.md`, harness, oracle fields |
| `tests/ps1/` | input logs, pose lists, synthetic fixtures |
| `build/` | ignored: objects, converted data, discs, run output |

Remotes: `fork` = the GitHub repository `danielgpinheiro/SonicR-ps1`, **public since 2026-12-10** (user) (push here, branch `ps1`), `upstream` = `jnmartin84/sonic-r`
(merge only between phases, then rerun the trace suite), `local-dc` = the clone this was made from.

## Process (user, 2026-11-15)

Each phase starts with a plan presented in plan mode. After approval the phase runs autonomously: one work package
at a time, each verified with evidence, then **committed and pushed** (prefixes `feature:` `fix:` `chore:`
`housekeeping:`; no AI attribution anywhere). Choices made on the way are logged in the plan (§4) and the phase
report. Stop only for hard choices: gates G1 (after P02) and G2 (after P05), publication, anything destructive, a
blocker the plan did not foresee.

## Rule for effects (user, 2026-11-15, plan D17)

Draw distance is the first thing to give (target: the game's level 2, about 60 % of the PC distance). An effect
of the original game — water reflection, lighting tables, weather, shadows, fade — is **never removed** to save
time or memory: it is simplified (fewer rows or steps, lower resolution, a cheaper primitive) and compared with
the oracle. Removing one needs the user's OK. Details: `docs/ps1/p02-feasibility.md` §8, §10.

## PS1 program rules (P03)

- `printf` from `frame()` is lost under psyqo: report through RAM words (`g_sr*`), read by the runner from the map.
- A frame is two vertical blanks: `frame()` waits for the second one before returning (psyqo flips at once).
- psyqo's `OrderingTable::clear()` is wrong at this pin: `srOtClear` (`source/ps1/platform/ot.hh`).
- Memory: main stack in `.bss` (`platform/stack.*`, guard + low-water mark), three arenas (P11 WP4: the course arena
  is a fixed region below the RAM top, `source/ps1/front.ld`, where the front end's overlay `UI/FRONT.OVL` runs between
  races; resident code enters it only through `source/ps1/ui/overlay.c`'s stubs), the others as `.bss` pools
  (`platform/arena.*`; sizes are placeholders until P06), psyqo's heap is what is left between `.bss` and the course arena. An
  allocation that must not fail uses `allocOrStop` → `sr::stop()` (red screen, message, TTY).
- Test-only code is in files compiled only with `TEST=1` or behind `#if SR_TEST` / `SR_PERF`; `make dist`
  refuses an EXE with their symbols.
- A header generated after the first build must exist (with a default) before it, or the `.dep` files never
  name it (`test_crc.h`, found by `run.sh` in P03).
- Packs (P04-A): read whole into an arena and used in place after `sr::packCheck` (`source/ps1/pack.hh`). VRAM
  uploads happen only in the frame loop (`sr::packService` at the start of `frame()`, after the previous chain):
  psyqo allows one GPU DMA at a time.
- **Never block in a coroutine resumed by `co_await gpu().delay()`**: psyqo erases an expired timer only after its
  callback returns, so a blocking call there (`readSectorsBlocking`, `uploadToVRAM`, anything that pumps callbacks)
  resumes the coroutine a second time while it runs. Wait for the frame loop with an awaiter resumed through
  `psyqo::Kernel::queueCallback` (`sr::packUpload`).
- VRAM row 0, slot 10 (960,0) 64×256 is the system slot (font at (960,0), boot texture at (960,64)): course packs
  never use it (`tools/ps1/srconv/tex.py` `SYSTEM_RECT`, checked by `srconv.py vram`).

## Shared-code rules (P06)

- The shared logic has **no floating point** under `SONICR_PS1`: angles and square roots go through
  `source/ps1/sr_imath.h` (`sr_atan2Steps` with the site's spelling, `SR_ISQRT_D` / `SR_ISQRT_F`), exact against the
  oracle (`docs/ps1/float-sites.md`). A new float site must be converted the same way, or be drawing only (compiled
  out under `SONICR_PS1`), or go on `tools/ps1/twin/float_allow.txt` with its reason; `check_link.sh --twin` enforces it.
- Stores are sized by the `SR_*` capacities of `sonicr_types.h` with `SR_POOL_CHECK`; memory: `docs/ps1/memory-model.md`.
- Every change to shared code: `make -C source/ps1 twin` must pass (exact; `tools/ps1/trace_tol.txt` stays empty).
- The oracle is never changed by PS1 work; after a rebuild its cached traces (`build/twin/ref`) must stay identical.
  Console-only code in the oracle layer goes under `SONICR_PS1_CONSOLE` (gametest links it, the oracle never does).

## Console game rules (P07)

- The game runs on a fiber (`source/ps1/fiber.*`): `platform_frame()` yields, file reads wait in
  `sr_consoleFileWait` while the scene pumps callbacks. Nothing on the fiber calls a psyqo wait.
- Files come from the CD device (`game/cdfile.cpp`); the console has 8 FILEs: a file the game never closes must be
  closed behind `SONICR_PS1` (the course loads did: `track_load.c`).
- Inside `frame()`, `gpu().getFrameCount()` is latched (psyqo `gpu.hh`): a wait on vertical blanks uses
  `getLiveFrameCount()`. With the latched one the fiber loops never ended a frame, so until P08 WP6 a load (and
  gametest's whole run) stayed inside one `frame()` and trace runs did not draw.
- The fiber's VRAM copies go to the scene (`sr_consoleVramUpload` → `gameVramService`, `game/game_glue.cpp`): a psyqo
  wait on the fiber pumps the scene's callbacks from the game's stack (it hung the attract run at a course load).
- Every log must pass `tools/ps1/ps1_trace.sh` (all 12 with `--ds` in about a minute; `basic_pause` since P08) after shared-code or console
  changes, besides `make -C source/ps1 twin`. Never rebuild gametest or edit `ps1_trace.sh` while it runs.

## Data rules

- The user's game data is reached through the workspace shim `../SonicR_Data` (→ `PS1/data/sonic-r`, the 1998 PC
  install; music in `SOUND/MUSIC/track2..21.son`). `tools/ps1/check_data.sh ../SonicR_Data` verifies it against
  `tools/ps1/pc_manifest.txt` (hashes only); tools that read game data call it first.
- **Never commit** game data, converted packs, disc images, BIOS images, or pictures and audio of game content.
  `.gitignore` enforces it; run `git status --ignored` after adding a new kind of output.
- No tool writes into the data folder. The reference game runs on a copy-on-write clone of it.
- Golden rule: **no runtime asset decoding** on the PS1. Everything is converted on the host by `srconv`; only SPU
  ADPCM and CD audio are decoded by hardware.
- Upstream's licence: free to build and modify, **selling is not permitted**. This repository and anything built
  from it are never sold. The repository is public since 2026-12-10 (user): every push is visible, so a commit must
  never carry game data, converted packs, disc images or pictures/audio of game content. Disc images are never
  published (users build their own, D70).

## Emulator rules

- Every emulator run goes through the scripts of `docs/ps1/harness.md` (`tools/ps1/headless.sh`, `run.sh`,
  `perf.sh`, `shot.sh`, `ds_boot.sh`, `gdb_run.sh`): stock PCSX-Redux in `-cli` mode (`-2mb`, OpenBIOS), a
  portable instance per run; the port's fixed instance `../pcsx-redux-sonicr` (→ `PS1/emu/pcsx-redux-sonicr`,
  **GDB 3347**) is for GDB sessions only. Headless, muted, never
  taking focus (each script samples the frontmost application and fails if an emulator was in front); `pgrep` first, never a second instance of a binary another session runs; background run with a
  watchdog of about 60 s; kill only your own PID; launch through `#!/bin/bash` scripts (the agent shell is zsh).
- Retail-BIOS check: `tools/ps1/run.sh --bios ../../data/bios/SCPH101.BIN` (PCSX-Redux) and `tools/ps1/ds_boot.sh`
  (the windowless DuckStation regression-test host; never the DuckStation application).
- The desktop build is never launched with a window: the reference is the oracle (`docs/ps1/oracle-fields.md`),
  always through `tools/ps1/oracle.sh`; delete `build/oracle/runs/*` when the results are read.
- After the runs: delete the dumps and captures you made and empty the instance folder (keep the folder).

## Build and check commands (kept current by each phase)

```bash
tools/ps1/check_data.sh ../SonicR_Data     # the user's data matches the manifest
make -C source/sdl -j8 CC=/usr/bin/clang    # upstream desktop build (sdl2, sdl2_mixer, miniupnpc); never launch it
make -C source/sdl ORACLE=1 -j8 CC=/usr/bin/clang          # host oracle: build/oracle/sonicr_oracle (SAN=1: sanitizers)
tools/ps1/oracle.sh --tag t -- input=tests/ps1/inputs/race_course1.txt trace=t.bin stop_at_finish=1 frames=30000
tools/ps1/oracle_gate.sh                   # every input log twice + attract demos: traces must be identical (44 s)
tools/ps1/trace.py summary|print|diff|path build/oracle/runs/t/t.bin
python3 -I tools/ps1/census.py table|detail  # static course census (P02)
tools/ps1/census_sweep.sh                  # draw census of the five races at 100/75/60/50 % far -> build/census (1 min)
python3 tools/ps1/census_cost.py           # the sweep priced with the workspace's CPU / GPU figures (INFERRED)
python3 -I tools/ps1/texcensus.py report   # texture cells used, 4-bit / 8-bit; json OUT for vramplan.py --check
tools/ps1/check_link.sh                    # MIPS size of the shared code and its soft-float call sites
python3 -I tools/ps1/grdcheck.py           # racer lighting tables: size and error of smaller storage forms
python3 -I tools/ps1/srconv/srconv.py all [--twice]  # the converter, whole game: camera paths, courses, chars, sound, ui -> build/ps1data (about 1 min)
python3 -I tools/ps1/srconv/srconv.py check   # every pack against the source: logic data byte for byte, texels, limits
python3 -I tools/ps1/srconv/srconv.py vram --map   # VRAM plan of every course and variant, overlap check
python3 -I tools/ps1/srconv/srconv.py preview 1 --pose 0 --png $SCRATCH/p.png  # host picture of the packs (game pixels: scratch only)
python3 -I tools/ps1/srconv/srconv.py header  # regenerate source/ps1/gen/srpack.h after a format change (+ `doc` for asset-format.md)
make -C source/ps1 [TEST=1|PERF=1] [disc]  # the PS1 program and its disc: build/ps1/<release|test|perf>/   (the disc carries Resort Island's packs when build/ps1data exists)
make -C source/ps1 dist                    # the release image, checked: build/ps1/dist/game.bin + .cue
make -C source/ps1 test                    # headless: boot tests, pad, stop path (tools/ps1/selftest.sh), then `twin`
make -C source/ps1 twin                    # host only (5 s): twin suite + integer-maths check
make -C source/sdl PS1SIM=1 -j8 CC=/usr/bin/clang   # P06 host twin: build/twin/sonicr_twin (SAN=1: build/twin-san)
tools/ps1/twin_suite.sh [--build] [--only NAME]     # twin = oracle on every input log (trace + sound log); TWIN_BIN= for SAN
tools/ps1/twin/mathcheck.sh [MILLIONS]     # source/ps1/sr_imath.c (integer atan2 / sqrt / binary32) vs the oracle's expressions
tools/ps1/check_link.sh --twin [--keep]    # MIPS sizes of the shared set; fails on soft float outside tools/ps1/twin/float_allow.txt
python3 -I tools/ps1/twin/meminv.py [--md|--small]   # arrays, MIPS sizes, readers, class (after check_link --twin --keep)
tools/ps1/twin/peaks.sh                    # pool peaks over every log (SR_TWIN_PEAKS=1)
tools/ps1/run.sh --kind release            # boot check with a verdict (add --bios ../../data/bios/SCPH101.BIN)
tools/ps1/perf.sh                          # measurement build: counters per frame -> build/ps1/perf/perf.csv
tools/ps1/ds_boot.sh                       # retail BIOS in the windowless DuckStation host
tools/ps1/world_poses.sh [--shots]         # P05 world bench: the 20 poses of course 1, counters per pose (pictures: scratch only)
python3 -I tools/ps1/campath.py            # the oracle's camera over lap 1 -> build/ps1data/CAM1.BIN (goes on the disc)
tools/ps1/world_sweep.sh --emu ds [--far 50] [--flat 40] [--lod 40] [--imp 40]   # P05 lap sweep, timing of record (DuckStation host): CPU / GPU per frame, median / 95th / worst
tools/ps1/world_ab.sh                      # P05b: assembly face loops vs the C reference (WORLD_ASM=0): counters and pictures identical
python3 -I tools/ps1/occl/occl.py --course 1 [--pvs 512]   # P05c host estimate: hidden faces, PVS share, far decoration faces (build/occl: delete after)
python3 -I tools/ps1/srconv/impostor.py report 1 3   # P05d: far whole decorations an impostor page covers (host); `pairs 1 --png $SCRATCH` = mesh vs impostor pictures
python3 -I tools/ps1/srconv/lod.py 1        # P05c: faces a vertex-clustering LOD keeps per grid size (the decorations are already coarse)
tools/ps1/gdb_run.sh tests/ps1/gdb/boot_words.gdb   # a GDB batch script, no window
make -C source/ps1 GAME=1 [TEST=1]         # P07: the game on its fiber (NODRAW data set D27): build/ps1/game, gametest
make -C source/ps1 GAME=1 [TEST=1] DEBUG_OVERLAY=1   # P12e (D46): + Mania's debug overlay (FPS / RAM / VRAM / SPU top right, L2 + R2 hides it, a [PERF] TTY line a second): build/ps1/gamedbg, gametestdbg; dist refuses it; licensed discs for the user are gamedbg (docs/ps1/debug-overlay.md)
SR_TRACE_KIND=gametestdbg tools/ps1/ps1_trace.sh NAME --ds   # P12e: an input log on the overlay's build (ps1_shots.sh takes it too)
tools/ps1/all_logs.sh --quick|--full [--redux] [--out F] [NAME|NAME+KN ...]   # P16: logs with one summary line each (+KN = SR_CD_TEST "K N"; +l3 must FAIL); waits for the shared DuckStation host
SR_CD_TEST="S 5" tools/ps1/ps1_trace.sh menu_tour --ds   # WP-HW1 (D69): a CD fault every 5th read run (S skip, L late, D silent; l = check off: must fail)
tests/run.py --port sonicr [--tier full] --no-host   # (from PS1/) the workspace suite's Sonic R tests (tests/drivers/sonicr.py)
SR_DATA=DIR [NUGGET=DIR MKPSXISO=BIN PSXAVENC=BIN SR_LICENSE=FILE] tools/ps1/build_disc.sh [--debug-overlay] [--music none]   # P17 (D70): the user's one-command disc -> build/ps1/disc/SonicR.bin + .cue (guide docs/ps1/build.md); reproducible wherever it is cloned
tools/ps1/ps1_trace.sh NAME [--ds] [--prof|--prof-scene|--prof-fiber] [--ring ROW]   # an input log on the console = the oracle's trace + sound log (DuckStation: seconds); --prof-scene samples the drawing side, --prof-fiber the fiber outside race ticks (loads, menus)
tools/ps1/ps1_shots.sh NAME ROW[,ROW...] [OUTDIR]   # P08: console race frames beside srconv preview at the same camera (pictures: scratch only, delete after)
[SR_LOOK="far flat imp"] tools/ps1/ps1_perf.sh NAME   # P08 WP7: paced run, per race frame logic / world / racers / objects / HUD / GPU lines -> build/ps1/perf_NAME.csv (delete after)
make -C source/sdl ORACLE=1 REFPIC=1 -j8 CC=/usr/bin/clang   # P09: the oracle with textured reference pictures (build/oracle-pic; traces = the oracle's)
tools/ps1/ps1_shots.sh --ref NAME[@W-T] ROW[,ROW...] [OUTDIR]   # P09: console frame beside the game's own frame (REFPIC); @W-T = weather 0-2, time 0-3
tools/ps1/ps1_shots.sh --ref menu_tour f300,f4200 [OUTDIR]   # P11: menu frames by the oracle's frame number (trace rows are race ticks only)
SR_LANG=1 tools/ps1/ps1_shots.sh --ref menu_tour f850 [OUTDIR]   # P11 WP6: the console in language 0-4 (ENG FRE GER ITA SPA) from boot; the reference stays English
[SR_LOOK="far flat imp water"] tools/ps1/ps1_perf.sh NAME[@W-T]   # P09: any log at any condition; water = reflection rows (docs/ps1/harness.md "The look")
tools/ps1/ds_boot.sh --kind game --frames 24000 --keep   # P08: the game kind through SCPH-101; idle, the attract demos race (read g_srDrawFrames; delete build/ps1/game/ds)
python3 -I tools/ps1/memmap.py [build/ps1/game/sonicr.map]  # the console image by origin, heap left at 2 MiB (docs/ps1/memory-map.md)
python3 -I tools/ps1/sndcensus.py build/twin/ref/<hash>   # P10: slots, clip sizes, effects at once, music events (docs/ps1/sfx-banks.md)
python3 -I tools/ps1/srconv/srconv.py sound [--twice] [--preview-dir $SCRATCH/l]   # P10: SFX.BNK + RPL1-6.BNK -> build/ps1data, gen/srsound.h
DS_CAPTURE=$SCRATCH/c.wav tools/ps1/ps1_trace.sh race_course1 --ds --keep   # P10: the console's audio (then sndcheck.py; scratch only)
python3 -I tools/ps1/sndcheck.py CAP.wav build/ps1/gametest/ds/game/ram.bin build/ps1/gametest/sonicr.elf REF.sound   # P10: effects (+ clip, music) where the game started them
python3 -I tools/ps1/cdacheck.py build/ps1/gametest/ds/game/ram.bin build/ps1/gametest/sonicr.elf REF.sound   # P10: CD audio tracks = the game's, no read cut the music
MUSIC=full|short|none tools/ps1/mkdisc.sh game|gametest   # P10: CD audio tracks 2-21 + CDDA.TOC (game: full, gametest: short 10 s)
python3 -I tools/ps1/filetable.py write IMAGE OUT   # P11 WP7: the disc's file table FILES.TBL (mkdisc.sh writes it for the game kinds; the boot reads it, no directory walk)
python3 tools/ps1/menu_script.py tour|roundtrip N   # P11: the menu logs tests/ps1/inputs/menu_tour.txt, menu_roundtrip.txt (docs/ps1/screens.md)
python3 -I tools/ps1/ovlgraph.py [build/ps1/game] [--edges] [--check] [--ld OUT]   # P11: the front end's size and every resident -> front reference; --ld writes the overlay's sections (the build runs it); --check on an overlay build: jumps into .front only from the stubs (the build runs it)
python3 tools/ps1/loadicon.py [--check]  # P12b WP3: the loading icon's frames -> source/ps1/gen/srloadicon.h (committed; fan art, data/media)
python3 tools/ps1/sfxspec.py [--only A.WAV,B.WAV] [--emph]   # P12b WP4: each effect's bands per stage (ADPCM, the SPU's interpolation, pre-emphasis) against the PC's file
[UNLOCKED=1] [CHAR=K] [SUB=0-3] [REVERSE=1] tools/ps1/record_race.sh 1 OUT.txt [targets=I,J] [jump=P:a-b] [balloons=1] [chase=1]   # P13: a log with the autopilot modes (docs/ps1/oracle-fields.md)
python3 tools/ps1/route.py --course N --targets I,J --idle IDLE.bin --menu MENU.txt --out PREFIX.txt   # P13: a detour from the AI lines that collects objects (oracle runs)
tools/ps1/oracle.sh -- ... warp=T:OBJ[,T:@R]   # P13 WP2 (plan D50): test aid, player 0 on an object for two steps / in racer R's place (gp_tokens only)
tools/ps1/card_roundtrip.sh [P14_EMU=redux]     # P14: menu_ta A/B on a private card (the ghost round trip) + the save slot's write/read-back; --ds unless P14_EMU=redux
tools/ps1/card_cases.sh                    # P14: NO_SAVE (raw, full), RAM_GHOSTS, drop-oldest, damaged slot, interrupted write (disposable cards); the DS host is the GH3 port's too, so retry while it runs
tools/ps1/card_pull_test.sh                    # P14: slot-1 ejection at a sector write: an error reaches the game, the old generation stays whole
tools/ps1/card_bios.sh CARD OUTDIR             # P14: the SCPH-101 card screen with a card (the four entries, then each title)
python3 tools/ps1/srcard.py format|raw|fill|list|check|extract IMAGE [NAME OUT [INDEX]]   # P14: card images; check decodes every Sonic R file (LZFX included)
CARD1=card.mcd CARD2=card.mcd tools/ps1/ps1_trace.sh NAME [--ds]   # P14: a run with a card in slot 1 / slot 2 (SR_CARD_MODE=N asserts the probe's mode)
SR_CARD_TEST=W|R|C|D|F tools/ps1/ps1_trace.sh gp_tokens|basic_idle   # P14 gametest hooks: slot 0 write/read-back, damaged slot, drop-oldest, a write failing after 4 sectors (a card-state run whose save block legitimately differs takes SR_SAVE_CARD=1)
tools/ps1/ps1_shots.sh --ref NAME fFRAME[,fFRAME...] [OUTDIR]   # P15: a menu/attract picture by the game's frame (menus have no trace row), the oracle's own frame beside it; [SR_LANG=0..4]
SR_SWEEP_TIMES=0 tools/ps1/full_sweep.sh [COURSE...]   # P16: every course x weather x time of day, a lap paced on DuckStation (the timing of record), one table in build/ps1/sweep/TABLE.md; waits for the shared DuckStation (SR_SWEEP_WAIT)
```

P13 (`docs/ps1/modes.md`): every log run also compares the save block (`g_saveBlock`) with the oracle's `save.bin`, and
fails on a HUD miss, a missing menu-pack frame or a dropped balloon face. Character select reads the menu racer packs
`CHMn.PAK` (format 14).

P16 (`docs/ps1/p16-report.md`, method `docs/ps1/performance.md`): in progress (status 2026-12-09).
- **Speed:** round 7 (`tools/ps1/full_sweep.sh`, port `0ad601f`): every course × weather median at or under 526 lines,
  the 95th over on 11 of 15 rows. Frameskip On by default in the game kinds (D64). The speed work on the 95th is
  paused by the user until later.
- **CD:** the port's own read (`platform/cdread.cpp`) drops the stock PCSX-Redux app's stray Complete (SR-001/002)
  and, since WP-HW1 (D69, SR-005), checks every sector's header (924h-byte sectors, a re-seek after a skip), bounds
  every CD wait (abort and retry, then a stop screen with the counters) and reads packs / FRONT.OVL again on a failed
  check. Counters: `platform/cdstat.h` (overlay line `CD S E G`, stop screen, `ps1_trace.sh`'s `CD reads:` line,
  which fails a run with CD trouble and no injected fault). Fault hooks (test kinds): `SR_CD_TEST="S|L|D|l N"`.
- **Regression:** `tools/ps1/all_logs.sh` runs sets of logs; the workspace suite runs this port
  (`tests/run.py --port sonicr [--tier full] --no-host`, `PS1/tests/drivers/sonicr.py`) in `work/shadow/sonicr`.
  The scripts find the workspace from the repo or from that shadow (`WS`).
- **Console:** the whole checklist (items 1–12) PASS on a tester's SCPH-7001, CD-R and PSIO (user, 2026-12-10; the
  PSIO needs a `.cu2` sheet for CD audio).

P17 (plan D70, report `docs/ps1/p17-report.md`, user 2026-12-10): no ISO-builder repository and no prebuilt binary. Owners
of the PC game build the disc themselves with `tools/ps1/build_disc.sh`, guide `docs/ps1/build.md`. Every workspace path
has an override (`NUGGET`, `SR_DATA`, `MKPSXISO`, `PSXAVENC`), with the old default kept. The image does not depend on
where it is built: `-ffile-prefix-map` and dated disc directories make a clean clone give the same SHA-256.
**Keep it so:**
- a new tool path gets an override plus a `build_disc.sh` prerequisite line;
- a new `<dir>` on the disc gets `date="$DATE"`.

P15 / P15b (`docs/ps1/split-screen.md`, reports `docs/ps1/p15-report.md`, `docs/ps1/p15b-report.md`): P15 cut the
two-player split screen (D58: two views at the Dreamcast's 0.7 far cost ~950/1,130 lines of 526); P15b re-opened it
(D65–D68): vertical and horizontal split screen through GP0 E3h/E4h/E5h around the untouched GTE and assembly loops,
port 2 polling and the VS lobby's disconnected-pad notice (`ui/card.cpp`: the bar appended after the glyphs and the
prim count advanced — a stale count overwrote the chain and hung the GPU, SR-003), a forced 2P frameskip (D66), the
per-course 2P look `kSplitLook` (D68) and zero extra OT / primitive RAM (D67). Single player is unchanged by it.

P14 (`docs/ps1/save-format.md`, report `docs/ps1/p14-report.md`): the Dreamcast's save files live on a PS1 card through
`source/ps1/save/` (the game's paths go through a stdio device; the mode headers, two generations per file, the
Dreamcast's bundle contents and LZFX stay). Two rules earned by the bugs: psyqo's callback sector path has no deadline
after the first ACK, so `sectors.cpp` serves one watchdog-protected blocking sector per scene frame (a pulled card
returns an error instead of holding SIO0); and the game's boot reads run after `InitDirectSound` gave the course arena
back, so `openCard` loads FRONT.OVL for a read when no course pack owns the arena — without it `LoadAllGhostTimes` saw
no ghost and the first race against one diverged at tick 1,216. Card images are run output: delete them after the report.
