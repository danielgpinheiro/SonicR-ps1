# P01 report — host oracle

Date: 2026-11-15. Brief: `PS1/docs/ports/sonic-r/execution/p01-host-oracle.md`.
Result: **done** — every line of the exit gate has evidence below. Formats: `docs/ps1/oracle-fields.md`.

## Pins

As `docs/ps1/pins.md` (upstream `f131026`, Apple clang 21.0.0). Commits of this phase on `ps1`: `e783ded` (build
flavour, platform, mixer stand-in, wrapper), `234a6c6` (traces, `trace.py`), `d3c3338` (input scripts, menu script,
autopilot recorder, race logs, gate), and the commit that carries this report.

## Commands that ran

```bash
make -C source/sdl ORACLE=1 -j8 CC=/usr/bin/clang          # build/oracle/sonicr_oracle
make -C source/sdl ORACLE=1 SAN=1 -j8 CC=/usr/bin/clang    # build/oracle-san/sonicr_oracle
tools/ps1/oracle.sh --tag boot -- frames=300 dump=100,299
for c in 1 2 3 4 5; do tools/ps1/record_race.sh $c; done
tools/ps1/oracle_gate.sh            # 44 s
tools/ps1/oracle_gate.sh --san      # 85 s
make -C source/sdl release -j8 CC=/usr/bin/clang           # here and in a worktree of the P00 commit
```

## Exit gate

| Line | Result | Evidence |
|---|---|---|
| No window, no sound, no focus | PASS | `otool -L`: only `libSystem` and `libminiupnpc` (no SDL, no OpenGL, no mixer); `lsappinfo list` counts 89 applications before and after a run, none named sonicr |
| Repeatable | PASS | `oracle_gate.sh`: the 5 race logs, the 5 basic scripts and the attract sequence each run twice → equal trace SHA-1 (table below) |
| The game's demos play | PASS | idle from boot, 16,000 frames: 5 demo races, tracks 1–5 in order, 1,094 / 1,924 / 1,514 / 1,433 / 1,907 ticks; racers complete laps and collect rings (e.g. Island: racer 2 one lap, 12 rings). Factory is a two-player demo (`num_humans` 2) |
| Normal build unchanged | PASS | `make release` (no sanitizers) at the P00 commit and now: `__text`, `__const`, `__cstring`, `__data`, `__stubs` hash to the same `69a41798…e5bd`. The default (sanitizer) build's code is the same too, but UBSan stores source line numbers, which moved in `main.c` |
| Sanitizers clean | PASS | `SAN=1`: one full race per course and the attract sequence: 0 `runtime error`, 0 AddressSanitizer reports, exit 0; and its trace hashes equal the plain build's (two compilers' worth of code generation, same state) |
| Trace tool | PASS | `trace.py diff` of two equal traces: `equal: 4107 rows, 0 differences`; with `seed=5`: `first difference: row 0 (tick 0), field rng: 3790511080 != 5` |
| Formats documented | PASS | `docs/ps1/oracle-fields.md` |

| Log | Ticks | Laps (player 1) | Trace SHA-1 (both runs, plain and sanitizer builds) |
|---|---|---|---|
| `race_course1` | 3,356 | 3 (1st) | `ea4332456e1cc9709846fcd588fc45c002cfbdee` |
| `race_course2` | 5,010 | 3 (1st) | `b843639444a6c89ac65b4867d0d6731ba14acdc3` |
| `race_course3` | 4,852 | 3 (3rd) | `402c10772d35b5df52a83a15dca1f2323a560346` |
| `race_course4` | 3,436 | 3 (1st) | `74fd6788408ec137665de4d7b8279c8ef8fc057c` |
| `race_course5` | 5,361 | 3 (2nd) | `9987b4126b424761f4f3585d72a0598415797e0b` |
| `basic_idle` / `accel` / `accel_left` / `accel_right` / `jump` | 948 | — | `a960eeb6…` / `e6a89ccf…` / `74e657f2…` / `82e98b11…` / `4716dfbd…` |
| attract (5 demos) | 7,872 | — | `5bf2102c5094571aea6fce633f79ffc93fd7a023` |

Speed: about 3,500 frames per second (a full race in 1–2 s). RAM / VRAM / SPU: not applicable.

## Decisions taken (also in the plan §11)

1. **No SDL at all** instead of SDL's dummy drivers: a 110-line platform file. The upstream sound files are compiled
   unchanged against stand-in SDL headers, so their state logic (which track is "logically" playing) is upstream's.
2. **Clock**: virtual, advanced only by the frame wait — no change to `WaitForFrameCap` or to the ~190 clock reads.
   The race clock therefore advances 33 ms per frame (990 ms per 30 frames), as on a PC that never drops a frame.
3. **Input enters as keyboard state** through the game's key map (the default PC configuration), not as a pad.
   The two gamepad-only ability bits cannot be sent; nothing in the logs needs them.
4. **No "direct start" by setting globals** (the approved plan had it): the character and course screens do more
   than set a few variables (they assign the computer racers), so jumping past them would not be the game's own
   start. Instead `menu_script.py` drives the real menus from boot (0.2 s of run time) and `oracle.log` confirms the
   race that started. Only weather and time of day, which the game chooses itself (cycle / random), have an override
   hook.
5. **Full-race logs by autopilot**: the computer racers are not driven by pad words, so their AI could not be
   redirected. A small pursuit autopilot in the oracle follows one lap of a computer racer's line and its pad words
   are recorded; the replay without the autopilot is byte-identical. All five courses complete 3 laps.
6. **Pictures**: outline pictures from upstream's software backend (title and Resort Island checked by eye). A
   textured reference is postponed to P05, as the plan said.
7. The trace row is written at the frame's present so that camera fields match the tick.

## Not run / postponed

- "Each character's special move" scripts: NOT RUN. They need the character-select mapping for all ten characters
  (`menu.log` gives it); they belong with P13 (roster), where they are first compared.
- Time Attack, multiplayer and option menus are not scripted yet (P11 / P13 / P15 will add them with `menu.log`).
- 2-player input (pad 1 → player 2 keys) is implemented but not exercised by a log.

## Things noticed, not changed

- Upstream's default desktop build fails with Homebrew clang 23 (`-Wunused-but-set-global`): built with Apple clang.
- The Factory attract demo is a two-player split-screen demo: P15's reference exists already.
- `--unlock` moves the character cursor to Super Sonic, with whom the autopilot leaves the course on courses 1–3;
  the logs of courses 1–4 use the defaults, course 5 uses `--unlock`.

## Cleanup

`build/oracle/runs`, `build/oracle/record`, the normal and release desktop builds and the comparison worktree were
deleted. The sanitizer build (`build/oracle-san`, 26 MB) was deleted too. Kept: `build/oracle` (6.5 MB), ignored by git,
rebuilt in 10 s. No emulator
was run. Nothing was written into `data/sonic-r`.

## Next step

P02 — census and feasibility (gate G1, a decision for the user): course / texture / character counts from the data
and visible-set measurements at the camera poses of these traces (`poses=`).
