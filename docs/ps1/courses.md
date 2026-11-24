# The five courses on the console (P12)

Status: P12 in progress (2026-11-23): WP0 census and WP1 Radical City done; WP2–WP4 next. Brief: `PS1/docs/ports/sonic-r/execution/p12-remaining-courses.md`.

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
| Emerald: random vertex colours at load, the Random() draws kept | `track_geometry.c:189 / 421 / 582` | `track_geometry.c` (draws), `render/world.cpp:1582` (colours) |
| Emerald: horizon shifted by `g_parallaxExtraX / 2` | `sky_render.c` | `render/world.cpp:1981` |
| Emerald: no ground grid, no key mask, one sky | `track_load.c`, `sky_render.c:142` | `sr_course.c:262`, converter (no GRID) |
| Rain-day rainbow on the parallax (courses 1–4) | `track_load.c` `CompositeRainbowOnParallax` | build time, `srconv/tex.py` `RAINBOW_ANGLE` |
| Pickup shadows (courses 1–4) | `hud_full.c:2215` | `game/objects.c:476` |
| Ground particles, snow gate (not on Emerald) | `hud_full.c`, `weather.c:903` | `game/objects.c:408 / 485` |
| Texture animations (flags, water, screens, belts: every course) | `track_anim_init.c` `RegisterAnimPolygons`, `animation.c` `TickAnimation` / `ApplyAnimationOffsets` | frames copied over the cells in VRAM when a step changes (P12b, plan D42: `tools/ps1/srconv/texanim.py`, `game/sr_course.c` `sr_courseTexAnim`); frames cut to fit VRAM (Ruin 1 of 8, Factory 1 of 16 / 2 / 4 / 8) |
| Per-course minimap centre and scale | `hud_full.c:1800` | not drawn (the PC's minimap is off by default; P13 if wanted) |

**Drawing the console lacks** (the course work packages):

| Course | Rule | Game | Plan |
|---|---|---|---|
| 4 Factory | particles on course page 3 (smoke) | `weather.c` `TickFactoryParticles` | WP2: draw from the course page |
| 4 Factory | two moving emerald shadows | `hud_full.c:2193` | WP2: a height query that writes no game state |
| 5 Emerald | per-frame sine colours of every visible vertex | `render_helpers.c:505`, `TrackEmeraldRecolourObject` | WP4 |
| 5 Emerald | particles | `weather.c` `TickEmeraldParticles` | WP4: census |

## Per course

| Course | Pack (arena 559,104 B since P12c) | Texture slots / 22 | CLUT16 used / free | TXMT entries | Heap peak, reserve (D31) | Music (CD track) |
|---|---:|---:|---|---:|---|---|
| 1 Resort Island | 501,760 (impostors) | 12 | 275 / 197 | 224 (cap) | 211 KiB, 10.5 % | P10 map |
| 2 Radical City | 557,056 (full) | 11 | 181 / 291 | 224 (cap) | 211 KiB, 10.5 % | P10 map |
| 3 Regal Ruin | 559,104 (full) | 12 | 165 / 291 | 224 (cap) | 211 KiB, 10.5 % | P10 map |
| 4 Reactive Factory | 546,816 | 11 | 177 / 295 | 224 (cap) | 255 KiB, 8.3 % | P10 map |
| 5 Radiant Emerald | 409,600 | 6 | 90 / 414 | none (own colours) | 255 KiB, 8.3 % | P10 map |

Every variant (normal, snow) plans without overlap (`srconv vram --map`).

Reserve column: P12c's (the release heap room 425.4 KiB after the ghost cap, D43, and the 546 KiB arena, D44).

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
