# P12 report: the remaining courses

Status: done 2026-11-25 (fully autonomous after WP1, which the user approved and then asked to continue).
Brief: `PS1/docs/ports/sonic-r/execution/p12-remaining-courses.md`. Plan decisions: D41, D47, D48, D49 (and, in the
P12b–P12e rounds between the work packages, D39, D40, D42–D46). Per course, with the tables and pictures' findings:
`courses.md`.

## Result

Radical City, Reactive Factory, Regal Ruin and Radiant Emerald now convert, fit, draw every per-course rule of the
game and match the oracle on the console, like Resort Island after P09. Holding 30 fps is not met on any course; it
stays P16's (D33), and each course's cost is recorded for it.

| WP | Course | What the console lacked, and the fix | Decision | Port |
|---|---|---|---|---|
| 0 | all | census of every `g_trackId` rule (`courses.md` "The rules, classified") | — | — |
| 1 | Radical City | dark, grey colours (the PC adds, the GPU multiplies): colours baked for the GPU per vertex, TXMT; racers on the start grid get the HUD's unused prim share | D41 | `8144287` |
| 2 | Reactive Factory | the smoke (course page 3) and the moving emerald shadows; a renderer stop on moved rotating decorations | D47 | `e073b44` |
| 3 | Regal Ruin | start-line flags textured with the random gradient strips: Gouraud pieces from pack section GRDF | D48 | `9046808` |
| 4 | Radiant Emerald | per-vertex random noise instead of the game's moving sine colours: recoloured after each transform | D49 | `c99650a` |

## Numbers

Colour error: the frame's mean colour against the game's own frame (`ps1_shots.sh --ref`), mean |log| over RGB.

| Course | Colour error (conditions) | CPU lines, median / 95th / worst | GPU median / 95th | Pack (arena 559,104 B) | Music (CD tracks) |
|---|---|---|---|---:|---|
| 1 Resort Island | (P09) | 630 / 788 / 1,043 (WP1 build) | — | 501,760 | P10 |
| 2 Radical City | clear 0.107, rain 0.069, snow 0.029 | 655 / 903 / 1,086 | 209 / 293 | 557,056 | [2, 5, 3, 7, 4, 21] |
| 3 Regal Ruin | clear 0.054–0.077, rain 0.062–0.097, snow 0.039–0.048 | 794 / 958 / 1,212 | 234 / 295 | 559,104 | [2, 5, 3, 8, 4, 21] |
| 4 Reactive Factory | clear 0.040–0.136, rain 0.021–0.045, snow 0.012–0.046 | 695 / 828 / 1,107 | 212 / 285 | 546,816 | [2, 5, 3, 9, 4, 21] |
| 5 Radiant Emerald | 0.532 → 0.199 (one condition) | 620 / 803 / 1,480 | 143 / 194 | 409,600 | [2, 5, 3, 11, 4, 21] |

CPU and GPU are from `SR_LOOK="far flat imp water" ps1_perf.sh race_courseN` on DuckStation SCPH-101 (the timing of
record; a frame of two vertical blanks = 526 lines). Every course passes 526 lines at the median: P16's work (D33).
No racer face or world object is dropped on any course's log.

## Verification (the brief's table)

| Check | Evidence |
|---|---|
| Converts, deterministic | `srconv.py all --twice` (96 packs and banks, 100 s): every course and texture pack hashes the same before and after; `srconv check` PASS (logic data byte for byte, texels, mask bits, limits) |
| Fits | every course and variant: `srconv vram --map` clean; packs above; heap free at the lowest point of each course's log on the tightest build (`gametestdbg`): race_course1 101.6 KiB, race_course2 96.8, race_course3 99.4, race_course4 29.4, race_course5 24.4, menu_credits 8.3 (the front end's lowest); every log runs to its end |
| Looks right | each course's rows beside the game's own frame (`courses.md`), described there; pictures deleted after the numbers were taken |
| 30 fps | **not met** (D33, P16): the CSVs' medians above |
| Parity | every log equal to the oracle (trace, sound log, menu log) on DuckStation SCPH-101 after each WP: all 22 logs PASS after WP3 and again after WP4; the twin (`twin_suite.sh`) PASS; each course's log on PCSX-Redux PASS (race_course2 and race_course5 run at the end, when the emulator was free; 3 and 4 in their WPs) |
| Conditions | Radical City, Reactive Factory and Regal Ruin at all 12 weather × time combinations, three rows each (tables in `courses.md`); Emerald has one |
| No regressions | Resort Island's logs (`race_course1`, `_door`, `_rain`, `_snow`, `replay_course1`, `attract`) in every all-log run |

**Licensed disc** (the `gamedbg` kind, with the debug overlay; port `c99650ab`): `~/Files/Sonic R PS1 DEV (c99650ab)/`
(`SonicR.bin` + `.cue`, `SHA256SUMS`; image `8fc5f58a…`).
- Sectors 0–11 carry `data/LICENSE.DAT` (subheaders and user data equal). Beyond them it differs from the
  unlicensed master only in the directories' recording seconds (mkpsxiso stamps the time).
- It boots through SCPH-101 with the full BIOS intro to the attract race: 19 checks pass, 0 fail, no CRC, stack or
  guard fault.
- `ds_boot.sh` PASSes at 24,060 frames. At 24,000 and 24,030 its last-frame sample falls on one of the attract race's
  slow frames (3 vertical blanks), as noted in P12c.

## Known gaps (for P16 and later)

- **Water tone** (P09's rule, `look.md` §3): the lake on Factory and Ruin's rain rows sit furthest from the game.
- **Speed-pad ribbon behind a bank** (D45): on Regal Ruin row 3,000 the ribbon shows through a bank less than about
  100 units in front of it; every bounded sort pull brings back the ribbon steps the user rejected in P12d.
- **Radical City's near snow rail**: red +10, green −12 against the game; cause not verified.
- **Emerald's far arch** looks dimmer than the game's at the 60 % far distance.
- **30 fps** on every course (D33). Measured levers kept for P16: plan 77 §6 (Emerald's half-rate recolour −27 / −36
  world lines among them).

## Process notes

- A pack format change needs the twin rebuilt (`twin_suite.sh --build`): the twin reads the packs, and a stale one
  fails with status 4 (`SR_PK_MAGIC`).
- Colours compare as the frame's mean over a crop (WP1's metric), never per pixel: edges and the HUD give 0.6 and more.
- Two reading mistakes cost a round each and are now in the code's comments: the game moves rotating decorations'
  pivots (Factory), and the game's decoration vertices are world positions after load (Emerald).
