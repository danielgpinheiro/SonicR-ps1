# P16 report: performance, robustness, the suite, hardware

Status: **in progress 2026-11-28** (fully autonomous; brief `docs/ports/sonic-r/execution/p16-performance-and-hardware.md`).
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

**Measured rows** (`build/ps1/sweep/TABLE.md`, re-run 2026-11-27 and again 2026-11-28 with the racing-frame gate; median (95th), lines of
64 µs, budget 526). These are the **racing frames** — the start grid and the post-race camera are the named exception
below, and the CSV keeps every frame with its `grid` flag:

| Course | Weather | logic | world | racers | objects | HUD | CPU | GPU | late (racing) |
|---|---|---|---|---|---|---|---|---|---|
| 1 Resort Island | clear | 114 (124) | 312 (402) | 47 (48) | 55 (69) | 29 (31) | 565 (658) | 193 (226) | 2,041 / 2,891 |
| 1 Resort Island | rain | 121 (132) | 250 (356) | 46 (97) | 76 (96) | 29 (30) | **503** (661) | 176 (229) | 1,425 / 3,390 |
| 1 Resort Island | snow | 125 (135) | 282 (371) | 47 (97) | 81 (99) | 29 (30) | 570 (687) | 197 (244) | 2,167 / 3,390 |
| 2 Radical City | clear | 121 (129) | 329 (423) | 47 (194) | 62 (75) | 29 (31) | 601 (762) | 199 (250) | 3,104 / 3,390 |
| 2 Radical City | rain | 130 (138) | 310 (406) | 46 (148) | 87 (110) | 29 (30) | 616 (740) | 201 (248) | 2,875 / 3,390 |
| 2 Radical City | snow | 134 (142) | 255 (399) | 46 (114) | 86 (105) | 29 (30) | 560 (746) | 177 (248) | 2,318 / 3,390 |
| 3 Regal Ruin | clear | 140 (149) | 361 (434) | 77 (202) | 94 (108) | 29 (30) | 705 (849) | 213 (276) | 3,239 / 3,390 |
| 3 Regal Ruin | rain | 150 (159) | 319 (401) | 46 (186) | 111 (134) | 29 (30) | 658 (840) | 180 (244) | 3,125 / 3,390 |
| 3 Regal Ruin | snow | 154 (163) | 325 (390) | 47 (115) | 112 (130) | 29 (30) | 681 (781) | 186 (230) | 3,143 / 3,390 |
| 4 Factory | clear | 128 (136) | 244 (396) | 44 (83) | 77 (95) | 26 (27) | **511** (700) | 143 (250) | 1,598 / 3,390 |
| 4 Factory | rain | 139 (150) | 318 (431) | 44 (92) | 106 (119) | 25 (27) | 630 (766) | 199 (270) | 3,025 / 3,390 |
| 4 Factory | snow | 144 (153) | 318 (435) | 44 (45) | 99 (111) | 26 (28) | 636 (755) | 200 (270) | 2,780 / 2,971 |
| 5 Radiant Emerald | clear | 119 (126) | 316 (391) | 44 (121) | 70 (78) | 26 (27) | 580 (684) | 137 (170) | 2,422 / 3,390 |
| 5 Radiant Emerald | rain | 119 (126) | 316 (391) | 44 (121) | 70 (78) | 26 (27) | 580 (684) | 137 (170) | 2,422 / 3,390 |
| 5 Radiant Emerald | snow | 119 (126) | 316 (391) | 44 (121) | 70 (78) | 26 (27) | 580 (684) | 137 (170) | 2,422 / 3,390 |

Radiant Emerald has no weather: its three rows are one run (P09), the sweep forces the weather for the log's name.
This table is the **shipped look of D61** (flat past 70 %, impostors past 40 %, water at 6 rows, the racer LOD at half
the PC's LOD distance); the same sweep without them read 585 / 523 / 588, 608 / 625 / 565, 733 / 672 / 695,
520 / 641 / 646, 587.

**Confirmed 2026-11-28** on the tree as shipped after D62 (the impostor pages withdrawn for courses 2, 4 and 5): all
15 rows ran again in 754 s and every CPU median and 95th is identical or ±1 line, the sub-sections ±2 — the two rows at
or under 526 are still 1 rain (503) and 4 clear (512), and nothing else moved.

**The sweep completes.** All 15 rows ran on 2026-11-27 (the first attempt lost 11 to the GH3 port's `duckstation-regtest`;
the re-run found the host free between its runs), and again on 2026-11-28. Two rows are at or under the 526-line median
(1 rain **503**, 4 clear **512**); the other thirteen are **+39 to +179** at the median and **+132 to +323** at the 95th.
The GPU tail (137–231) is never the limit. The fixed near-geometry cost is the *world* (244–361); the logic is
114–154; the racers sit at 44–47 except Regal Ruin's clear at 77 (95th 202 — its pack stays within the game's own
`lodFar`, five models drawn whole, for most of the lap, not only at the start), and the objects peak on Ruin's
rain/snow (111–112).

## WP0 — the 30 fps work (what was done, what it bought, and the limit)

**Executed and kept.** Each measured on the DuckStation record (`SR_PACED=1`, SCPH-101), the trace suite after it:

| Step | Change | Course 1 clear, racing frames |
|---|---|---|
| gate | `g_srPerfGridMask` (test kinds) set from `g_introCountdown` / `g_postRaceCameraMode`; `ps1_perf.py` reports the racing frames alone and the transient apart | racers 95th **295 → 81**; CPU 621 (782) → 615 (719) |
| 3.1 | `sr_imath.c`: the square roots start at the argument's own bit pairs, `bitLen64` is a binary search, `toFloat24` goes through it (exact) | logic 140 → 124 |
| 2 | `build.mk`: the race frame's translation units at `-O2` (the maths, the draw passes the profile names, the four `game_src/` shared files), `-Wl,-wrap,memcpy/-memset`, `-mno-check-zero-division` | logic 125 → 114, racers 52 → 47, objects 58 → 55, HUD 40 → 29, world 331 (already `-O2`); CPU 615 (719) → **585 (687)** |

Together the median fell by **28–48 lines on all 15 rows** (the first sweep's 615–781 against 585–733 before D61's
look levers; the shipped table is 503–705 after them),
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

**The far distance is a floor (D60, user 2026-11-28).** No far-distance cut is a candidate: the draw distance stays at
the game's own level 2 (60 %) and any line the exact work frees is spent *raising* it.

**The look levers that keep the distance ship (D61, user 2026-11-28).** Flat-textured faces past 70 % of the far
distance (`kFlatPct`), impostors past 40 % (`kImpPct`, course 1 — the only pack with the page), the water at 6 rows
(`kWaterRowsDefault`), and a racer LOD that skips limbs of fewer than 24 faces past half the PC's own LOD distance
(`SrRacerDraw::lodCut`, `game/racers.c`). Per-lever evidence: flat + water on Regal Ruin −12 (`world` 373 → 361); the
three together on Resort Island −19 (`world` 331 → 312, GPU 207 → 194); the racer LOD on Ruin `racers` 110 → 77 (the
game's own `<4` rule, measured first, was worth 2 — the headroom is in the smaller limbs). All 15 rows above are that
shipped look; the same sweep without it read 585 / 523 / 588, 608 / 625 / 565, 733 / 672 / 695, 520 / 641 / 646, 587.
Traces still the oracle's exactly, `racer_drops` / `world_drops` 0. The impostor page needed no re-render: `srconv.py
all` rebuilds every pack byte-identically, so `docs/ps1/look.md` §1's "old brightness" note is stale.

**Impostors on the other courses were built and measured, and pay nothing (D62).** The pages went into Radical City and
Factory too (Radiant Emerald has one candidate, 0 faces a frame; Regal Ruin cannot take the page, its pack is exactly
the arena; the camera paths came from `campath.py`'s new no-lap fallback, `race_course4/5` never completing a lap —
`p0_lapsCompleted` stays 0). Coverage was real — Factory 81 % of the far-decoration faces in view, 28 a frame — but the
record does not move: Factory rain `world` **316** with the page at 40 %, 25 % and 20 %, against 316 with it off
(`cpu` 627 / 629); Radical City the same; only course 1 pays, −6/−7. The extension also put Radical City's pack at
exactly the course arena (559,104 B, no slack) and Factory's 4 KiB up. It is withdrawn: `IMPOSTOR_COURSES = (1,)`, the
packs are back to their D61 hashes, and `campath.py`'s fallback stays.

What remains open, in value order: a coarser racer tier (24 → 32+ faces, or a distance tier below `0x100`), the object
stage of `World::draw` (11.8 %, measured per-object), and the clip path in assembly (4.7 %, −10…−15 estimated).

## WP0 round 2 (D63, 2026-11-28) — an honest record, then exact work

**The record first.** The paced record ran the TEST build's cross-checks in the timed frame: `objectVisible` for every
member of every rejected cell and every candidate, `cullVisible`, `linkEasy` bounds. Those are now off when paced
(`g_srPaced`; trace runs keep them). DuckStation's I-cache model is now on for the record (`ps1_perf.sh`
`SR_ICACHE=1`, about +35 lines on Ruin; the console is slower still, since a line fill costs 1 tick a word there),
and the world's stages and the test sink are counted (`g_srStage`, `g_srPerfSums`). `934ce75`.

**Exact work, kept** (each measured on Ruin clear, trace = oracle, twin on all logs where shared code moved):

| Step | Commit | Ruin clear CPU, median (95th) |
|---|---|---|
| honest record (I-cache on) | `934ce75` | 662 (803) → 697 (838) with the model |
| racer work only for drawn limbs, billboards rejected before the divides, the race frame's code first in the link | `fdcef2b` | −14 layout noise removed, −8 |
| object cull cells as a kd-tree of tight spheres (8 per leaf; 483 candidates, 91 visible, of 992) | `54da481` | world −20 |
| RTPT loop loads the next vertices while RTPT runs | `402e686` | −4 |
| `UpdateRaceObjects`: a ring with no player inside the item box's x window is skipped (exact: the ring window lies inside it) | `0204661` | **logic 155 → 119**, 665 (804) → 629 (766) |

Measured and reverted (under 3 lines): NCLIP for the racers' back faces (0 / −1).

**The sweep at `0204661`** (I-cache on; the WP1 table above had it off, so these rows are about 35 lines
stricter):

| Course | Weather | Time | logic | world | racers | objects | HUD | CPU | GPU | words | late | drops |
|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | clear | 0 | 112 (124) | 282 (378) | 48 (50) | 57 (72) | 30 (32) | 537 (638) | 194 (226) | 9584 (12368) | 1554/2891 | 0+0 |
| 1 | rain | 0 | 119 (131) | 217 (329) | 47 (92) | 79 (100) | 30 (32) | 472 (638) | 176 (230) | 6848 (11456) | 1040/3390 | 0+0 |
| 1 | snow | 0 | 123 (137) | 250 (352) | 48 (95) | 84 (103) | 30 (32) | 542 (660) | 197 (244) | 8768 (12080) | 1840/3390 | 0+0 |
| 2 | clear | 0 | 112 (123) | 263 (367) | 48 (181) | 64 (77) | 30 (32) | 533 (681) | 199 (250) | 9936 (14464) | 1803/3390 | 0+0 |
| 2 | rain | 0 | 120 (131) | 248 (348) | 48 (145) | 90 (113) | 30 (31) | 549 (669) | 201 (248) | 9712 (13632) | 2182/3390 | 0+0 |
| 2 | snow | 0 | 126 (136) | 187 (337) | 47 (109) | 88 (108) | 30 (32) | 487 (676) | 177 (248) | 7248 (14240) | 1134/3390 | 0+0 |
| 3 | clear | 0 | 119 (131) | 304 (386) | 66 (187) | 97 (111) | 30 (32) | 629 (766) | 213 (276) | 10688 (16304) | 2929/3390 | 0+0 |
| 3 | rain | 0 | 128 (141) | 262 (347) | 47 (165) | 114 (138) | 30 (31) | 579 (742) | 180 (244) | 7984 (14448) | 2177/3390 | 0+0 |
| 3 | snow | 0 | 132 (148) | 265 (335) | 48 (108) | 115 (134) | 30 (31) | 604 (706) | 186 (230) | 8192 (12464) | 2528/3390 | 0+0 |
| 4 | clear | 0 | 110 (120) | 179 (344) | 45 (77) | 81 (99) | 27 (28) | 434 (626) | 144 (251) | 6000 (14416) | 833/3390 | 0+0 |
| 4 | rain | 0 | 119 (135) | 263 (381) | 45 (86) | 110 (124) | 27 (28) | 563 (699) | 199 (270) | 9904 (15504) | 2230/3390 | 0+0 |
| 4 | snow | 0 | 125 (138) | 262 (383) | 45 (47) | 102 (115) | 27 (29) | 566 (691) | 201 (270) | 10464 (15952) | 2065/2971 | 0+0 |
| 5 | clear | 0 | 93 (104) | 265 (344) | 46 (120) | 72 (81) | 27 (29) | 505 (612) | 137 (171) | 5424 (8032) | 1183/3390 | 0+0 |
| 5 | rain | 0 | 93 (104) | 265 (344) | 46 (120) | 72 (81) | 27 (29) | 505 (612) | 137 (171) | 5424 (8032) | 1185/3390 | 0+0 |
| 5 | snow | 0 | 93 (104) | 265 (344) | 46 (120) | 72 (81) | 27 (29) | 505 (612) | 137 (171) | 5424 (8032) | 1185/3390 | 0+0 |

At the median, 5 of 15 rows pass (course 1 rain 472, course 2 snow 487, course 4 clear 434, course 5 505); course 1
clear / snow and course 2 clear are within 7–23. The 95th is 612–766 on every row. What is left is the world
(179–304 median, 335–386 95th), the racers' 95th (up to 187, near racers at full detail) and the objects on the
weather rows (up to 115). Exact work left (clip path in assembly, the limb loop in assembly, the HUD writer) is
estimated at 10–25 lines in all, so the 95th needs the look levers (plan Step 9: user gate; D60 keeps the far
distance).

**The look levers measured (D63, 2026-11-28)**, Regal Ruin clear, the same record (base 629 (766); world 304 (386),
racers 66 (187)). `SR_LOOK` fields 6 / 7 are new: a middle racer tier past that LOD distance (0x100 = the far tier)
cutting limbs of fewer than N faces (test kinds only; the game kind's code is byte-identical).

| Lever (`SR_LOOK`) | world | racers | CPU | gain, median / 95th |
|---|---:|---:|---:|---:|
| middle racer tier past 128, limbs < 8 faces (`0 0 0 0 0 128 8`) | 304 (387) | 67 (181) | 629 (759) | 0 / −7 |
| middle racer tier past 64, limbs < 8 faces (`… 64 8`) | 304 (387) | 59 (172) | 623 (748) | −6 / −18 |
| far racer tier cuts limbs < 32 faces (`… 256 32`) | 305 (387) | 67 (173) | 626 (762) | −3 / −4 |
| ground LOD page from 30 % (`0 0 0 0 30`; 40 now) | 300 (382) | 67 (189) | 626 (764) | −3 / −2 |
| ground LOD page from 25 % (`0 0 0 0 25`) | 298 (379) | 67 (189) | 624 (762) | −5 / −4 |
| flat faces from 50 % (`0 50`; 70 now) | 302 (383) | 67 (188) | 628 (765) | −1 / −1 |

All six together are worth about −15 at the median and −25 at the 95th. Ruin needs −103 / −240. The world's
stages show why: decorations 97 and parts 81 lines are faces in view near the camera, which no distance lever reaches.
Pictures were not made for these: none is worth keeping on its own.

**Round 3 (user 2026-11-28: "a middle detail level for racers seen up close, weather particles projected on the
GTE, the simpler ground drawing starting a little nearer", and a profile of the near faces):**

| Step | Commit | Ruin clear CPU, median (95th) |
|---|---|---|
| start | `bd0b1ba` | 629 (766) |
| middle racer tier (limbs < 8 faces past 0x40) + ground LOD page from 30 % | `7a9d59c` | 618 (744); Ruin rain 579 (742) → 571 (731), course 4 rain 563 (699) → 555 (687) |
| rings: a per-course list of ring objects (the walk read two halfwords of all 992 objects a frame) and a box of twice the far distance before the projection | `de027cb` | 618 (737); objects 96 → 89, the world +5 by code layout (cull 39 → 43 with no change to it) |

Reverted: the precipitation on the GTE (RTPS for camera space, exact; one rounded reciprocal for the four divides,
within 1 px, checked by a TEST trap on Ruin rain): objects 114 → 113, 110 → 109. The particles' cost is drawing
them, not projecting them.

Pictures (`ps1_shots.sh --ref race_course3 445,850,1385,2810`, before = `SR_LOOK="0 0 0 0 40 9999 0"`): rows 850 and
2810 identical, 445 differs in 21 pixels, 1385 in 261, all in the far ground; the player's racer keeps full detail.

**Where the scene's time goes (paced, I-cache on; `SR_PACED=1 ps1_trace.sh race_course3 --ds --prof-scene` with the
new `SR_PROF_DETAIL`, shares of all scene samples, which include the paced GPU wait):** `World::draw` 10.1 % (its
object cull, `world.cpp:2330-2361`, about 3 %), `sr_decoFaces` 6.9 % (the per-face front: index unpacking, depth
sum and the far / fog tests, `hot.S:586-640`, 3.2 % — every face pays it, culled or not), `limbFaces` 6.1 %,
`sr_objectsFrame` 5.2 % (3.4 % was the ring walk, fixed above), `sr_stripFaces` 5.0 %, `transform` 4.5 %,
`projectWH` 4.2 %, `drawRacers` 4.1 %. Exact work left, each about 5–10 lines on Ruin: decoration faces with
pre-unpacked indices (a pack format change), the object cull's screen tests on the GTE, the clip path in assembly.
The record moves by ±5 lines with code layout alone (the 4 KiB I-cache), so steps under that size need a
layout-fixed build to judge.

**Round 4 (user 2026-11-28: "continue" with the exact items):**

| Step | Commit | Ruin clear CPU, median (95th) |
|---|---|---|
| object tree depth 7 (6 left 16 objects a leaf on Ruin; candidates 483 → 378, +2 KiB bss) | `e5f65cd` | 618 (737) → 615 (733) |
| decoration faces with no index past 255: offsets straight from the packed word (`world_ab` IDENTICAL) | `fa32ac8` | decos stage 97.1 → 94.1; CPU 614 (732), the cull +2 by layout |
| the world's bit loops count trailing zeros inline (libgcc's `__ctzsi2` was a far call with a RAM table load per candidate) | `9d6681b` | **604 (722)**; cull 36.9 → 30.8, grid 57.4 → 54.7 |
| the ring loop tests the players' x span before the per-player window (shared code, exact, twin PASS) | `556be50` | logic 119 → 115; **600 (715)** |

**The sweep at `556be50`** (I-cache on):

| Course | Weather | Time | logic | world | racers | objects | HUD | CPU | GPU | words | late | drops |
|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | clear | 0 | 111 (124) | 275 (367) | 40 (48) | 54 (69) | 30 (32) | 517 (614) | 191 (223) | 9232 (11920) | 1365/2891 | 0+0 |
| 1 | rain | 0 | 119 (131) | 211 (317) | 46 (86) | 74 (98) | 30 (31) | 460 (619) | 174 (227) | 6640 (11056) | 851/3390 | 0+0 |
| 1 | snow | 0 | 122 (137) | 241 (337) | 47 (91) | 81 (101) | 30 (32) | 526 (645) | 194 (241) | 8528 (11712) | 1694/3390 | 0+0 |
| 2 | clear | 0 | 111 (123) | 252 (353) | 40 (163) | 53 (68) | 30 (32) | 500 (643) | 196 (246) | 9520 (13968) | 1291/3390 | 0+0 |
| 2 | rain | 0 | 119 (129) | 234 (334) | 47 (124) | 81 (104) | 30 (31) | 521 (636) | 198 (246) | 9296 (13040) | 1535/3390 | 0+0 |
| 2 | snow | 0 | 125 (135) | 177 (325) | 47 (97) | 75 (97) | 30 (32) | 460 (647) | 174 (244) | 6832 (13728) | 837/3390 | 0+0 |
| 3 | clear | 0 | 115 (129) | 291 (370) | 59 (172) | 89 (105) | 30 (32) | 600 (715) | 209 (270) | 10128 (15424) | 2650/3390 | 0+0 |
| 3 | rain | 0 | 125 (141) | 250 (335) | 47 (157) | 104 (134) | 30 (31) | 550 (709) | 178 (239) | 7616 (13584) | 1917/3390 | 0+0 |
| 3 | snow | 0 | 128 (146) | 254 (323) | 47 (99) | 106 (129) | 30 (31) | 575 (678) | 184 (226) | 7952 (11744) | 2260/3390 | 0+0 |
| 4 | clear | 0 | 108 (118) | 169 (331) | 38 (77) | 70 (87) | 27 (28) | 403 (590) | 142 (248) | 5808 (14016) | 576/3390 | 0+0 |
| 4 | rain | 0 | 114 (131) | 249 (367) | 38 (78) | 101 (116) | 27 (28) | 532 (662) | 196 (267) | 9440 (15088) | 1780/3390 | 0+0 |
| 4 | snow | 0 | 121 (136) | 249 (370) | 38 (46) | 93 (107) | 27 (29) | 532 (649) | 197 (266) | 10016 (15328) | 1581/2971 | 0+0 |
| 5 | clear | 0 | 88 (101) | 261 (339) | 38 (107) | 62 (72) | 27 (29) | 478 (581) | 136 (169) | 5328 (7904) | 702/3390 | 0+0 |
| 5 | rain | 0 | 88 (101) | 261 (339) | 38 (107) | 62 (72) | 27 (29) | 478 (581) | 136 (169) | 5328 (7904) | 703/3390 | 0+0 |
| 5 | snow | 0 | 88 (101) | 261 (339) | 38 (107) | 62 (72) | 27 (29) | 478 (581) | 136 (169) | 5328 (7904) | 703/3390 | 0+0 |

At the median **11 of 15 rows pass** 526 (course 1 snow exactly at it); over are Regal Ruin's three (600, 550, 575)
and Reactive Factory rain / snow (532, 532). The 95th is 581–715 on every row. Start of the day (the same record):
5 of 15 at the median, Ruin clear 697 (838).

**DEV disc for the console (2026-11-28):** `gamedbg` (debug overlay), port `1e8c1812`, `MUSIC=full`, in
`~/Files/Sonic R PS1 DEV (1e8c1812)/` (`SonicR.bin` + `.cue`, `SHA256SUMS`). Sectors 0–11 carry `data/LICENSE.DAT`
(subheaders and user data equal); it boots through SCPH-101 with the full BIOS intro to the attract race (24,100
frames: `ds_boot.sh` 9 checks pass, 0 fail, the emulator never frontmost). The console run is the only proof of the
frame times above (the hardware checklist stays NOT RUN until the user's report).

## WP0 round 5 (2026-11-28/29) — a steady record, then stacks on the scratchpad

The speed plan of 2026-11-28 (what is done, what was tried, what is left; checked against Driver 2, SM64 PS1,
GTA III PS1, psxzam and psx-spx) starts with the yardstick, then moves the C passes' stacks into the scratchpad
(SM64's `scratchpad_call`): a RAM load is 7 cycles, a scratchpad load 1, and the passes reload their spills and
saved registers from the stack.

| Step | Commit | Ruin clear CPU | Ruin rain | Course 1 | What |
|---|---|---:|---:|---:|---|
| start | `0b553c5` | 600 (715) | 550 | 517 | round 4's record |
| 0.2 + 0.3 | `ad01211` | 583 (698) | 533 | 500 | the race frame's hot block on 4 KiB boundaries (`render/hot_begin.S`, `hot_end.S`: an edit outside it no longer moves it in the I-cache); the record's logic column without the test-only trace copy and CRCs (`--wrap=oracle_trace_tick` in gametest, 17.2 lines a frame on Ruin: the release has none) |
| racers | `4c01923` | 573 (678) | 528 | 494 | `sr_racersFrame` + `drawRacers` on the scratchpad stack (`render/spcall.h`): racers 59 / 172 → 50 / 147 |
| objects | `381c383` | 555 (658) | 510 | 483 | `sr_objectsFrame` + `drawQuads` too (the gate trail's and the start flags' arrays made static: 1,152 → 592 bytes): objects 89 → 71 |
| backdrop | `1cf43f5` | 549 (653) | 504 | 478 | `drawBackdrop` (no vertex array): world −5 |
| grid | `772f279` | 545 (650) | 500 | 474 | `drawGrid` on the low stack (the corners' depths moved into `s_xySp`; the tiles' C clip path goes back to the RAM stack through `sr_faceOutRam`): world −5 |
| rings | `8b10298` | 541 (647) | 497 | 474 | `UpdateRaceObjects`' ring loop through an index sorted by x (built at the first tick after a course load, `sr_ringIndexInvalidate` in `track_geometry.c`) and a bitmask of running timers: only the players' item windows and the rings counting down are visited, in ring order, with the loop's own body (exact: twin PASS on every log, all 36 logs PASS on the console; TEST check of the mask and the order every 32nd unpaced tick; 2.1 KiB `.bss`). Logic 98 → 93 (Ruin clear), 108 → 102 (rain), 93 → 90 (course 1) |
| waypoints | `bd9631e` | 534 (641) | 490 | 467 | `FindNearestWaypoint` through the waypoints sorted by x (built at the first search after a course load, `sr_waypointIndexInvalidate`): outward from the search x, a side closes once dx² > the best; the smallest distance and, among equal ones, the smallest number, as the scan's strict `<` gives. Exact only while no distance wraps 32 bits: a search point whose farthest corner of the waypoints' box is 2³¹ or more away takes the scan (courses: 282–411 waypoints, at most 21,600 units across). Twin PASS, 36 logs PASS; TEST compares every 32nd unpaced search with the scan; 3 KiB `.bss`. Logic 93 → 86 / 102 → 96 / 90 → 84 |
| ring windows | `c84b2bd` | 516 (625) | 472 | 458 | the ring index's candidates by each player's own window: ±50 in x unless its item effect runs (±500); the item window for every player had made most of Ruin's rings candidates, and the per-player body was 18 % of the logic samples. Exact (a ring outside every window meets only `continue`s): twin PASS, 36 logs PASS. Logic 86 → 67 / 96 → 78 / 84 → 76. Tried and reverted: `memcpy` / `memset` as builtins in the shared code (nugget's `-fno-builtin` makes `floatOf`'s 4-byte copy a call): logic −1 |

How the stacks work: the world's vertex arrays `s_zSp` / `s_xySp` (`render/world.cpp`, 0x1F8000BC–0x1F8003F4) are dead
once `World::draw` returns, so the racers and the objects run with `$sp` = 0x1F8003F0 (820 bytes); inside the world
the backdrop does too, and the grid uses the 396 bytes of `s_zSp` (`sr_spCallLow`, top 0x1F800248) while its corners
sit in `s_xySp`. Exceptions never use the interrupted stack (psyqo's `vector.s` switches to 0x1000). The test kinds
put a canary on the floor word and stop if a pass reaches it. `World::draw` itself needs about 1 KiB and stays in RAM.

Traps (both found by the guard or the bench, not by the record):
- A trampoline's clobber list must name every caller-saved register: without `$t9` the compiler kept the canary in it
  across the call and the guard fired.
- The 16 bytes above a stack top belong to the callee (its a0–a3 home words in the ABI). With the top at the end of
  `s_zSp`, `drawGrid` stored its arguments into its own corners in `s_xySp` and the next load faulted (AdEL, found
  with GDB on the world bench). Every top now leaves 16 bytes.
- A stack depth count must follow tail calls (`j`): `drawGrid`'s real depth is 1,128 bytes through the clip path,
  not the 328 a `jal`-only count gave.

Open then: with the 4 KiB markers the **test** kind (the world bench, not the game) jumped into `.bss` at its first
world frame on PCSX-Redux; the markers were limited to the game kinds. **Closed 2026-11-29 (SR-004):** the harness,
not the game. `headless.sh` applied `--poke` from vertical blank 1, while the OpenBIOS shell still ran from that RAM;
with the markers `g_srWaterStill` (poked from blank 1 by `world_poses.sh`) sat at 0x8003101c, inside the shell's code,
and the 1 written there is a reserved opcode (the TTY's register dump: `ra` 0x80031dbc, the shell). Pokes now wait
until the EXE's first four words are at its load address, and the markers are in every kind: `world_poses.sh --kind
test` exit 124 after 400 s before, exit 0 in 28 s after; `world_ab.sh` 20 poses IDENTICAL; `run.sh` release / perf /
test PASS; `race_course3` trace PASS.

Checks at `772f279`: every trace above PASS (CRCs, sound and menu logs), `world_ab.sh` 20 poses IDENTICAL.

The sweep at `772f279` (paced DuckStation, SCPH-101, I-cache on; median (95th) lines, 526 = one 30 fps frame):

| Course | Weather | Time | logic | world | racers | objects | HUD | CPU | GPU | words | late | drops |
|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | clear | 0 | 93 (106) | 267 (359) | 34 (41) | 43 (56) | 30 (32) | 474 (571) | 191 (223) | 9232 (11920) | 743/2891 | 0+0 |
| 1 | rain | 0 | 102 (113) | 203 (310) | 39 (74) | 62 (81) | 30 (32) | 420 (571) | 174 (227) | 6640 (11056) | 381/3390 | 0+0 |
| 1 | snow | 0 | 105 (118) | 233 (329) | 40 (77) | 66 (84) | 30 (32) | 481 (593) | 194 (241) | 8528 (11712) | 1199/3390 | 0+0 |
| 2 | clear | 0 | 94 (104) | 243 (344) | 34 (140) | 42 (54) | 30 (32) | 458 (582) | 196 (246) | 9520 (13968) | 693/3390 | 0+0 |
| 2 | rain | 0 | 102 (110) | 224 (324) | 40 (106) | 67 (87) | 30 (31) | 472 (583) | 198 (246) | 9296 (13040) | 657/3390 | 0+0 |
| 2 | snow | 0 | 108 (116) | 170 (316) | 40 (85) | 63 (81) | 30 (32) | 413 (595) | 174 (244) | 6832 (13728) | 527/3390 | 0+0 |
| 3 | clear | 0 | 98 (111) | 281 (362) | 50 (147) | 71 (84) | 30 (32) | 545 (650) | 209 (271) | 10128 (15424) | 2042/3390 | 0+0 |
| 3 | rain | 0 | 108 (124) | 241 (325) | 40 (134) | 86 (110) | 30 (31) | 500 (644) | 178 (239) | 7616 (13584) | 1335/3390 | 0+0 |
| 3 | snow | 0 | 111 (129) | 245 (312) | 40 (84) | 87 (106) | 30 (31) | 522 (620) | 184 (226) | 7952 (11744) | 1616/3390 | 0+0 |
| 4 | clear | 0 | 91 (100) | 159 (321) | 32 (65) | 57 (72) | 27 (28) | 361 (541) | 142 (248) | 5808 (14016) | 239/3390 | 0+0 |
| 4 | rain | 0 | 97 (112) | 238 (357) | 33 (67) | 85 (98) | 27 (28) | 483 (610) | 196 (266) | 9440 (15088) | 1028/3390 | 0+0 |
| 4 | snow | 0 | 105 (117) | 240 (360) | 32 (38) | 78 (90) | 27 (29) | 486 (604) | 197 (266) | 10016 (15328) | 1048/2971 | 0+0 |
| 5 | clear | 0 | 71 (84) | 261 (340) | 32 (91) | 50 (59) | 27 (29) | 444 (543) | 136 (170) | 5328 (7904) | 299/3390 | 0+0 |
| 5 | rain | 0 | 71 (84) | 261 (340) | 32 (92) | 50 (59) | 27 (29) | 444 (543) | 136 (170) | 5328 (7904) | 298/3390 | 0+0 |
| 5 | snow | 0 | 71 (84) | 261 (340) | 32 (92) | 50 (59) | 27 (29) | 444 (543) | 136 (170) | 5328 (7904) | 298/3390 | 0+0 |

At the median **14 of 15 rows pass** (round 4: 11); only Regal Ruin clear is over, at 545. The 95th is 541–650 on
every row (round 4: 581–715). Next in the plan: the racer pass in assembly (the 95th's racers reach 147), the clip
path in assembly, exact logic work (`UpdateRaceObjects`' ring scan, `FindNearestWaypoint`), then the console reading.

**DEV disc for the console (2026-11-29):** `gamedbg` (debug overlay), port `f4c2d773` (round 6: every row at or
under 526 at the median on the record), `MUSIC=full`, in `~/Files/Sonic R PS1 DEV (f4c2d773)/` (`SonicR.bin` +
`.cue`, `SHA256SUMS`). Sectors 0–11 carry `data/LICENSE.DAT` (subheaders and user data equal); it boots through
SCPH-101 with the full BIOS intro to the attract race (24,100 frames: `ds_boot.sh` 9 checks pass, 0 fail, the
emulator never frontmost). It replaces `1e8c1812` for the console test; the hardware checklist stays NOT RUN.

## WP3 — long runs and robustness (queued behind the host)

Planned, not run: the attract soak (30 minutes, the strip's marks), the disc read error injection, the pad/card
cases inside the soak, the guards (every trace run already reads the stack and guard words; a guard hit fails it),
and WP3.5's three-run gate above.

## WP4 — the regression suite (done 2026-12-09)

The workspace suite's scenarios (boot a stage, watch symbols) do not fit the port's harness, so
`PS1/tests/drivers/sonicr.py` runs the port's own commands and makes result records of them:
- **Ids:** `sonicr-twin`, `sonicr-dist` (the release image + no test or fault-hook symbol in its ELF: the release-inert
  check), `sonicr-log-NAME` for the 53 input logs and `attract`, `sonicr-log-menu_tour+S5|L3|D25|l3` (SR-005; `l3` is
  the proof run and must fail), `sonicr-redux-menu_tour` (SR-001/002), `sonicr-cards`.
- **Running:** `tests/run.py --port sonicr [--tier full] --no-host`. The quick tier is the twin, dist, five logs and
  one fault run; the full tier is everything.
- **Shadow:** `work/shadow/sonicr` (`sync_shadow`) with APFS clones of `build/ps1data`, `build/oracle` and
  `build/twin`, deleted at the end. The scripts that found the workspace as `../..` (`ds_boot.sh`, `headless.sh`,
  `card_bios.sh`, `full_sweep.sh`, `gdb_run.sh`) now also look one level up, so they run from the shadow.
- **Logs:** go through the new `tools/ps1/all_logs.sh`, one line a log. It waits for the shared DuckStation host
  (`SR_HOST_WAIT`) instead of failing when another session holds it.
- **Ledger:** SR-001..005 name their suite ids.

First results (2026-12-09):
- **Quick tier:** 8 / 8 PASS in 93 s.
- **Full tier:** 62 / 62 PASS in 982 s (16 min):
  - the twin;
  - dist inert;
  - the 53 logs and `attract` = the oracle on DuckStation SCPH-101;
  - the CD faults healed (`S5` 23 skips / 23 re-seeks, `L3` 33 / 33, `D25` 4 aborts / 4 retried runs);
  - the proof run `l3` failed as required;
  - `menu_tour` on PCSX-Redux PASS in 277 s;
  - the card cases PASS.
- **Pin mismatch:** the report notes nugget `65262fea` against the suite's pin `4d25a1ae`. That is the workspace's
  SDK state, not this port's.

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

## What P16 leaves (updated 2026-12-09)

1. **Speed (paused by the user, 2026-12-09, to resume later):** the 95th percentile is over 526 lines on 11 of 15
   rows (round 7). Exact work first, then the look ladder within D60 (the far distance a floor).
2. **The console: done 2026-12-10** — the whole checklist (items 1–12) PASS on a tester's SCPH-7001 (user), CD-R and
   PSIO, DEV disc `3cc32645`; the 30-minute attract and the reset during a load were among the items.
3. Done since the first list: the full sweep (round 7, all 15 rows), WP0's exact pass, the suite driver (WP4).

### Round 6 (2026-11-29): exact logic, the sweep at `c84b2bd`

The three logic steps above (ring index, waypoint index, ring windows) took Ruin clear's logic 98 → 67 and the CPU
545 → 516. **Every row is at or under 526 at the median now** (worst Ruin clear 516); at the 95th, 4 of 15 rows are
under (course 4 clear 522, course 5 524–525) and the rest 554–625, the world (309–363) and the racers (up to 147) the
largest stages there. Logic is 53–87 lines at the median. Next: the 95th — the clip path in assembly (plan phase 3)
and the racer pass (phase 2's assembly half).

| Course | Weather | Time | logic | world | racers | objects | HUD | CPU | GPU | words | late | drops |
|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| 1 | clear | 0 | 76 (85) | 267 (359) | 34 (41) | 43 (56) | 31 (32) | 458 (556) | 191 (223) | 9232 (11920) | 460/2891 | 0+0 |
| 1 | rain | 0 | 84 (93) | 203 (309) | 39 (75) | 62 (81) | 30 (32) | 401 (554) | 173 (227) | 6640 (11056) | 296/3390 | 0+0 |
| 1 | snow | 0 | 87 (98) | 233 (329) | 40 (77) | 67 (84) | 30 (32) | 463 (575) | 195 (241) | 8528 (11712) | 966/3390 | 0+0 |
| 2 | clear | 0 | 72 (80) | 243 (344) | 34 (140) | 42 (54) | 31 (32) | 434 (567) | 196 (246) | 9520 (13968) | 407/3390 | 0+0 |
| 2 | rain | 0 | 80 (88) | 224 (325) | 40 (105) | 67 (86) | 30 (32) | 450 (565) | 198 (246) | 9296 (13040) | 394/3390 | 0+0 |
| 2 | snow | 0 | 83 (92) | 170 (316) | 40 (84) | 63 (81) | 30 (32) | 392 (572) | 174 (244) | 6832 (13728) | 355/3390 | 0+0 |
| 3 | clear | 0 | 67 (76) | 281 (363) | 50 (147) | 72 (85) | 31 (32) | 516 (625) | 209 (271) | 10128 (15424) | 1469/3390 | 0+0 |
| 3 | rain | 0 | 78 (89) | 241 (325) | 40 (134) | 87 (111) | 30 (32) | 472 (622) | 178 (239) | 7616 (13584) | 867/3390 | 0+0 |
| 3 | snow | 0 | 80 (90) | 244 (312) | 40 (84) | 88 (107) | 30 (32) | 492 (588) | 184 (226) | 7952 (11744) | 901/3390 | 0+0 |
| 4 | clear | 0 | 66 (74) | 159 (322) | 33 (65) | 57 (72) | 27 (29) | 338 (522) | 142 (248) | 5808 (14016) | 150/3390 | 0+0 |
| 4 | rain | 0 | 77 (88) | 238 (357) | 33 (66) | 85 (98) | 27 (28) | 464 (591) | 196 (267) | 9440 (15088) | 778/3390 | 0+0 |
| 4 | snow | 0 | 82 (91) | 240 (360) | 32 (38) | 79 (90) | 28 (30) | 464 (584) | 197 (266) | 10016 (15328) | 808/2971 | 0+0 |
| 5 | clear | 0 | 53 (59) | 261 (340) | 32 (92) | 50 (59) | 27 (29) | 428 (524) | 136 (170) | 5328 (7904) | 162/3390 | 0+0 |
| 5 | rain | 0 | 53 (59) | 261 (340) | 32 (92) | 50 (59) | 27 (29) | 428 (525) | 136 (170) | 5328 (7904) | 159/3390 | 0+0 |
| 5 | snow | 0 | 53 (59) | 261 (340) | 32 (92) | 50 (59) | 27 (29) | 428 (525) | 136 (170) | 5328 (7904) | 159/3390 | 0+0 |

### Round 7 (2026-11-29): Options › Graphics › Frameskip (plan D64)

The user asked for a Frameskip option. It is opt-in and **Off by default**; D2's target (30 fps with every frame drawn)
is unchanged and every measurement runs with it Off.

- **Menu:** item 23 of the Graphics page (the PC's Resolution row, empty on the console) is Frameskip, Left / Right
  toggles it, the value is the page's own Off / On sprites (`screen_misc.c`, `SONICR_PS1_CONSOLE`).
- **Label:** `srconv/langlabel.py` builds it from the language's own label letters on OPT01 (ENG FRAMESKIP, FRE SAUT
  IMAGES, GER FRAMESKIP, ITA SALTO FRAME, SPA SALTO IMAGEN); ENG's condensed letters take explicit columns, its F and P
  are cut from E and R below the middle bar. The LANGUAGE labels it already built are byte-identical.
- **Saved:** `SONICR.INF` byte 33 (after the language in 32); an older save reads 0 = Off.
- **Runtime** (`demo.cpp`): a lag count adds the vertical blanks a race frame took over 2 (capped at 3); at 2 or more
  the scene resumes the fiber once more in the same frame, so one more logic tick runs and only its picture is drawn.
  Never during a file wait, a load, or a frame the test harness holds. Test key `SR_FSKIP=1` (`SRTEST/FSKIP.TXT`).
- **Evidence:** Ruin clear paced with `SR_FSKIP=1`: trace = oracle (4,852 rows), 3,600 drawn frames, 1,241 skipped,
  **2.001 vertical blanks a tick** (a first version that skipped on every late frame ran 1.675: too fast, replaced).
  The Graphics page in all five languages beside the PC's (scratch pictures, deleted). Twin PASS; the 36 logs on DuckStation all PASS
  (Frameskip Off, the default). Not run: a card round trip with the option On (byte 33 is console-only; the logs' save-block check covers the Off default).

### Round 7: the card notices in the debug overlay's font

The user asked for the memory-card notices in the debug overlay's font. The nine notices and the VS lobby text
(`ui/card.cpp`) now use the overlay's blocky 5×7 capitals (`tools/ps1/overlay_font.py`'s style and its own glyphs where
it has them), drawn the overlay's way: opaque GP0 60h rectangles from a minimum cover per glyph, no VRAM. Psyqo's
mig68000 8×16 font and its per-row runs are gone.

- **Font:** `tools/ps1/card_font.py` writes `ui/card_font.inc` (68 glyphs, 271 rectangles): A–Z, digits,
  `. , : ' ! ? - / %`, and 22 accented capitals (À Á Â Ä È É Ê Ë Ì Í Î Ï Ò Ó Ô Ö Ù Ú Û Ü Ñ Ç) in a 5×10 cell (accent
  in rows 0–1). Advance 6 px, line pitch 12, each line centred. The text is folded to upper case at run time
  (a–z, UTF-8 à–ÿ). `card.cpp` checks the table at compile time, as the overlay does. The overlay's own table is
  untouched.
- **Trap:** the notice's chain is linked head first, so it draws in reverse. A glyph's holes (last in the table) are
  emitted first; in table order every glyph with a hole came out as a solid block.
- **Size:** `card.o` 5,308 → 4,557 B; `FRONT.OVL` 96.6 KiB (P14: 97.6).
- **Evidence:**
  - console, DuckStation: the boot notice (English, the language file is read after the boot probe) and the VS lobby
    in Spanish (the accent path), `basic_idle` and `menu_vs` PASS; `card_cases.sh`, `card_pull_test.sh`, `card_roundtrip.sh` PASS;
  - host: all nine notices and the VS text in the five languages from the same table;
  - scratch pictures, deleted.

### Round 7: the clip path in assembly (speed plan phase 3)

`render/clip.S` `sr_clipCell` = world.cpp's `cell()` with `leaf`, `emitPoly`, `edgeSplit`, `project`, `cvMid` and
`cvClip`: the same decisions and arithmetic in the same order. `slowFace` still loads the corners in C and calls it.
What it saves: the face's flags, flat colour, CLUT, texture page and the frame's affine and fade limits stay in
s-registers for the whole face, the corners in a0–a3 for a whole cell, every corner word is read once where it is used,
and a projection's two halves stay in registers.

- **Switch:** `CLIP_ASM` (default = `WORLD_ASM`); `CLIP_ASM=0` keeps `cell()` under the assembly loops.
- **A/B:** `tools/ps1/world_ab.sh` gains `AB_CLIP` and `AB_TINT`:
  - `AB_CLIP=1` compares clip.S with `cell()` under hot.S;
  - `AB_CLIP=2 AB_TINT=2` does it under the C loops, where the test build's `SR_ALLCLIP` sends every face to the clip
    path (20 poses: 9,503 clip-path primitives, 20,509 cells against 2,793 fast faces).

  IDENTICAL in all four modes: default, `AB_CLIP=1` with tint 1, `AB_CLIP=2` with tint 2, and the first `AB_CLIP=1`
  with tint 2. The 36 logs PASS on DuckStation.
- **Measured** (paced DuckStation record, the same session, `CLIP_ASM=0` → 1):

  | Row | world | CPU |
  |---|---|---|
  | Ruin clear | 281 / 363 → 279 / 356 | 515 / 624 → 513 / 624 |
  | Course 1 clear | 267 / 360 → 263 / 356 | 458 / 556 → 454 / 551 |

  The course-1 lap bench (`world_sweep.sh`): clip 38 / 62 / 96 → 31 / 51 / 78 lines (its C side also carries the PERF
  cycle counters). Ruin's 95th CPU frames are the racers' (95th 147 lines), the next step.

### Round 7: the racers' limbs in assembly (speed plan phase 2b)

`render/racers_hot.S` `sr_racerLimb` does one limb's `transform`, `codes` and `limbFaces` (racers.cpp) with the
same decisions and arithmetic in the same order.

- **What it saves:**
  - Each vertex becomes one 8-byte record `{sxy, sz << 10 | code}`. It is written once, straight from the GTE's
    registers, and the codes are worked out while the next RTPT runs. The C path wrote xy and z to RAM, read them
    back for the codes, then read three or four of each again per face.
  - The records go in the scratchpad when the limb fits below the pass's stack: from `0x1F8000C0` up to the stack
    pointer minus the routine's 48-byte frame, which is about 70 records. Faces reference only their own limb's
    vertices, and limbs of up to 72 vertices hold about 70 % of the faces; a larger limb's records go in RAM
    (`s_rec`).
  - With `sz << 10 | code`, the AND / OR code tests are one instruction each. A face's depth is its records' words
    summed `>> (shift + 10)`: the codes add up to less than 1,024, so the result equals the C sum.
  - Back faces are tested with NCLIP (MAC0 = −cross).
- **Switch:** `RACERS_ASM` (default 1); `RACERS_ASM=0` builds racers.cpp's C reference.
- **A/B:** `tools/ps1/racers_ab.sh`.
  - Each log runs paced (`SR_PACED=2`) on both builds. The test kind folds every race frame's racer primitive words
    into `g_srRacerAb` (links relative to the buffer, because `s_prims` moves in `.bss` between the builds), with the
    frame, word and face counts and the world's words.
  - Result: IDENTICAL on 14 logs (courses 1–5, rain, reverse, tag, balloon, replay, characters 0 / 3 / 5 / 8), and
    their traces PASS.
- **Measured** (paced DuckStation record, `RACERS_ASM=0` → 1):

  | Row | racers median / 95th / worst |
  |---|---|
  | Ruin clear | 50 / 147 / 206 → 41 / 122 / 170 |
  | Course 1 clear | 34 / 41 / 219 → 27 / 33 / 182 |

  Logic and world are unchanged.

### Round 7: the object stage and the code layout (speed plan phases 5 and 6): measured, nothing kept

- **The objects' view rotation on the GTE** (`projectWH`, `corner`):
  - Built exactly. The C form is `((long long) m · d) >> 12` per row. Split as d = 4096 dh + dl, it is two MVMVAs:
    sf = 0 on dh and sf = 1 on dl, read from MAC1–3. The matrix is loaded once a pass; anything outside int16 takes
    the C form.
  - It ran on every object (`s_viewGte` = 1) and measured **0** on Ruin rain: objects 86 / 110 in both builds, CPU
    465 / 601. Reverted.
  - A paced profile (`SR_PACED=1 ps1_trace.sh --prof-scene`; the non-paced profile also counts the test kind's
    `XCHECK` and the HUD census, whose `DrawTexturedQuad` share is mostly the census) spreads the stage's time over
    the ring loop's box test, the footprint loop, `corner`'s first product and the four divides per billboard. There
    is no single loop to move into assembly.
- **The tooling stays:**
  - the test kind folds the objects' words into `g_srObjAb` next to the racers' `g_srRacerAb`;
  - `racers_ab.sh` compares both;
  - `AB_VAR=NAME` builds any switch at 1 against 0.
- **Code layout inside the hot block:** not built this round. The record has DuckStation's I-cache model on
  (D63, `SR_ICACHE=1`), and layout alone moves it by about ±5 lines (round 5), about the size of the gain a reorder
  could show. Round 6's `.text.hot` step was measured with the model off, so that 0 does not settle it. A reorder
  from the paced profile needs several sweeps per order to tell it from that noise, and stays open.


### Round 7 (2026-11-29): the sweep at `0ad601f`

`SR_SWEEP_TIMES=0 tools/ps1/full_sweep.sh`, paced on DuckStation SCPH-101; all 15 traces PASS and the twin PASSes.

- **What changed since round 6:** the clip path and the racers' limbs in assembly. Logic, objects and the HUD are as
  before.
- **Median:** every row is at or under 526, as in round 6, and each is 4–13 lines lower.
- **95th:** down 7–24 lines on every row. Four rows are at or under 526: course 4 clear 511, and course 5 at 506 in all
  three conditions. Regal Ruin clear is the heaviest, at 503 / 603.
- **Late frames** (CPU or GPU alone over 526) drop on every row; Ruin clear went from 1,469 to 1,177 of 3,390.

| Course | Weather | racers (round 6 → 7) | CPU round 6 | CPU round 7 | late frames |
|---:|---|---|---|---|---:|
| 1 | clear | 34 (41) → 27 (33) | 458 (556) | 447 (543) | 316/2891 |
| 1 | rain | 39 (75) → 31 (61) | 401 (554) | 395 (539) | 224/3390 |
| 1 | snow | 40 (77) → 32 (64) | 463 (575) | 453 (561) | 798/3390 |
| 2 | clear | 34 (140) → 27 (118) | 434 (567) | 423 (543) | 250/3390 |
| 2 | rain | 40 (105) → 32 (87) | 450 (565) | 441 (547) | 290/3390 |
| 2 | snow | 40 (84) → 32 (70) | 392 (572) | 381 (558) | 282/3390 |
| 3 | clear | 50 (147) → 41 (123) | 516 (625) | 503 (603) | 1177/3390 |
| 3 | rain | 40 (134) → 32 (114) | 472 (622) | 464 (602) | 728/3390 |
| 3 | snow | 40 (84) → 32 (71) | 492 (588) | 480 (572) | 665/3390 |
| 4 | clear | 33 (65) → 26 (54) | 338 (522) | 334 (511) | 125/3390 |
| 4 | rain | 33 (66) → 26 (54) | 464 (591) | 458 (581) | 703/3390 |
| 4 | snow | 32 (38) → 26 (31) | 464 (584) | 456 (577) | 685/2971 |
| 5 | clear | 32 (92) → 26 (75) | 428 (524) | 417 (506) | 89/3390 |
| 5 | rain | 32 (92) → 26 (75) | 428 (525) | 416 (506) | 88/3390 |
| 5 | snow | 32 (92) → 26 (75) | 428 (525) | 416 (506) | 88/3390 |

`make dist` OK. **DEV disc for the console:**

- **Build:** `gamedbg` (the debug overlay), port `0ad601fb`, `MUSIC=full`.
- **Where:** `~/Files/Sonic R PS1 DEV (0ad601fb)/` (`SonicR.bin` + `.cue`, `SHA256SUMS`).
- **License:** sectors 0–11 carry `data/LICENSE.DAT` (subheaders and user data equal).
- **Boot:** through SCPH-101 with the full BIOS intro (24,100 frames: `ds_boot.sh` 9 checks pass, 0 fail, the
  emulator never frontmost).

It replaces `f4c2d773` for the console test; the hardware checklist stays NOT RUN.

### Frameskip On by default (the user, 2026-11-29; plan D64 amended)

- **Default:** the game kinds start with Options › Graphics › Frameskip **On** (`g_srFrameskip = 1`). The test kinds
  still start Off, so the record, the sweep and the traces measure every frame drawn; `SR_FSKIP=1` turns it on there.
- **Saved:** `SONICR.INF` byte 33 now reads 2 = Off and anything else = On, so an older file's 0 becomes On, while a
  player's Off is kept.
- **Checks:** twin PASS, the 36 logs PASS on DuckStation, `card_roundtrip.sh` and `card_cases.sh` PASS.
- **Unchanged:** 30 fps with every frame drawn stays the target of record.

**DEV disc with Frameskip On (2026-11-29):**

- **Build:** `gamedbg`, port `8c1e5242`, `MUSIC=full`.
- **Where:** `~/Files/Sonic R PS1 DEV (8c1e5242)/` (`SonicR.bin` + `.cue`, `SHA256SUMS`).
- **License:** sectors 0–11 carry `data/LICENSE.DAT`.
- **Boot:** SCPH-101, 24,100 frames, `ds_boot.sh` 9 pass / 0 fail; `g_srFrameskip` = 1 in RAM at the end.

It replaces `0ad601fb` for the console test.

## WP-HW1 (2026-12-09): CD reads on a real console (plan D69, ledger SR-005)

**The report (a tester's console, a fat SCPH-7001; CD-R burned at 1x–16x and the PSIO, no memory card):** red screens `Front: check failed:
UI/FRONT.PAK` (leaving Resort Island's results), `Front: CRC: OPT01` (entering Options), `Front: CRC: SCHAR00`
(entering Single Player), and a freeze in the first load toward the SEGA logo almost every boot. Every emulator run
passed.

**Cause (psx-spx `cdromdrive.md`, "Incoming Data / Buffer Overrun Timings", "Sector Buffer"):** a console's drive does
not queue sectors. A data ready served more than one sector period late (6.7 ms at double speed) is followed by the
newest sector; the ones between are skipped with no error flag. The read (psyqo's action, copied in WP3.5) stored
whatever came next, so a file came in shifted: the packs' CRCs caught it (the red screens), and the PC game files,
which carry no CRC, were read wrong and hung a load (the freezes). The burn speed cannot matter, and the PSIO keeps the
console's own CD controller, which is why it fails the same way. Proof on DuckStation, which models the skip:
`SR_CD_TEST="l 3"` (every third run's data ready served about 3 sector periods late, the header check off = the read
before the fix) hangs `menu_tour` after 13 reads, in the game's character files (`BIN/OBJECTS/*/…_H*.BIN`); the same
stalls with the check on (`"L 3"`): 33 sectors skipped, 33 re-seeks, the run = the oracle.

What delays the interrupt on a console is not known yet: nothing in `source/ps1` keeps interrupts off for long, and
DuckStation's largest gap between two data readies is 110 lines (one sector period). The disc below measures it.

**Fix (`platform/cdread.cpp`):**
- Mode `0xA0` (double speed, 924h-byte sectors): 3 words of header + subheader by DMA, the sector's MSF against the
  expected sector; the expected one's 2048 bytes by DMA to the destination, an earlier one dropped, a later one (a
  skip) pauses the drive and seeks the expected sector again (at most 16 a run, then the run fails and
  `game/cdfile.cpp` retries it, up to 6 times).
- After the Data Request, a bounded wait for DRQSTS (psx-spx: RDDATA is valid only then; psyqo does not wait).
- Every wait has a bound (`docs/ports/rsdk-common/40`): a read the drive leaves silent is aborted with a Pause after
  3 s plus 1.2 frames a sector, the run ends false and is retried; no answer to that either stops the game with
  "CD: the drive does not answer". The CD audio's stop before a read: counted after 3 s, a stop screen after 8 s.
  DataEnd during a read and out-of-turn answers are counted and ignored (psyqo's base aborts on them).
  `platform/irq_guard.cpp` drains a response whenever no action is registered (psyqo clears its action pointer before
  the queued completion zeroes the state).
- Packs, the UI directories, `FILES.TBL` and `FRONT.OVL` (now followed by its CRC-32, `tools/ps1/mkdisc.sh`) are
  read again from the disc on a failed check (the 4-sector cache emptied first, `sr_cdInvalidate`), up to 3 times.
- Counters `platform/cdstat.h`: the debug overlay's fifth line `CD S E G` (`gamedbg`), two orange lines under every
  stop screen's message, and a `CD reads:` line in `ps1_trace.sh`'s summary, which fails a run that has CD trouble
  without an injected fault.
- Test hooks (test kinds only): `SR_CD_TEST="S N"` (a skip), `"L N"` (a late data ready), `"D N"` (a swallowed
  answer: the abort), `"l N"` (L with the check off: must fail).

**Checks (2026-12-09):**
- All 54 logs PASS on DuckStation SCPH-101: 6,771 read runs, 132,159 sectors, 0 skips / re-seeks / failures, largest
  gap 110–111 lines (one sector period is 105).
- Faults on `menu_tour`, each = the oracle: `"S 5"` 23 skips / 23 re-seeks; `"L 3"` 33 / 33; `"D 25"` 4 aborts /
  4 retried runs. `"l 3"` (the check off) hangs, as the console did.
- PCSX-Redux `menu_tour` PASS (118 runs, 0 skips; it reports 101 late data readies, largest gap 3,158 lines, but
  queues every sector, so nothing is lost there).
- `make -C source/ps1 twin` PASS, `card_cases.sh` PASS, `make dist` (`06031aa6da185fbd`) and `ds_boot.sh` PASS, the
  game kind through SCPH-101 with no card PASS (it waits on the no-card notice).
- Memory: `game` image end `0x8011ae08`, 366.5 KiB heap at 2 MiB (P15b's record: 368.8 KiB at `9bfb4d6`).

**Console:** NOT RUN. The DEV disc below adds checklist item 12 (no card, then with one).

**DEV disc for the console test (2026-12-09):**
- **Build:** `gamedbg`, port `3cc32645`, `MUSIC=full`; the overlay's fifth line is the CD line.
- **Where:** `~/Files/Sonic R PS1 DEV (3cc32645)/` (`SonicR.bin` + `.cue`, `SHA256SUMS`).
- **License:** sectors 0–11 carry `data/LICENSE.DAT`.
- **Boot:** SCPH-101, 22,844 frames, `ds_boot.sh` 9 pass / 0 fail.

It replaces `8c1e5242` for the console test.

**Console result (2026-12-10, the user, from the tester):**
- **Console:** a fat SCPH-7001, with DEV disc `3cc32645`.
- **CD reads:** "works flawless" on CD-R and on the PSIO — no CRC red screen and no freeze. The symptoms of 2026-12-09
  (FRONT.PAK, OPT01, SCHAR00, the first load) are gone. SR-005 is verified on a console.
- **PSIO music:** silent. This is a known PSIO limit: it plays CD audio only from an image with a `.cu2` sheet (the
  PSIO's own format, made from the `.cue` with the community `cue2cu2` tool), not from the `.cue` alone. It is not
  the port: on the CD-R the music plays.
- **Items 1–11 (the user, 2026-12-10):** validated on real hardware with the same disc. These are the boot, menus,
  courses, weather, music, effects, save and reload, 30 minutes of attract, pad and reset, and two-player split
  screen. The whole console checklist passes (WP6).
- **Not reported:** the `CD S E G` numbers. Whether the drive skipped sectors there, and how late the interrupt was,
  is not known.
- **Which consoles (the user, 2026-12-10):** the problem shows only on the aged laser of the tester's fat console. The
  user's PSone, with a newer drive, never had it, with the builds before the fix too. So a worn laser that is slow to
  deliver sectors (late data ready, then skipped sectors) is the likely console-side cause; the fix covers it and
  changes nothing on a drive that reads cleanly.
