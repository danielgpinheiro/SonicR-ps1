# P16 report: performance, robustness, the suite, hardware

Status: **in progress 2026-11-27** (fully autonomous; brief `docs/ports/sonic-r/execution/p16-performance-and-hardware.md`).
What is done: WP3.5 (the stock PCSX-Redux CD stray — fixed), WP1 (the sweep, all 15 rows), WP0's exact work and the
racing-frame gate (three steps kept, two measured and reverted; the 30 fps gate itself is out of reach — see WP0's
verdict), WP6.2 (the console checklist), the ledger's first Sonic R rows. What is not: the look decision WP0 hands back
(D17/D18), WP4's suite tiers beyond the port's own harness, WP3's soak. Every number below is from this session's runs
unless it cites another report.
Scope: the plan's §3 (budget), §6 (the ladder), D32/D33; the brief; `docs/ps1/performance.md` (the method).

## WP3.5 — the stock PCSX-Redux CD stray (fixed)

**The symptom.** `menu_tour` on the installed PCSX-Redux app (2026-09-19, before upstream's October 2026 CD rewrite)
stopped at vertical blank 3,067 — about 51 s, the same cycle every run — on psyqo's
`ReadSectorsAction got CDROM complete in wrong state` (found with a pause hook, P12b). The app posts a response that
arrives while another is queued (upstream fix `7d3bf4bd0`, "a CD response queued behind an older one is not posted"),
so the play the music's Pause leaves armed lands inside the next read's SETLOC interrupt: psyqo's `irq()` drains the
whole Cause loop in one interrupt, serves the ack, then serves the Complete to the read in **SETMODE** — a state
whose `complete()` asserts. `platform/irq_guard.cpp` (P11) sees interrupt entry only and cannot drop it.

**The fix (port-side, nugget untouched):**

- `platform/cdread.cpp` — the port's own sector read: psyqo's read action (`cdrom-device-readsectors.cpp`) copied,
  with one change: a Complete before the read's own Pause is **dropped and counted** (`g_ps1CdReadStray`) instead of
  aborting; the read's sectors, its Pause and the Pause's Complete are unchanged. `game/cdfile.cpp` calls it; every
  game kind links it (the release too; a console never sends the response).
- A **settle after the music's Pause** was tried first (`settleDrive()`: a Getstat round trip and a 1–3 vertical
  blank quiet wait, so the armed response would land while the drive was idle) and **removed**: every run with it
  froze at vertical blank 3,421 — three runs of different lengths stopped at the same vblank, the first load's
  settle — and the read action alone is what the fix needs (the bounded run without it passes 3,421 in 65 s). The
  settle shipped in no commit; the port has one mechanism, not two.

**Evidence.**

| Check | Result |
|---|---|
| DuckStation SCPH-101, every input log with the new read | 33 of 36 PASS; 3 (`race_course4`, `race_course5`, `ta_ghost`) **NOT RUN**: the shared `duckstation-regtest` host was held by the GH3 port's session (`ds_boot.sh` refuses a second instance). Not failures |
| PCSX-Redux, `menu_tour` (the gate) | **PASS** without the settle: 888 rows, every 8-row CRC equal, the sound log 116 lines and the menu log 14 equal, the load icon 1,040 frames; three runs, 2026-11-27 |
| Builds | `make dist` OK (`461d8188bc1fd31f`, the stamp carries the commit); the game kind links and its room is 405,744 B (D31's reserve unchanged) |
| Ledger | SR-001 (P11's entry-time stray, verified), SR-002 (this fix, pending its runs), SR-003 (P15's count/bar bug, verified) |

## WP1 — the sweep and the racing-frame gate

`tools/ps1/full_sweep.sh` (with `docs/ps1/performance.md`'s method): every course × weather × time of day, a lap by
the course's input log, paced on the DuckStation host, the per-section clocks, GPU tail, primitive peaks, drops and
the late-frame count into one table. P09 established that a time of day changes colours only, so `SR_SWEEP_TIMES=0`
runs one time of day per weather.

**Measured rows** (`build/ps1/sweep/TABLE.md`, re-run 2026-11-27 with the racing-frame gate; median (95th), lines of
64 µs, budget 526). These are the **racing frames** — the start grid and the post-race camera are the named exception
below, and the CSV keeps every frame with its `grid` flag:

| Course | Weather | logic | world | racers | objects | HUD | CPU | GPU | late (racing) |
|---|---|---|---|---|---|---|---|---|---|
| 1 Resort Island | clear | 114 (124) | 331 (426) | 47 (73) | 55 (69) | 29 (31) | 585 (687) | 207 (246) | 2,201 / 2,891 |
| 1 Resort Island | rain | 121 (132) | 264 (375) | 46 (113) | 76 (96) | 29 (30) | **523** (690) | 182 (244) | 1,652 / 3,390 |
| 1 Resort Island | snow | 125 (135) | 296 (391) | 47 (117) | 81 (100) | 29 (30) | 588 (733) | 209 (268) | 2,231 / 3,390 |
| 2 Radical City | clear | 121 (129) | 335 (439) | 47 (244) | 62 (75) | 29 (31) | 608 (812) | 207 (276) | 3,153 / 3,390 |
| 2 Radical City | rain | 130 (138) | 317 (422) | 46 (156) | 87 (110) | 29 (30) | 625 (773) | 209 (267) | 2,906 / 3,390 |
| 2 Radical City | snow | 134 (142) | 261 (413) | 46 (142) | 85 (105) | 29 (30) | 565 (771) | 181 (265) | 2,411 / 3,390 |
| 3 Regal Ruin | clear | 140 (149) | 373 (454) | 110 (259) | 94 (108) | 29 (30) | 733 (891) | 231 (295) | 3,249 / 3,390 |
| 3 Regal Ruin | rain | 150 (159) | 329 (414) | 46 (231) | 111 (134) | 29 (30) | 672 (909) | 190 (273) | 3,154 / 3,390 |
| 3 Regal Ruin | snow | 154 (163) | 334 (405) | 47 (139) | 112 (130) | 29 (30) | 695 (815) | 196 (248) | 3,168 / 3,390 |
| 4 Factory | clear | 128 (136) | 249 (411) | 44 (102) | 77 (95) | 26 (27) | **520** (729) | 149 (270) | 1,655 / 3,390 |
| 4 Factory | rain | 139 (150) | 327 (449) | 44 (99) | 106 (119) | 25 (27) | 641 (798) | 208 (286) | 3,055 / 3,390 |
| 4 Factory | snow | 144 (153) | 328 (455) | 44 (45) | 99 (111) | 26 (28) | 646 (777) | 211 (286) | 2,789 / 2,971 |
| 5 Radiant Emerald | clear | 119 (126) | 323 (402) | 44 (145) | 70 (78) | 26 (27) | 587 (703) | 142 (182) | 2,444 / 3,390 |
| 5 Radiant Emerald | rain | 119 (126) | 323 (402) | 44 (145) | 70 (78) | 26 (27) | 587 (703) | 142 (182) | 2,444 / 3,390 |
| 5 Radiant Emerald | snow | 119 (126) | 323 (402) | 44 (145) | 70 (78) | 26 (27) | 587 (703) | 142 (182) | 2,444 / 3,390 |

Radiant Emerald has no weather: its three rows are one run (P09), the sweep forces the weather for the log's name.

**The sweep completes.** All 15 rows ran on 2026-11-27 (the first attempt lost 11 to the GH3 port's `duckstation-regtest`;
the re-run found the host free between its runs). Two rows are at or under the 526-line median (1 rain 523, 4 clear 520);
the other thirteen are **+39 to +207** at the median and **+161 to +383** at the 95th. The GPU tail (142–231) is never the
limit. The fixed near-geometry cost is the *world* (249–373); the logic is 114–154; the racers sit at 44–47 except
Regal Ruin's 110 (its pack stays within the game's own `lodFar` — five models drawn whole — for most of the lap, not
only at the start), and the objects peak on Ruin's rain/snow (111–112).

## WP0 — the 30 fps work (what was done, what it bought, and the limit)

**Executed and kept.** Each measured on the DuckStation record (`SR_PACED=1`, SCPH-101), the trace suite after it:

| Step | Change | Course 1 clear, racing frames |
|---|---|---|
| gate | `g_srPerfGridMask` (test kinds) set from `g_introCountdown` / `g_postRaceCameraMode`; `ps1_perf.py` reports the racing frames alone and the transient apart | racers 95th **295 → 81**; CPU 621 (782) → 615 (719) |
| 3.1 | `sr_imath.c`: the square roots start at the argument's own bit pairs, `bitLen64` is a binary search, `toFloat24` goes through it (exact) | logic 140 → 124 |
| 2 | `build.mk`: the race frame's translation units at `-O2` (the maths, the draw passes the profile names, the four `game_src/` shared files), `-Wl,-wrap,memcpy/-memset`, `-mno-check-zero-division` | logic 125 → 114, racers 52 → 47, objects 58 → 55, HUD 40 → 29, world 331 (already `-O2`); CPU 615 (719) → **585 (687)** |

Together the median fell by **28–48 lines on all 15 rows** (the first sweep's 615–781 against WP1's table's 520–733),
every input log still the oracle's exactly, the twin green. The release's room is 405,488 B (was 405,744; the `-O2` text
costs 256 B) and the course arena is untouched: D31's ~7 % reserve holds.

**Measured and reverted** — the port's rule: a sub-step worth under 3 lines is reverted (P05c):

| Step | Change | Measurement |
|---|---|---|
| 4.1 | `UpdateRaceObjects`: each player's item state hoisted out of the ring loop | `logic` 114 → 114, `cpu` 585 → 585 (course 1). The loop crosses ~100 ring × player pairs; the hoist is worth about 0.1 line |
| 7 | `hot.S` in `.text.hot` + `-falign-functions=16` on the hot TUs | course 1 585 → 585, course 3 733 → 733 (world +1). The record runs with the I-cache model off; on it the step cannot show, so it ships nothing |

Not attempted, with the reason: 5.5's `blockOf` divides are 4 int64 divides **per frame** (the block window's four
corners), ~0.5 line; 6.x (racers/objects/HUD micro-steps) is worth 3–10 lines in total, under this record's noise,
and cannot change the verdict below.

**The look ladder, measured** (`SR_LOOK=`, same rows, racing frames; the 8.1 far rung is withdrawn by D60 — these runs
are the measurement that withdrew it, and 8.2–8.4 keep the distance):

| Row | Look | world | racers | CPU median | over 526 | CPU 95th | over 526 |
|---|---|---|---|---|---|---|---|
| 1 clear | `50 70 100 6` — the whole approved ladder | 331 → 284 | 47 | **533** | **+7** | 621 | +95 |
| 3 clear | `50 0 100` — far 50 only | 373 → 331 | 110 → 80 | 666 | +140 | 846 | +320 |
| 3 clear | `40 0 100` — far 40, below the approved floor | 373 → 289 | 110 → 48 | 619 | +93 | 774 | +248 |
| 2 rain | `40 0 100` — far 40 | 317 → 269 | 46 | 564 | +38 | 683 | +157 |

Radical City's and Regal Ruin's whole-ladder rows stayed unmeasured: the shared host was held by the GH3 port's session
through every retry. Their far-50 and far-40 rows below bound them (flat 70 and water 6 add ~10 lines between them,
P05c/P09).

**The verdict.** The 30 fps gate (526 at the median *and* the 95th on every row) is **not reachable** with the exact
work, and the far distance is not where the answer is (D60): the ladder's best row lands 7 lines over and Regal Ruin
140 over at far 50, and even far 40 % — a cut D60 forbids outright — leaves +38 and +93, its 95th at +157 / +248. The
95th is worse still: those are the frames where the near geometry and five whole models are on screen, and a far cut
barely touches them (Regal Ruin's 891 → 846 at far 50, 774 at far 40). The gap is structural, not a leftover
inefficiency: the *world*'s fixed near-geometry cost (249–373) plus five models drawn whole whenever the pack is inside
the game's own `lodFar`.

**Where a locked far distance leaves the frame** (`ps1_trace.sh race_course3 --prof-scene`, 319,541 PC samples of the
scene while racing; share of the scene, which is 606 lines on that row). The C driver is now the largest single item —
larger than any of the assembly loops:

| Share | Function | Lines of the 606 |
|---|---|---|
| 11.8 % | `World::draw` — the per-**object** stage: the cell/PVS walk, `cullBits`' sphere tests for every candidate, the part and decoration dispatch. The per-face work is in the assembly loops below; `face()` belongs to the grid's tile path, not here | ≈ 71 |
| 9.7 % | `sr_decoFaces` | ≈ 59 |
| 8.1 % | `sr_stripFaces` | ≈ 49 |
| 7.5 % | `limbFaces` | ≈ 45 |
| 6.1 % | `drawRacers` | ≈ 37 |
| 4.8 % | `objectVisible` | ≈ 29 |
| 4.3 % | `DrawTexturedQuad` | ≈ 26 |
| 4.2 % | `transform` | ≈ 25 |
| 4.0 % | `sr_objectsFrame` | ≈ 24 |
| 2.6 % / 2.5 % / 2.3 % | `setRotation` / `drawBackdrop` / `projectWH` | 16 / 15 / 14 |
| 2.1 % ×4 | `sr_gridLean`, `sr_racersFrame`, `drawGrid`, `cell` | 13 each |
| 1.9 / 1.8 / 1.7 / 1.4 / 1.2 / 1.1 % | `gridCorners` / `easyDeco` / `loadIconFrame` / `faceOut` / `slowFace` / `gridTiles` | 12 / 11 / 10 / 8 / 7 / 7 |

The ordering matters for what to do next. `World::draw`'s 11.8 % is **per object, not per face**: two `cullBits`
calls over every candidate (parts + decorations), the cell walk, and the part/decoration dispatch. That makes the next
exact target *culling* — the object stage — not the clip path in assembly that P05c's §6 estimates at −10…−15
(`cell` + `slowFace` + `faceOut` are 4.7 % ≈ 28 lines together). Two caveats before anyone starts: P05c already
reverted per-cell PVS and decoration vertex LOD (a sub-step worth under 3 lines is reverted), so fewer candidates is
not an open door; and the object stage is RAM-load bound like every other C pass here, so its assembly rewrite should
be *measured in halves* — split the 11.8 % with a counter first (the port already has `g_srWorldLines[]`), rewrite
only the biggest slice, and keep it only if it clears 3 lines.

**The far distance is a floor (D60, user 2026-11-28).** Nothing in this report is a candidate for shipping: the far rung
is withdrawn — the draw distance stays at the game's own level 2 (60 %) and any line the exact work frees is spent
*raising* it, never on buying lines back. What is left, each still the user's call (D17) because each changes what is
drawn: a racer level of detail beyond the game's `lodFar` (Regal Ruin's 110-line median is the extreme), flat-textured
faces past a share of far, impostors (D22, course 1 only), water rows 8 → 6, the ground LOD share, the clip path in
assembly (no look change, −10…−15 at the 95th, §6 of the plan), or the opt-in frameskip for the frames over budget.
Nothing shipped a look change: the globals keep 60 % far, flat off, impostors off, water at the game's 8 rows.

## WP3 — long runs and robustness (queued behind the host)

Planned, not run: the attract soak (30 minutes, the strip's marks), the disc read error injection, the pad/card
cases inside the soak, the guards (every trace run already reads the stack and guard words; a guard hit fails it),
and WP3.5's three-run gate above.

## WP4 — the regression suite (the ledger's first rows; the suite tiers pending)

The port's own harness is the suite for now: the input logs (`ps1_trace.sh`, 37 including `attract`), the twin
(`make -C source/ps1 twin`), the perf record and the converter checks. The workspace suite (`tests/`) does not yet
have a Sonic R driver — the scenarios' vocabulary (boot a stage, watch symbols) does not map onto the port's log and
twin harnesses — so the registration is planned with a `tests/drivers/sonicr.py` around those commands; the ledger
(SR-001..003) is the first step. `release_inert` is the port's own `make dist` check (the debug overlay and the test
kinds): OK.

## WP5 — the second emulator and the retail BIOS (met by the harness)

Every DuckStation run above boots `data/bios/SCPH101.BIN` (the retail BIOS, `ds_boot.sh`), and the PCSX-Redux runs use
the workspace's OpenBIOS image; the differences seen are the CD model's strays (WP3.5) only.

**The user's test disc (2026-11-28).** `MUSIC=full tools/ps1/mkdisc.sh gamedbg` → `~/Files/Sonic R PS1 DEV
(cb0cdc4f)/` (game.bin 695,317,056 B, sha256 `cb0cdc4f…`, stamp `gamedbg 85fb7829`, 21 tracks). Two facts that cost an
hour to establish and belong in the harness: `mkdisc.sh release` is the **renderer demo** (no game code, 10 s of each
track) and `mkdisc.sh game`/`gamedbg` are the playable kinds (full soundtrack); and `ds_boot.sh`'s
`perf[1] != 2` assertion is the demo kinds' 30 Hz race pacing — a game kind boots to the front end (one vertical blank
a frame) and, with no card and no input, waits on the "No memory card" warning, so that check is now gated on
`not game` and both `game` and `gamedbg` boot PASS (`pass 09`, which is the game kinds' own check set, not the demo's
`3f`).

## WP6 — the real console

- The diagnostics strip: the `gamedbg` kind's overlay (P12e, D46) — FPS, RAM, VRAM, SPU; built with
  `make -C source/ps1 GAME=1 DEBUG_OVERLAY=1`.
- The checklist: [hardware-checklist.md](hardware-checklist.md) (ten items, the photos to take, the failures to
  record).
- Results: **NOT RUN** — the phase claims nothing about the console before the user runs it.

## What P16 leaves

1. The full sweep when the shared DuckStation is free (the script and the table's format are ready).
2. WP0's exact pass on the profiler's targets, then the look ladder's decisions with the user.
3. The suite driver for `tests/`, and the soak/robustness runs.
4. The console checklist's results, recorded as they are.
