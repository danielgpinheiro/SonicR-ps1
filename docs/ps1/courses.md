# The five courses on the console (P12)

Status: P12 in progress: WP0 census and WP1 Radical City done (2026-11-23), WP2 Reactive Factory, WP3 Regal Ruin and WP4 Radiant Emerald done (2026-11-25); WP5 report next. Brief: `PS1/docs/ports/sonic-r/execution/p12-remaining-courses.md`.

This document lists every per-course rule of the game (`g_trackId` / `TRACK_*` branches in `source/sdl/src`) and
where the console stands on each, then each course's data, memory and music. The course reports fill the rows
marked *P12* as their work packages close.

Course numbers are the game's `g_trackId`: 1 Resort Island, 2 Radical City, 3 Regal Ruin, 4 Reactive Factory,
5 Radiant Emerald. Trap: the binary's tables index 3 = Factory, 4 = Ruin in places (`track_anim_init.c`, `save.c`,
`hud_full.c` minimap, `track_surface_ai.c`); the decompilation un-crosses them, and the converter follows the
decompilation.

## The rules, classified

**Logic** (the logs cover them: every `race_courseN` log equals the oracle on DuckStation SCPH-101 and the twin):
`physics_main.c`, `physics_small.c`, `ground_collision.c`, `player_init.c`, `player_movement.c`,
`player_camera.c` (camera and the Factory's sound cooldown), `camera_per_track.c`, `race_setup.c`,
`race_update.c`, `race_timing.c`, `track_init.c` (lap thresholds), `track_anim_init.c` (hide lists, tokens, pickup
shadow tables, collectibles), `track_surface_ai.c`, `init.c` (`UpdateWeather`, `UpdateTrackWorld_*`,
`AnimateTrackObjects_*`: their state is logic, their drawing below), `main.c` / `frame_logic.c` (Emerald's
checkpoint and timing gates), `save.c`, `ghost.c`, `track_load.c` / `track_per_level.c` (file names, tails).

**Drawing the console does:**

| Rule | Game | Console |
|---|---|---|
| Track and decoration colours: texel + colour − 128 (`ADD_SIGNED`) | `render_track_d3d.c` | modulate by colours baked for the GPU from each vertex's own texels (D41, `tools/ps1/srconv/txm.py`; `sr_course.c` `sr_courseTint` moves them by the weather through TXMT) |
| Weather tint of the course and racers (not on Emerald) | `render_helpers.c:917`, `model_load.c` | `sr_course.c`, `racers.c:141`, `render/weather.cpp:26` |
| Emerald: random vertex colours at load, the Random() draws kept | `track_geometry.c:189 / 421 / 582` | `track_geometry.c` (draws), `render/world.cpp` `bind` (colours) |
| Emerald: every vertex in front of the camera recoloured each frame from the sine table and three moving phases | `render_track_internal.h` `TrackEmeraldRecolourObject`, `screen_misc.c` (phases) | `render/world.cpp` `emeraldColours` after each transform (P12 WP4, D49) |
| Emerald: sparkles at the racers | `weather.c` `TickEmeraldParticles` | the general particle loop (`game/objects.c`): every one on a page the console holds (WP4 census) |
| Emerald: horizon shifted by `g_parallaxExtraX / 2` | `sky_render.c` | `render/world.cpp:1981` |
| Emerald: no ground grid, no key mask, one sky | `track_load.c`, `sky_render.c:142` | `sr_course.c:262`, converter (no GRID) |
| Rain-day rainbow on the parallax (courses 1–4) | `track_load.c` `CompositeRainbowOnParallax` | build time, `srconv/tex.py` `RAINBOW_ANGLE` |
| Pickup shadows (courses 1–4) | `hud_full.c:2215` | `game/objects.c:476` |
| Ground particles, snow gate (not on Emerald) | `hud_full.c`, `weather.c:903` | `game/objects.c:408 / 485` |
| Texture animations (flags, water, screens, belts: every course) | `track_anim_init.c` `RegisterAnimPolygons`, `animation.c` `TickAnimation` / `ApplyAnimationOffsets` | frames copied over the cells in VRAM when a step changes (P12b, plan D42: `tools/ps1/srconv/texanim.py`, `game/sr_course.c` `sr_courseTexAnim`); frames cut to fit VRAM (Ruin 1 of 8, Factory 1 of 16 / 2 / 4 / 8) |
| Factory smoke: particles drawn from course page 3 (FACT03 / FAC_S_03) | `weather.c` `TickFactoryParticles` | the frames on the course's atlas pages, found through the pack's SPRT section (P12 WP2, D47; `game/objects.c` `courseSprite`) |
| Factory: two moving emerald shadows | `hud_full.c:2193` `DrawMovingPickupShadow` | an integer port that saves and restores the height query's globals (`game/objects.c` `movingShadow`) |
| Ruin: start-line flags textured with the random gradient strips | `track_anim_init.c` `InitAnimRuin`, `sky_gradient.c` `GenerateSkyGradientTpage` | Gouraud pieces cut at the strips' edges from the pack's GRDF and the strips' corner colours (P12 WP3, D48; `game/objects.c` `gradPieces`) |
| Rotating decorations the game moves (Factory's emeralds, the bobbing boxes) | `camera_per_track.c` `AnimateTrackObjects_*`, obj[8..10] | culled and lean-tested at the live pivot (`render/world.cpp`, after `cullBits`; D47) |
| Per-course minimap centre and scale | `hud_full.c:1800` | not drawn (the PC's minimap is off by default; P13 if wanted) |

**Drawing the console lacks:** nothing left from the census (WP4 closed the last two rows). The minimap stays a P13
choice, and the known look gaps are in each course's section (water tone, the ribbon behind a bank).

## Per course

| Course | Pack (arena 559,104 B since P12c) | Texture slots / 22 | CLUT16 used / free | TXMT entries | Heap peak, reserve (D31) | Music (CD track) |
|---|---:|---:|---|---:|---|---|
| 1 Resort Island | 501,760 (impostors) | 12 | 275 / 197 | 224 (cap) | 211 KiB, 10.4 % | P10 map |
| 2 Radical City | 557,056 (full) | 11 | 181 / 291 | 224 (cap) | 211 KiB, 10.4 % | P10 map |
| 3 Regal Ruin | 559,104 (full) | 12 | 165 / 291 | 224 (cap) | 211 KiB, 10.4 % | P10 map |
| 4 Reactive Factory | 546,816 | 11 | 195 / 277 | 224 (cap) | 255 KiB, 8.2 % | P10 map |
| 5 Radiant Emerald | 409,600 | 6 | 90 / 414 | none (own colours) | 255 KiB, 8.2 % | P10 map |

Every variant (normal, snow) plans without overlap (`srconv vram --map`).

Reserve column: P12 WP2's (unchanged by WP3) (the release heap room 423.4 KiB after the ghost cap, D43, the 546 KiB arena, D44, and WP2's code: the image grew one 2 KiB step).

## Ring doors (P12c, plan D44)

Every course has doors that open for 20 or 50 rings. The logic opens them (`CollectibleCollision`); the drawing is
`AnimateTrackGeometry` moving the door faces' UVs on the extra page (three steps to the open picture, then the ring
sign blinking). The console does it by switching each door face's texture reference
(`tools/ps1/srconv/doors.py`, pack sections `DOOR` / `DORF`, `game/sr_course.c` `sr_courseDoors`), from the game's
own state every frame: a new race shows them closed again.

| Course | Groups (rings: item) | Faces | Open pictures in VRAM (`DOOR_LEVELS`) | Step error, mean |
|---|---|---:|---|---:|
| 1 Resort Island | 20: 0, 50: 1 (the Emerald door) | 52 | 8-bit | 0.51 / 0.97 |
| 2 Radical City | 50: 0, 20: 1, 20: 2 | 56 | 4-bit | 1.20 |
| 3 Regal Ruin | 50: 0, 20: 1 | 42 | at the depth their error asks | 0.67 |
| 4 Reactive Factory | 50: 0, 50: 1, 20: 2 | 35 | 4-bit | 1.20 |
| 5 Radiant Emerald | 50: 0, 50: 1 | 42 | at the depth their error asks | 0.78 |

The converter takes the first level that keeps every texture-animation frame of D42 (none is cut on any course);
every course keeps all three opening steps. Details: `p12c-report.md`.

## Choices

- **Impostor pages only on `IMPOSTOR_COURSES`** (course 1). Courses 2–5 record camera paths for
  `impostor.py report` (P16's numbers) but carry no impostor sections: CRS3.PAK already fills the course arena, and
  impostors are off by default (D23).
- **D41, colours baked for the GPU** (`look.md`, `tools/ps1/srconv/txm.py`): the PC adds the vertex colour to the
  texel (− 128); the GPU multiplies. The converter bakes each vertex's GPU colour for the clear-weather tint from the
  texels of its own faces; the console moves it at load by the weather's shift through its decoration's T or its part's
  (a part keeps two, road and rails apart; the vertex's bit 15 picks the second) and by T(normal) / T(snow) on the
  snow textures. The T table holds at most 224 entries of 3 bytes per variant
  (TXMT); each part (`Part.txm`: two, low and high byte), decoration (`Deco.flags` bits 8–15) and strip face (`StripFace.txm`) holds its
  index, so the packs grow by the table alone (at most 1,348 B) and CRS3.PAK still fits.

## Radical City (WP1, 2026-11-23)

**Look.** Before D41 the course came out dark and grey beside the game's own frame: the PC adds the vertex colour
to the texel, and Radical City's colours sit far from 128, where a product and a sum part most (saturation, mean
over the frame: game 148, console 117). Whole-frame colour error, mean |log(console / game)| over the 12 log rows:

| Build | Clear | Rain (@1-0 / @1-2) | Snow (@2-0 / @2-2) |
|---|---:|---:|---:|
| P09 (one mean texel per part) | 0.170 | 0.133 | 0.041 |
| one fitted T per part | 0.134 | 0.084 | 0.034 |
| baked per vertex, two T per part (D41) | 0.107 | 0.069 | 0.029 |

Saturation is now about 135. The clear-weather times of day (`@0-0..3`, three rows each) look right. Steps taken
and dropped on the way: a plain mean T darkened clipped rows (500, 1400): least squares against the PC's clamped
add replaced it; a grid quantiser left one T level per octave: weighted k-means replaced it; flat strip faces with
their own T made patches: they take their part's; road and rails pooled in one T turned the rails magenta: the
colours are baked per vertex, and the snow ratio then turned the rails pink: each part keeps two entries (bit 15).
**Known gap:** the near snow rail is red +10, green −12 against the game (console [125, 138, 156], game
[115, 150, 163]); cause not verified.

**Racers on the start grid.** The 3D passes dropped 327 racer faces (frames 128–152, five racers in view with the
HUD's full share reserved). The HUD is now built before the world and the 3D passes get what it leaves
(`render/hud.cpp` `hudWords()`, exact; `demo.cpp`): 0 faces dropped on the course log, its conditions and
race_course1.

**Fit.** CRS2.PAK 557,056 B (the arena exactly), TXMT 224 entries; `srconv check` and `srconv vram --map` clean for
both variants. Heap peak 210 KiB (253 KiB in the perf build, which holds the 43 KB counter buffer).

**Cost (for P16, D33; no gate).** `SR_LOOK="far flat imp water" ps1_perf.sh race_course2`, lines per frame,
median / 95th / worst: CPU 655 / 903 / 1,086, GPU 209 / 293 / 338, world 336 / 437 / 541; prim words up to 23,392
of 23,424. Resort Island at the same build: CPU 630 / 788 / 1,043. Camera path `CAM2.BIN`: `impostor.py report 2`
finds 242 candidates, 74 whole-decoration faces in view a frame (95th 162), one slot covering 49 %; no impostor
pages (above).

**Parity.** race_course2 on DuckStation SCPH-101 plain and at @1-0, @1-2, @2-0, @2-2; race_course1 again; the twin
over every log and Radical City's 12 conditions; then every log and the attract demos on DuckStation with the final build (`--ds`, 21 + 1 PASS) and the twin
(`twin_suite.sh` PASS). race_course2 on PCSX-Redux is still to run: another session held the emulator at the end of
WP1 (the change is drawing only; DuckStation SCPH-101 is the timing of record). `make dist` passes.

**Music.** `cdacheck.py` PASS on race_course2: tracks [2, 5, 3, 7, 4, 21], no read cut the music, longest start
68 vertical blanks (median 8).

## Reactive Factory (WP2, 2026-11-25)

**Smoke (D47).** `TickFactoryParticles` spawns two puffs a frame from course page 3 (FACT03.RAW, FAC_S_03.RAW on
snow): 64 particles, 12 frames of 32 × 32 at u = 64 + 32 (f mod 6), v = 128 + 32 (f / 6), half blended (flags bit
0x10). The console had no copy of that page and skipped them. The frames are grey on key green with at most 16
colours, so the converter now packs each frame as its own 4-bit atlas cell (`srconv/course.py` `SPRITES`, exact),
and the course pack carries a new section, SPRT (format 12: page, u, v, size, texture reference). The particle loop
(`game/objects.c` `courseSprite`) finds the frame by containment and draws it from the atlas with its CLUT. `srconv
check` samples every texel of the 12 frames through the planned VRAM: mean error 0.00, transparency equal; it fails
a texture reference past TREF (the first build's bug: the SPRT list was made after TREF was packed). On the log:
1,314–1,358 particles drawn a frame from the course page, none left on a missing page.

**Moving emerald shadows.** `DrawPickupShadows` draws the two emeralds' shadows (objects 777 and 781, the emeralds
the game moves) with `DrawMovingPickupShadow`, which queries the ground height under them. The console's
`movingShadow` is an integer port of it (angles with `sr_atan2Steps`, the game's row maths, its depth, far and
back-face tests) and saves and restores the five globals `QueryTerrainHeight` writes, so the logic sees nothing: the
logs stay equal. On the log they show 41–45 frames, at most 4 pixels wide (far from the camera). Known difference,
P08's rule for every shadow: the PC blends at alpha 0xC0 (about a quarter of the background shows), the console
half blends.

**Rotating decorations the game moves.** The clear-weather log stopped at row 1,116 (`world: a lean-path bucket
outside the ordering table`: a decoration quad at bucket 0). The game moves the pivots (obj[8..10]) of some
rotating decorations: Factory's emeralds travel the course, and the bobbing boxes move a little. The renderer drew
them at the live pivot but culled them, and chose the lean loops, at the pack's pivot. An emerald next to the eye
was taken as a far, lean-safe object. Each frame the renderer now tests again, at the live pivot, every rotating
decoration whose pivot has moved (a 96-entry list made at bind, `World::m_rot`; Factory has 66, the most). A
test-only record (`g_srTestBadBucket`, printed by `ps1_trace.sh`) names the bucket and the caller when the check
fires.

**Look.** Sweep over the 12 conditions at rows 500, 1,390 and 2,475 against the game's own frame (`ps1_shots.sh
--ref`), colour error as for Radical City (mean |log| of the frame's mean colour, crop 250 × 190):

| Time of day | Clear | Rain | Snow |
|---|---:|---:|---:|
| 0 | 0.095 | 0.028 | 0.023 |
| 1 | 0.040 | 0.021 | 0.012 |
| 2 | 0.095 | 0.028 | 0.023 |
| 3 | 0.136 | 0.045 | 0.046 |

The clear rows over the lake (500, 1,390) carry the difference: the water is more orange than the game's in the
day and darker at night. This is P09's water rule (`look.md` §3), shared with every course, and left for P16's look
pass. The smoke puffs match the game's in place and shape (row 1,390, the steam pipe).

**Fit.** CRS4.PAK 546,816 B (arena 559,104), 462 texture references, CLUT16 195 / 277; `srconv vram --map` clean,
both variants.

**Cost (for P16, D33; no gate).** `SR_LOOK="far flat imp water" ps1_perf.sh race_course4`, lines per frame,
median / 95th / worst: CPU 695 / 828 / 1,107, GPU 212 / 285 / 349, world 319 / 452 / 501, objects 103 / 115 / 133
(the smoke); prim words up to 23,408 of 23,424; no racer face or world object dropped.

**Parity.** race_course4 on DuckStation SCPH-101 at all 12 conditions and on PCSX-Redux; all 22 logs on
DuckStation (`--ds`) and the twin (`twin_suite.sh`) PASS; `make dist` passes. The debug test kind
(`gametestdbg`, with the test kind's counters) is the tightest build: race_course4 1.8 KiB of heap free at its
lowest, race_course5 26.8; both run to their end. The game kinds have 51.6 KiB more.

**Music.** `cdacheck.py` PASS on race_course4: tracks [2, 5, 3, 9, 4, 21], no read cut the music, longest start
67 vertical blanks (median 9).

## Regal Ruin (WP3, 2026-11-25)

**Start-line flags (D48).** `InitAnimRuin` points two decorations (137 and 346: game objects 0x31D and 0x3EE, one
double-sided triangle each) at the gradient strips `GenerateSkyGradientTpage` paints at load: the eight 16-texel
strips at v 240–254 of a page the game fills with random colours each race (the speed-pad ribbon's, P12d D45). No
file holds them, so the console drew the file's own UVs: a pale pennant. The converter now writes the faces' slot UVs
in a new pack section, GRDF (format 13: decoration, vertex, u, v and the vertex's file colour; `Deco.flags` bit 1 =
"drawn from GRDF", the world skips it), from `srconv/course.py` `GRAD_FACES` (A: (0,256) (32,248) (0,240); B: (80,256)
(48,248) (80,240)); `srconv check` compares it with the file. Each frame `game/objects.c` `gradPieces` cuts each
triangle at the strips' edges (u = 16 k) in texture space, gives every piece's corner the strip's colour at its UV
(bilinear, from `g_srTrailGrad`, the corner colours P12d keeps) plus the PC's ADD_SIGNED with the vertex colour and
the weather's add (`sr_courseTintAdd`) − 128, and draws the piece as an opaque Gouraud polygon (`SR_BLEND_GOURAUD`,
GP0 38h; at most 8 pieces a frame, `SR_GRAD_PIECES`). The strip's colour now matches the game's flags on every
condition; `ps1_trace.sh` fails race_course3 when no piece is drawn (proven by disabling the drawing).

**Look.** Sweep over the 12 conditions at rows 150, 1,400 and 3,000 against the game's own frame, colour error as
for Radical City:

| Time of day | Clear | Rain | Snow |
|---|---:|---:|---:|
| 0 | 0.077 | 0.097 | 0.048 |
| 1 | 0.054 | 0.062 | 0.039 |
| 2 | 0.077 | 0.097 | 0.048 |
| 3 | 0.075 | 0.087 | 0.041 |

Two frames carry most of it:
- Rain, row 1,400 (0.167): the water's tint, P09's rule (`look.md` §3), as on Factory; P16's look pass.
- Clear, row 3,000 (0.157): the speed-pad ribbon shows through the bank in front of it. D45 sorts the ribbon at
  half its nearest depth, and this bank sorts less than about 100 units in front of it. A bounded pull (256, 128,
  64, 0) fixes this frame only by bringing back the ribbon's steps on Radical City (rows 1,750 and 3,175), which
  the user rejected in P12d. D45 stays; the case is a known gap for P16 (`gateTrail`'s comment).

**Fit.** CRS3.PAK is still 559,104 B: GRDF adds 72 B and the pack still fills the arena exactly.
`srconv vram --map` is clean on both variants. The release image ends at 1,074.6 KiB with 423.4 KiB of heap room
(unchanged).

**Cost (for P16, D33; no gate).** `SR_LOOK="far flat imp water" ps1_perf.sh race_course3`, lines per frame
(median / 95th / worst):

| Part | Median / 95th / worst |
|---|---|
| CPU | 794 / 958 / 1,212 |
| GPU | 234 / 295 / 362 |
| World | 372 / 451 (median / 95th) |
| Racers | 125 / 304 (median / 95th) |
| Objects | 101 / 115 (median / 95th) |

Prim words reach 21,456 at most, and no racer face or world object is dropped.

**Parity.** race_course3 on DuckStation SCPH-101 at all 12 conditions and on PCSX-Redux (414 flag pieces drawn);
all 22 logs on DuckStation (`--ds`, 392 pieces on race_course3) and the twin (`twin_suite.sh --build`: the twin reads
the packs, so a format change needs it rebuilt) PASS; `make dist` passes. Debug test kind (`gametestdbg`), heap free
at its lowest: race_course3 99.7 KiB, race_course4 29.7, race_course5 24.7; all run to their end.

**Music.** `cdacheck.py` PASS on race_course3: tracks [2, 5, 3, 8, 4, 21], no read cut the music, longest start
67 vertical blanks (median 9).

## Radiant Emerald (WP4, 2026-11-25)

**Colours (D49).** The game overwrites the colour of every vertex of every object it draws, each frame
(`TrackEmeraldRecolourObject`, inline in `RenderTrackD3D` between an object's transform and its faces). Each channel's
byte is c = ((sin[(pos + phase) & 0xFFF] << 6) + 0x100020) >> 13 = 128 + sin / 128, with sin up to ±16,383, so c
covers the full 0–255 range. Red uses x, green y and blue z. The three phases move by 0x4D, 0xB6 and 0x73 a frame
(`screen_misc.c`), and the result is drawn ADD_SIGNED. On screen this is large, smooth fields of colour drifting
along the course. The console drew its own random load colours instead: per-vertex rainbow noise, a colour error of
0.532 against the game's frame.

`render/world.cpp` `emeraldColours` now recolours each drawn part, decoration and decoration piece right after its
transform:
- **Table.** A 256-step table of the game's sine (256 B, built at bind) gives the 5-bit colour c >> 3. The GPU
  modulates, which is exact for a mid-grey texel; a table step moves the colour by at most 3 of 255.
- **Index.** The game's vertex position plus the phase. Part vertices are in world axes in the pack. Decoration
  vertices are relative to their pivot, while the game made them world positions at load (`InitTrackObjectModes`,
  local + pivot); the first build forgot the pivot, and a ribbon came out green where the game's is red.
- **Only vertices in front of the camera** (the transform's depth > 0), as the game does. The game near-clips faces,
  so a face crossing the camera's plane shows the colours its vertices behind had when last in front. Vertices never
  yet seen keep load colours, three draws each from the renderer's own generator, as before.

Colour error at rows 500, 2,000 and 4,000 (the course has one condition): 0.327 / 0.699 / 0.571 → 0.102 / 0.329 /
0.166 (mean 0.532 → 0.199). In the pictures, the road, the bowl and the ribbons take the game's colours. Most of
row 2,000's remainder is the far arch, which shows dimmer on the console.

**Particles.** `TickEmeraldParticles` seeds one sparkle a frame at a racer (64 live, 14 frames each). The general
particle loop draws them from MISC00 / MISC01, with 0 particles on a page the console lacks over the log.

**Fit.** CRS5.PAK is unchanged (409,600 B), and the table takes 256 B of `.bss`. For the debug test kind, see Parity.

**Cost (for P16, D33; no gate).** `SR_LOOK="far flat imp water" ps1_perf.sh race_course5`, lines per frame
(median / 95th / worst):

| | Before | With D49 |
|---|---|---|
| World | 263 / 323 / 361 | 322 / 401 / 452 |
| CPU | 559 / 733 / 1,415 | 620 / 803 / 1,480 |
| GPU | 143 / 194 / 237 | 143 / 194 / 237 |

Prim words reach 14,720 at most, and nothing is dropped. The double-sided strips do not make this the worst course:
Regal Ruin's CPU is 794 / 958. The recolour loop is about 33 instructions and six loads a vertex. A P16 lever was
measured and not taken: recolouring alternate vertices on alternate frames (a colour lag of one frame, under one
5-bit step) gives world 295 / 365 (−27 / −36 lines).

**Parity.** All 22 logs on DuckStation SCPH-101 (`--ds`) and the twin PASS; `make dist` passes. Drawing only: the logs
saw nothing. Debug test kind (`gametestdbg`), heap free at the lowest point: race_course5 24.4 KiB, menu_credits 8.3.
race_course5 on PCSX-Redux is still to run: two other sessions held the emulator.

**Music.** `cdacheck.py` PASS on race_course5: tracks [2, 5, 3, 11, 4, 21], no read cut the music, longest start
68 vertical blanks (median 8).
