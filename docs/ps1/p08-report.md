# P08 report — first playable race on Resort Island

Status: in progress 2026-11-19: WP0–WP6 done (port `0b7c7fb` … `9ef63d8`); WP7 (fit and pace) and WP8 (parity,
playability, report) to come.
Scope: brief `PS1/docs/ports/sonic-r/execution/p08-first-playable-race.md`, plan
`PS1/docs/ports/sonic-r/77-sonic-r-ps1-port-plan.md` (D17, D31), the P08 plan of 2026-11-18.

The console draws the race from the game's own state, in the game's order:
- sky, water, ground grid, track and decorations: P05's world renderer at the game's camera, 60 % far;
- the racers: racer packs drawn on the GTE;
- rings, item effects, particles and shadows;
- the 2D HUD, from the game's own layout code;
- the fade iris.

The game's logic is unchanged: every input log still gives the oracle's trace.

## A correction to read first

Until `9ef63d8` the gametest kind did not draw during trace runs. The scene's fiber loops waited on psyqo's
`getFrameCount()`, which is latched once a frame, so the whole log ran inside the first `frame()`; only a held shot
(`ps1_shots.sh`) left that loop and drew. The commits of WP0–WP5 that say "all 11 logs PASS with drawing on" proved
parity with the drawing code linked, not run. Since `9ef63d8` trace runs draw (race_course1: 1,020 race frames drawn
in the run), and all 12 logs PASS with drawing running (WP6 below).

## Work packages

### WP0 / WP1 — draw seam, memory levers, the world from the game's camera (`0b7c7fb`)

- The console's `RenderHUD` stand-in runs `SrFrameLogic()` and marks a race frame ready. The scene then draws it
  from the game's globals: `World::draw` at the live camera, 60 % of the PC far distance.
- At a course load, the texture and sky packs go into VRAM, then the course pack is bound (`sr_course.c`).
- D31 memory levers:
  - the racers' PC vertex and face stores go to a sink under `SR_NODRAW` (328 KiB);
  - fiber stack 8 KiB, main stack 8 KiB;
  - 2 KiB placeholder arenas;
  - two primitive buffers.

### WP2 / WP3 — racer packs and racers on the GTE (`fb81930`)

- `srconv chars` writes one pack per racer (CHR0–9.PAK):
  - 16-bit vertices;
  - faces in the game's slot order;
  - 32-direction lighting at 15 bits (D19);
  - animation frames as 12-bit fields.

  They are read back byte for byte against the source. Five racers take 198.5 KiB (budget 300).
- SHR.PAK holds PLAYER00 / 01 as 8-bit pages in VRAM row 1.
- Per frame:
  - the game's integer culls and the body and bone matrices;
  - one GTE rotation-translation and RTPT per limb;
  - the game's far-limb LOD and back-face rules.

### WP4 — objects (`f0705b1` `8f4dbf2` `5fbf2f6` `f6bbadd` `1584759` `14eea49`)

- Rings, ring chasers, collect effects, the 64 particles, the racers' shadows, pickup shadows and footprints: one
  four-corner quad each (`game/objects.c`, `render/objects.cpp`).
- MISC00 is an 8-bit shared page.
- MISC01 is a 4-bit shared page with a CLUT per 64 × 64 cell: mean 1.38, worst cell p99 11.8 steps (D17
  simplification).
- Decorations follow their objects: taken items are hidden, and rotating parts use their live angles.

### WP5 — HUD (`a3163f7`, `14916a3`; `docs/ps1/hud-layout.md`)

- `hud_full.c`'s 2D functions run as they are. The console's `DrawTexturedQuad` maps the game's pages and halves
  the coordinates, and the quads are drawn as GPU sprites in the nearest bucket.
- ICON00 is a shared 8-bit page (16 colours lose mean 1.5–3, p99 6–11 steps). To make room, the ground LOD page
  went 4-bit with a CLUT per cell: mean 0.13–0.64, worst cell p99 7.1. Pack format 9.
- The ICON01 composite, as the PC builds it, becomes a 4-bit atlas of 62 regions with a CLUT each. The weakest
  regions are the 24 × 24 heads and the results digits, about 2–2.8 steps mean (D17).
- The ground particles (water splashes, leaves) read the atlas's splash regions.
- The test layer's input script went from 16 to 8 bytes a run: race 5's heap peak fell from 281.2 to 270.6 KiB.

### WP6 — race flow, iris, loading (`4252407` `8ba819b` `9ef63d8`)

**Fade iris.** `RenderFadeOverlay` runs as it is. Its outer ring (2,000 PC pixels out) is pulled to a third, which
is still off screen, so the GPU's coordinate and size limits hold and the screen shows the same black. 1,216
primitive words are kept for the HUD and the iris; the start grid's racers had filled the buffer and the closed
iris was lost.

**Flow, checked in pictures** (`ps1_shots.sh race_course1 60,150,195,215,3086,3098,3200,3345`, scratch only):

| Row | What shows |
|---|---|
| 60 | intro camera |
| 150 / 195 / 215 | READY / SET / GO, with confetti |
| 3086 | the finish |
| 3098 | black under the closed iris |
| 3200 | the post-race "CONGRATULATIONS 1ST" with the finishers' heads |
| 3345 | the closing iris (an oval, as the game draws it) |

**Pause.** The new log `basic_pause` (start at frames 1300 and 1400: paused at rows 549–648) shows the pause box
over the race with the timer held.

**The live counter.** See the correction above.

**VRAM copies from the fiber.** With frames drawn during loads, `sr_consoleVramUpload` calling psyqo's blocking
waits on the fiber hung the attract run at its second course load (the vblank IRQ ended up masked). The fiber now
hands each copy to the scene (`gameVramService`) and waits as for a CD read.

**Loading.** The game kinds' other frames (loads, and the front end until its phase) are black. A load longer than
a quarter second shows LOADING and its seconds. The PC shows nothing either: its screen fades to black and loads.

**Load times** (DuckStation SCPH-101, its 2× drive; gametest's read log `g_srCdLog`):

| Load | Time | Main reads |
|---|---|---|
| boot to the title (the game's init) | 11.9 s | 40 sound effects and 10 character headers, one small read each (8–11 vblanks) |
| front end | 4.8 s | OPTION3.BIN in 22 reads of 4 sectors: 2.9 s |
| **menu to start line** (Resort Island) | **8.7 s** | SHR.PAK 1.37 s (first course only), TEX1N 1.40, SKY 0.37, CRS1 1.75, five racer packs 0.4 each |
| attract demo course loads | 7.5–9 s | the same, without SHR.PAK |

The big packs already stream at the drive's 2× rate (CRS1: 244 sectors in 105 vblanks), so about 5 s of the 8.7 s
is transfer. Exact levers, not done yet:
- each racer pack in one read instead of three (about 1.3 s);
- SHR.PAK at boot;
- a larger sector cache for the front end's small reads (RAM cost).

**Parity with drawing running.** All 12 logs PASS on DuckStation SCPH-101 (`ps1_trace.sh --ds`). The heap peaks at
270.6 of 283.0 KiB (race 5), and the main stack keeps at least 3,504 B free. `make -C source/ps1 twin` PASS.

## Open items (so far)

- **Primitive buffer at the start grid.** The intro and start-grid frames need about 25,000 words (world 11,600,
  racers 7,700, plus about 500 dropped faces) against 20,480 a buffer, so racer faces are dropped there. WP7 sizes
  the buffers from the whole race's need against the D31 reserve.
- The replay "R", the time-attack checkpoint pictures, the results screen and the menus come with their phases.
- Effects on course pages 0 / 3, Reactive Factory's emerald shadows, racer face UV animation, racer near clipping.
- Load levers (above); the preview-vs-console camera mismatch seen at race_course1 row 600 (the console view is
  right, the preview's differs).
