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
| `source/ps1/` | the PlayStation program (from P03) |
| `source/sdl/oracle/` | the host oracle's own files (headless platform, mixer stand-in, traces, autopilot); only built with `ORACLE=1` |
| `tools/ps1/` | host tools: manifest, data check, oracle wrapper / gate / trace reader / race recorder; later the converter and harness |
| `tools/gdbw`, `tools/gdbrelay.py` | GDB wrapper for PCSX-Redux (gdb 18 cannot attach directly) |
| `docs/ps1/` | pins, phase reports, format and memory documents |
| `tests/ps1/` | input logs, pose lists, synthetic fixtures |
| `build/` | ignored: objects, converted data, discs, run output |

Remotes: `fork` = the private GitHub repository (push here, branch `ps1`), `upstream` = `jnmartin84/sonic-r`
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
  from it are private; nothing is published without the user's OK.

## Emulator rules

- Stock PCSX-Redux (`/Applications/PCSX-Redux.app/Contents/MacOS/PCSX-Redux`, `-2mb`) on this port's own portable
  instance `../pcsx-redux-sonicr` (→ `PS1/emu/pcsx-redux-sonicr`), **GDB 3347, web 8107**. Headless, muted, never
  taking focus; `pgrep` first, never a second instance of a binary another session runs; background run with a
  watchdog of about 60 s; kill only your own PID; launch through `#!/bin/bash` scripts (the agent shell is zsh).
- DuckStation with `data/bios/SCPH101.BIN` as the retail-BIOS check, only when no other session runs it.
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
```
