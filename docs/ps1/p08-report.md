# P08 report — first playable race on Resort Island

Status: done 2026-11-19, playable without the 30 fps gate (plan D32: 30 fps moves to a later speed phase); WP0–WP8
(port `0b7c7fb` … this report's commit).
Scope: brief `PS1/docs/ports/sonic-r/execution/p08-first-playable-race.md`, plan
`PS1/docs/ports/sonic-r/77-sonic-r-ps1-port-plan.md` (D17, D31), the P08 plan of 2026-11-18.

The console draws the race from the game's own state, in the game's order:
- sky, water, ground grid, track and decorations: P05's world renderer at the game's camera, 60 % far;
- the racers: racer packs drawn on the GTE;
- rings, item effects, particles and shadows;
- the 2D HUD, from the game's own layout code;
- the fade iris.

The game's logic is unchanged: every input log still gives the oracle's trace.

## Exit gate

| Check (brief) | Result |
|---|---|
| Playable race from the start grid to the results | met (WP8) |
| Trace parity with drawing, both emulators, 2 MiB | met: 12 logs on each |
| Pictures | met: 12 rows, described (WP8) |
| 30 fps, every frame within two vertical blanks | **not met**: CPU 625 / 782 median / 95th of 526 at 60 % far. The user moved it to a later speed phase (D32, WP7) |
| Memory against D31 | met: 9.7 % / 7.5 % counted as D31 does (WP7, `docs/ps1/memory-map.md` § P08) |
| Retail BIOS | met: the game kind races in the attract demos on SCPH-101 |
| Release inert | met (WP8) |

## Simplifications (D17: simplified, never removed)

- MISC01 (effects) as a 4-bit page with a CLUT per 64 × 64 cell: mean 1.38, worst cell p99 11.8 steps.
- The ground LOD page 4-bit, a CLUT per cell: mean 0.13–0.64, worst cell p99 7.1.
- ICON00 at 8 bits.
- The HUD's ICON01 regions at 16 colours each: the 24 × 24 heads and the results digits are the weakest, about
  2–2.8 steps mean.
- The fade iris's outer ring pulled to a third: the same black on screen.
- The PC's fog fade is not drawn: P09's look work.
- Racer lighting at 15 bits (D19).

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

### WP7 — fit and pace (measurement; the speed work moved to a later phase)

**Measurement.** `tools/ps1/ps1_perf.sh NAME` runs a log paced on DuckStation SCPH-101. Each scene frame runs one
game tick and draws it; the previous frame's GPU work is waited out first; the trace is still checked against the
oracle. The per-race-frame records (`g_srPerfRec`, test kinds) become `build/ps1/perf_NAME.csv`:
- lines of logic, world, racers, objects and HUD;
- the GPU tail;
- primitive words;
- the faces and objects dropped.

The summary counts a frame as late when its CPU work, or its GPU tail alone, passes 526 lines: the game overlaps
the GPU's frame N with the CPU's frame N + 1, and the paced run doesn't. `SR_LOOK="far flat imp"` sets the world's
look switches for a run. `ps1_trace.sh --prof-scene` samples the drawing side of race frames, and a sampler bucket
is now split between the functions it holds.

**race_course1, the default look (60 % far)** — lines of 64 µs, a 30 fps frame = 526:

| Part | Median | 95th | Note |
|---|---|---|---|
| logic | 140 | 150 | includes the test layer, about 11 lines (`sr_crc32`, `oracle_trace_tick`) |
| world | 316 | 421 | as P05's lap (308 / 412) |
| racers | 52 | 293 | 52 while only Sonic is near; about 300 on the start grid and the results |
| objects | 53 | 68 | |
| HUD | 37 | 38 | was 65: the test kind's census is off in paced runs, and the ICON01 region search is memoised |
| CPU | 625 | 782 | in the race proper (frames 200–3000): 623 / 728, 2,423 of 2,800 frames late |
| GPU tail | 198 | 248 | fits |

**The look ladder in the same frame** (CPU median / 95th over the whole run):

| far / flat / impostors | world | CPU |
|---|---|---|
| 60 / off / off (default) | 316 / 421 | 625 / 782 |
| 50 / off / off | 284 / 375 | 580 / 728 |
| 50 / off / 40 | 281 / 369 | 575 / 724 |
| 60 / 50 / off | 306 / 406 | 616 / 774 |
| 50 / 50 / 40 | 273 / 357 | 568 / 720 |
| 40 / off / off | 249 / 327 | 546 / 644 |
| 40 / 50 / 40 | 242 / 317 | 538 / 634 |
| 30 / off / off | 218 / 285 | 512 / 591 |

No look option closes the gap. The world's cost is mostly fixed (the ground grid, the backdrop, the near track),
not distance.

**Exact work done:**
- HUD: the memoised region search, and the census off in paced runs.
- Racers: a per-limb face function with whole-word face loads (pack sections are 4-aligned), per-vertex
  out-codes, and the tint as three 32-entry tables. 288 → 293 at the 95th: no gain, but the same faces are drawn,
  and the code is the base for assembly later.

**Primitive buffers and memory.** The buffers went from 20,480 to 23,424 words each. The start grid's worst frame
now uses 22,752 and drops nothing (81 frames dropped racer faces before, up to 227 in one frame). Three
behaviour-free levers paid for them: the bench's lap records out of the game kinds, the disc scan's queue on the
course arena, and the sampler's histogram on the heap. The reserve in `docs/ps1/memory-map.md` § P08, counted as
D31 counts it (the front end an overlay):
- courses 1–3: 9.7 %;
- courses 4–5: 7.5 %;
- about 6.7 % once the SPU / CD buffers are real. That is where the ghost cap becomes the lever (P09 / P10).

No memory stop.

**Stop and the user's answer (2026-11-19).** The frame stop came up: over two vertical blanks, and the measured
look options can't close it. The user chose to close P08 as playable, with 30 fps as its own later phase (as G2's
speed options were), with these as its inputs:
- the exact work this report lists (logic: `UpdateRaceObjects` 22 %, `roundPack` 11 %, `sr_isqrt64` 7 % of the
  logic; the world's fixed passes; objects; HUD);
- then the look ladder above.

P08 records its late frames rather than meeting the 30 fps gate.

### WP8 — parity, playability, pictures, retail BIOS

| Check | Result |
|---|---|
| Trace parity with drawing running | **all 12 logs PASS** on the DuckStation host (SCPH-101) and on PCSX-Redux (OpenBIOS): every 8-row CRC and the sound log equal; heap peak 270.6 KiB (race 5, gametest) |
| Shared code | `make -C source/ps1 twin` PASS (twin = oracle on every log) |
| Playable | race_course1 driven by its pad script in the paced, drawing kind (`ps1_perf.sh`) from the start grid to the results, the trace equal to the oracle's to the last row; 30 fps not met (WP7, D32) |
| Pictures | 12 rows of race_course1 beside `srconv preview` at the recorded camera (60, 150, 215, 400, 800, 1200, 1600, 2000, 2400, 2800, 3086, 3200): world matching the preview at every row; the racers, rings counter, timer, lap times, placings and course map in place; READY at 150, the start at 215, water splashes at 1200 / 1600 / 2800, the finish with the iris closing at 3086, CONGRATULATIONS 1ST with the finishers' heads at 3200; no object or face dropped in any (scratch only, deleted) |
| Retail BIOS | the game kind (no test layer) boots through SCPH-101 on the windowless DuckStation host. Idle, the title times out and the attract demos are drawn: Resort Island, Radical City, Regal Ruin; 4,057 race frames in 24,000 vertical blanks, the iris and LOADING between them |
| Test hooks | the game kind has none: the paced records, read log, load records, census, shot holds and sampler are `SR_TEST` only (the load records moved there in WP8) |
| Release kind | the P05 bench EXE (two same-length worktrees at `ee99549` and this commit, one forced stamp): it changes only in P08's renderer and pack work (`World::draw` / `drawGrid` for format 9's 4-bit LOD page, `sr_packCheckRead` and its padding check, the racer section table); no test symbol in it |

The game kind no longer draws the build stamp and pad word over a race frame (they stay on the other frames).

## Open items

- **30 fps** (plan D32): a later speed phase, inputs in WP7.
- **The ghost cap** (D31): the deciding memory lever once the sound buffers are real (P09 / P10).
- The replay "R", the time-attack checkpoint pictures, the results screen and the menus come with their phases.
- Effects on course pages 0 / 3, Reactive Factory's emerald shadows, racer face UV animation, racer near clipping.
- Load levers (above): a racer pack's three reads (header, whole sectors, tail) are mostly drive latency, about
  8 vertical blanks each; merging them needs up to 2 KiB more heap a pack or a reordered load (later, with the
  front end's overlay); the preview-vs-console camera mismatch seen at race_course1 row 600 (the console view is
  right, the preview's differs).
