# Two-player split screen: the feasibility study (P15)

Status: P15 WP1, measured 2026-11-27; cut in P15 (plan D58, report [p15-report.md](p15-report.md)); **re-opened
2026-11-29 as P15b (plan D65–D68, report [p15b-report.md](p15b-report.md))**.
Scope: the two-view cost on a stock PS1 and the look the reductions would need.

## What the original does

- The PC's split screen keeps its full far distance; the HUD loop only records it (`g_farClipFullScreenF`) for the
  grid LOD. The **Dreamcast** port is the one that cuts it: `hud_full.c`'s `SONICR_DC` block reduces the far clip
  to **0.7×** per viewport, with the note that 3/4 was hand-tuned, *1/2 was locked at 30 fps but unplayable*.
  `render_grid_d3d.c`'s `GRID_SS_*` switches exist for a split-screen ground LOD but are compiled **off**.
- Each viewport has its own camera block (`g_viewportConfigArray`, 0xC8 bytes each), its own clip rectangle
  (`g_viewportArray`, 21 ints each: `g_splitScreenMode` defaults to `1` = vertical side-by-side in `init.c:149`, and
  Options › Game toggles `0` = horizontal top/bottom vs `1` = vertical) and the same projection scale
  (`g_dispProjScaleX`/`g_dispProjScaleY`), so **the halves crop the field of view rather than squashing it** (audited
  in P15b WP0).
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

## To re-open (answered 2026-11-29 — P15b, plan D65–D68)

**Answered by the user on 2026-11-29 (plan D65–D68, [p15b-report.md](p15b-report.md)):** two-player split screen is
re-opened under three mode-only permissions (single player unchanged): (1) a 20 fps drawn floor (3 vertical blanks =
789 lines) with 30 Hz exact logic via D64 frameskip forced on in two-player (D66); (2) a far distance below D60's 60 %
floor in two-player only, chosen per course by measurement (D68); (3) other visual simplifications as needed. RAM
shrinks by sharing one primitive buffer per frame parity with per-view caps (D67: only a second ordering-table range is
added, ~8 KiB instead of ~86 KiB).

**What exists and is reusable.** The game's 2P screens, their menu logic and `menu_vs` (the oracle's, tested); each
viewport's camera block (`g_viewportConfigArray`, 0xC8 bytes); the data's only 2P demo (Factory, frames 11,032–14,092)
and `gameCamera`'s re-selection of viewport 0 for it; the renderer's far/LOD switches per view (`SR_LOOK`'s pattern).
The release reads pad 1 only (`sr_consolePadBits`, `platform_poll_gamepads` returns 0 slots) — a second pad is a
poll-side change, not a game one.

**The three decisions, in order.**

1. **The look**: a far distance per view. The Dreamcast's split far (0.7 × the single-player, = 42 % of the PC's)
   measures ~950 / ~1,130 lines against the 526 frame on the *lightest* course (the two worlds alone 802); fitting it
   at 30 fps wants 10–15 % far (a sixth of D18's level 2, below the 50 % the user reserved as the last step) *plus*
   the world's fixed-cost work of P16 WP0. A user-approved look here is the gate.
2. **The RAM**: the second view's ordering table and primitives in flight need ~86 KiB; P14 left 143.6 KiB of room
   (7.0 %) and the split would leave ~58 KiB (2.8 %), under D31's ~7 % floor. The levers are the user's (D31): the
   ghost cap (D43), the course arena's slack, the prim buffers' parity count, or a raised floor for this mode.
3. **The frame's growth**: the per-view prim buffers and OTs (two more tables, ~8 KiB) and the second HUD; measure
   with `ps1_perf.sh` at the chosen far before committing to the mode.

**The engineering sketch** (once 1–3 are answered): draw the world, racers, objects and HUD once per viewport with
that viewport's camera block and clip rectangle (the renderer already takes a camera; the clip rectangle is
`SetViewportClipRect`'s per-viewport geometry, already used by the game's own HUD code); split the far/fog per view;
poll pad 2 and feed the game's second input slot (the menu's join flow exists and `menu_vs` proves it); keep the
trace rule (drawing changes nothing in the game's state — `menu_vs` stays the oracle). The attract's Factory demo keeps
drawing player 1's view (one view is all the release shows).
