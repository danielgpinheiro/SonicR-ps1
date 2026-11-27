# Two-player split screen: the feasibility study (P15)

Status: P15 WP1, measured 2026-11-27; the verdict is the cut (plan D58, report [p15-report.md](p15-report.md)).
Scope: the two-view cost on a stock PS1 and the look the reductions would need.

## What the original does

- The PC's split screen keeps its full far distance; the HUD loop only records it (`g_farClipFullScreenF`) for the
  grid LOD. The **Dreamcast** port is the one that cuts it: `hud_full.c`'s `SONICR_DC` block reduces the far clip
  to **0.7×** per viewport, with the note that 3/4 was hand-tuned, *1/2 was locked at 30 fps but unplayable*.
  `render_grid_d3d.c`'s `GRID_SS_*` switches exist for a split-screen ground LOD but are compiled **off**.
- Each viewport has its own camera block (`g_viewportConfigArray`, 0xC8 bytes each), its own clip rectangle
  (`g_viewportArray`, 21 ints each: the horizontal split is the default, top half / bottom half) and the same
  projection scale (the halves are squashed vertically, not a narrower field of view).
- Two humans add geometry, not course data: a second camera, a second HUD, the same racers seen twice.

## The console's budget

A 30 Hz frame is 526 raster lines on the timing of record (DuckStation SCPH-101, P12). The measured single-player
frames (P12, `SR_LOOK="far flat imp water"`):

| Course | CPU median / 95th / worst (lines) |
|---|---|
| 1 Resort Island | 630 / 788 / 1,043 |
| 2 Radical City | 655 / 903 / 1,086 |
| 3 Regal Ruin | 794 / 958 / 1,212 |
| 4 Reactive Factory | 695 / 828 / 1,107 |
| 5 Radiant Emerald | 620 / 803 / 1,480 |

The renderer's own lap, measured at the user's far distance (D18, the game's level 2 = 60 %) and its neighbours
(P05/P05b/P05c, Resort Island bench, median / 95th / worst):

| Far | Lines |
|---|---|
| 60 % (the shipped look) | 308 / 412 / 558 |
| 50 % | 268 / 366 / 530 |
| 50 % + flat past 50 % | 260 / 353 / 526 |

The split screen's own far, if it copies the Dreamcast's 0.7 × the single-player far, is **42 %**: the curve gives
about **240 / 330** a view (40 lines per 10 % of far between the measured points).

## The estimate

Conservative lower bound for the lightest course (Resort Island), splitting the frame into the world (the measured
renderer lap) and everything else (the game's logic — 144 lines at the median, measured per tick — the sound, the
HUD, the racers and objects):

| Part | One view | Two views |
|---|---|---|
| The world at 42 % far | 240 / 330 | 480 / 660 |
| Racers, objects, HUD, logic, sound (once + the second view's racers/HUD) | 390 | ~470 |
| **Frame** | **630** (P12) | **~950 / ~1,130** |

Even counting **only** the two worlds plus the single-player frame's non-world share (630 − 308 = 322) the frame is
**802 / 982**: 1.5–1.9× the 526-line budget. The heaviest course (Ruin, 794) is worse: ~1,100 / ~1,300.

To bring two views inside the budget the world's share would have to fall to about 100 lines a view — a far
distance near **10–15 %**, a sixth of D18's level 2 and far below the 50 % the user reserved as the *last* step
(D18). The game's look would be gone. That is the brief's "above the frame by more than the ladder can recover":
the ladder's remaining steps (flat textures nearer, no weather particles in split screen) were measured at −6 to
−70 lines in total (P05 report §ladder), not 300.

## Memory

Two views need their own ordering tables and their own primitives in flight (the GPU reads a submitted chain while
the CPU builds the next frame, so the two views' prims cannot share one buffer):

| Item | One view | Two views |
|---|---|---|
| Ordering tables (1,024 buckets × 4 B × 2 frame buffers) | 8 KiB | 16 KiB |
| Primitive buffers (world peak 14,485 of 20,480 words, P05d; the racers/objects/HUD region 2,944) | 2 × 23,424 words = 183 KiB | about +78 KiB (a second world and HUD region, both frame buffers) |

P14 left 143.6 KiB of game-kind room (7.0 %, D31). The split screen's own structures alone would take about
**86 KiB** of it, leaving ~58 KiB (2.8 %) — under D31's ~7 % floor, which sends the levers back to the user (P12b's
precedent).

## Verdict

The two-player split screen does not fit: at the 0.7 far the Dreamcast needed (which the PS1 would have to better)
the lightest course is about 1.5× the frame at the median and ~1.9× at the 95th, and the RAM the second view needs
breaks the 7 % reserve. Making it fit would need a far distance below D18's floor by a factor of four, i.e. the
game's look. P15 therefore closes with the cut (plan D58): the two-player mode is not offered, and the attract's
Factory demo (the dataset's only 2P demo) draws its first player's view.
