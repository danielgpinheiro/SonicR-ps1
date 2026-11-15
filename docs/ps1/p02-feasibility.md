# P02 — census and feasibility (input to gate G1)

Date: 2026-11-15. Everything here is a **host** measurement (MEASURED: counted by a tool on the user's data or by
the oracle on a recorded race) or INFERRED (a measured count multiplied by a cost figure of
`PS1/docs/3d/00-hardware/budgets.md`). Nothing is a console measurement; the console answer is P05 (gate G2).

## 1. Verdict

**Go, with the cuts listed in §8.** The game is a Saturn-sized scene that the PC version draws much further than
a PlayStation can: at the PC far distance no view fits. At the game's own middle draw-distance setting (about
60 % of the PC far distance), without the PC water-reflection mesh and with a lean world loop, the worst recorded
view of every course is at 60–73 % of the CPU budget and 81–101 % of the GPU budget if every face were a
Gouraud-textured quad (42–66 % if flat-textured): tight on the GPU, workable, and with three reserve steps left
(50 % far, flat-textured faces where the baked colours are even, simpler racers when far). VRAM fits with
32–212 thousand pixels free. RAM fits only with three memory cuts; without them the total is 131 KiB over 2 MiB.

## 2. Course geometry (MEASURED: `tools/ps1/census.py`)

| Course | Track parts | Part quads (max per part) | Part vertices | Decorations | Decoration faces | Decoration vertices | Pages used |
|---|---:|---:|---:|---:|---:|---:|---:|
| Resort Island | 390 | 3,879 (18) | 8,538 | 218 | 747 tris + 6,976 quads | 12,893 | 7 |
| Radical City | 692 | 6,110 (13) | 13,604 | 324 | 90 tris + 8,182 quads | 14,284 | 10 |
| Regal Ruin | 660 | 4,803 (25) | 10,926 | 347 | 198 tris + 8,277 quads | 15,669 | 10 |
| Reactive Factory | 635 | 6,037 (19) | 13,344 | 352 | 139 tris + 8,190 quads | 13,054 | 9 |
| Radiant Emerald | 811 | 8,968 (14) | 19,558 | 81 | 978 tris + 3,839 quads | 5,029 | 7 |

Identical to the plan's table (`python3 -I tools/ps1/census.py table`). More, from `census.py detail`:

| | Island | City | Ruin | Factory | Emerald |
|---|---:|---:|---:|---:|---:|
| Faces in total | 11,602 | 14,382 | 13,278 | 14,366 | 13,785 |
| Largest decoration (faces) / median | 208 / 24 | 212 / 6 | 198 / 18 | 168 / 14 | 88 / 56 |
| Part bounding radius, median / 95th | 629 / 1,428 | 544 / 1,136 | 629 / 1,639 | 561 / 1,208 | 960 / 1,524 |
| Longest edge of a part face, median / 95th / max | 151 / 238 / 400 | 151 / 201 / 536 | 165 / 252 / 661 | 114 / 172 / 400 | 209 / 267 / 455 |
| Longest edge of a decoration face, median / 95th / max | 157 / 353 / 674 | 175 / 328 / 679 | 135 / 311 / 910 | 144 / 299 / 584 | 363 / 611 / 661 |
| Part-local vertex range (±) | 1,126 | 619 | 1,735 | 927 | 1,146 |
| Course extent x / z (world units) | −9,977…11,028 / −10,983…8,334 | −11,677…12,006 / −8,746…12,570 | outliers to 88,456 | outliers to 47,225 | outliers to −30,460 |
| Faces whose vertex colours differ by ≤ 16 of 255 (parts / decorations) | 27 % / 20 % | 31 % / 15 % | 45 % / 33 % | 42 % / 13 % | all (colours are random at load) |
| Compact size: vertex 8 B, face 12 B, part 16 B, decoration 32 B | 323,888 | 417,128 | 393,760 | 405,000 | 377,684 |

What it means:

- **Units**: part vertices are within ±1,735 of the part origin and a course is about 24,000 units across, so
  16-bit part-local vertices with the origin as GTE translation need no rescaling. Decoration vertices are stored
  around a pivot with values up to ±11,700; a few decorations have pivots far outside the course (to 88,000):
  the converter (P04) re-centres each decoration on its own bounding box.
- **Face size**: the median face edge is 114–209 units and the largest 400–910. The near plane will need
  subdivision or clipping for the large decoration faces only; the track itself is finely cut.
- **Flat-shading candidates**: 13–45 % of faces have nearly even baked colours and can be flat-textured
  primitives (215 against 495 GPU clocks). On Radiant Emerald the game replaces the colours with random values
  at load, so every face there is a candidate for whatever the PS1 version does instead.
- The game culls back faces itself: 2.2–2.8 faces are examined per face drawn.
- 16–36 part vertices per course have a colour component above 255 (the file stores 16 bits): the converter
  clamps and reports them.
- Each course file ends 6 bytes short of what its seventh position section announces; the game stops at the end
  of the file (`track_geometry.c:475`). The converter does the same.

## 3. What a frame draws (MEASURED on the host oracle: `census=`, `tools/ps1/census_sweep.sh`)

One full three-lap race per course (the P01 logs), one row per tick. The far distance of a race is the game's own
setting: `255 + 192 × level` for draw-distance levels 0–4 in units of 8 world units — 1,023 (8,184 world units, a
third of a course) at the PC default, level 4. `far_pct` scales it; the state trace is byte-identical at every
value, so the far distance is picture-only.

Primitives per tick, median / 95th percentile / worst, everything but the HUD:

| Course | 100 % (PC) | 75 % | 60 % | 50 % |
|---|---|---|---|---|
| Resort Island | 2,044 / 2,750 / 2,993 | 1,478 / 1,962 / 2,386 | 1,178 / 1,598 / 2,097 | 971 / 1,340 / 1,801 |
| Radical City | 1,830 / 2,858 / 3,528 | 1,367 / 2,111 / 2,373 | 1,152 / 1,686 / 1,970 | 982 / 1,480 / 1,742 |
| Regal Ruin | 2,076 / 2,873 / 3,298 | 1,583 / 2,187 / 2,466 | 1,264 / 1,815 / 2,183 | 1,061 / 1,588 / 1,876 |
| Reactive Factory | 1,448 / 2,872 / 3,732 | 1,412 / 2,145 / 2,650 | 1,290 / 1,656 / 2,189 | 1,055 / 1,322 / 1,841 |
| Radiant Emerald | 860 / 1,445 / 1,922 | 567 / 1,038 / 1,320 | 429 / 794 / 1,060 | 355 / 692 / 944 |

By class at the PC far distance (median / 95th / worst):

| Class | Island | City | Ruin | Factory | Emerald |
|---|---|---|---|---|---|
| Course geometry (parts + decorations) | 941 / 1,271 / 1,507 | 559 / 1,408 / 1,845 | 886 / 1,314 / 1,715 | 645 / 1,615 / 2,259 | 669 / 1,111 / 1,342 |
| Ground grid (tiles) | 519 / 793 / 812 | 685 / 817 / 924 | 512 / 902 / 974 | 265 / 647 / 908 | none |
| Water-reflection mesh | 359 / 361 / 362 | 359 / 361 / 362 | 359 / 361 / 362 | 361 / 362 / 362 | none |
| Racers (five) | 96 / 610 / 844 | 97 / 606 / 828 | 278 / 596 / 777 | 91 / 556 / 826 | 86 / 391 / 582 |
| Objects drawn (parts / decorations), worst | 177 / 68 | 214 / 107 | 261 / 100 | 279 / 95 | 247 / 22 |

Rings, items, shadows and particles together stay under 150 primitives. Covered pixels (overdraw included) are
2.3–3.7 screens at the median and up to 5.5 in the worst tick; the water mesh alone covers 1.1–2.0 screens, the
sky 0.4–0.5.

What it means:

- The course geometry alone is modest (worst 1,342–2,259 at the PC distance, 471–808 at 50 %). The **ground
  grid, the water mesh and the racers** are as large as the course in a typical view.
- The water mesh is a constant 360 primitives and up to two screens of pixels: the PS1 version replaces it
  (a few translucent quads over the tile, or the reflection dropped).
- The racer peak (800 primitives) is the starting grid with five racers close to the camera.
- **Pose lists**: `tests/ps1/poses/course1..5.csv`, the 12 ticks with the most primitives and the 8 with the
  most covered pixels per course (30 ticks apart), with the camera of each.

## 4. Estimated cost (INFERRED: `tools/ps1/census_cost.py`)

Costs per item from `budgets.md` §3–§4: CPU 40 / 92 / 179 clocks per vertex / face tested / face drawn with
C-level loops, 20 / 25 / 120 with lean loops, against 565,000 clocks of a 30 fps frame; GPU 495 clocks per
Gouraud-textured quad or 215 per flat-textured quad, plus the pixels, against 1,128,960. 95th percentile / worst
tick of the race, as a share of the budget:

| Course | Far | Water mesh | Primitives med / p95 / worst | CPU, C-level loops | CPU, lean loops | GPU, all Gouraud | GPU, all flat |
|---|---:|---|---|---|---|---|---|
| Island | 100 % | PC | 1,996 / 2,730 / 2,993 | 237 % / 267 % | 112 % / 126 % | 151 % / 161 % | 84 % / 89 % |
| Island | 75 % | off | 1,092 / 1,476 / 1,820 | 142 % / 175 % | 65 % / 81 % | 85 % / 97 % | 49 % / 53 % |
| Island | 60 % | off | 790 / 1,074 / 1,378 | 108 % / 130 % | 49 % / 60 % | 68 % / 81 % | 42 % / 47 % |
| Island | 50 % | off | 597 / 924 / 1,238 | 89 % / 106 % | 40 % / 51 % | 59 % / 75 % | 37 % / 44 % |
| City | 100 % | PC | 1,802 / 2,772 / 3,269 | 215 % / 240 % | 105 % / 119 % | 161 % / 186 % | 94 % / 108 % |
| City | 75 % | off | 990 / 1,643 / 1,986 | 132 % / 159 % | 64 % / 77 % | 96 % / 120 % | 57 % / 71 % |
| City | 60 % | off | 775 / 1,274 / 1,577 | 101 % / 127 % | 49 % / 61 % | 81 % / 99 % | 50 % / 60 % |
| City | 50 % | off | 617 / 1,091 / 1,385 | 86 % / 110 % | 42 % / 52 % | 70 % / 90 % | 45 % / 56 % |
| Ruin | 100 % | PC | 2,042 / 2,863 / 3,298 | 227 % / 265 % | 110 % / 129 % | 159 % / 185 % | 90 % / 108 % |
| Ruin | 75 % | off | 1,199 / 1,801 / 2,109 | 145 % / 168 % | 70 % / 82 % | 102 % / 126 % | 59 % / 80 % |
| Ruin | 60 % | off | 889 / 1,414 / 1,822 | 115 % / 143 % | 56 % / 70 % | 86 % / 100 % | 52 % / 66 % |
| Ruin | 50 % | off | 694 / 1,180 / 1,515 | 98 % / 123 % | 47 % / 60 % | 71 % / 86 % | 47 % / 59 % |
| Factory | 100 % | PC | 1,440 / 2,887 / 3,732 | 222 % / 292 % | 109 % / 143 % | 165 % / 213 % | 94 % / 123 % |
| Factory | 75 % | off | 1,031 / 1,786 / 2,291 | 140 % / 185 % | 68 % / 88 % | 105 % / 133 % | 61 % / 76 % |
| Factory | 60 % | off | 929 / 1,298 / 1,830 | 118 % / 152 % | 55 % / 73 % | 83 % / 101 % | 51 % / 60 % |
| Factory | 50 % | off | 694 / 950 / 1,482 | 97 % / 129 % | 44 % / 61 % | 67 % / 86 % | 44 % / 59 % |
| Emerald | 100 % | — | 840 / 1,382 / 1,825 | 132 % / 156 % | 61 % / 74 % | 86 % / 104 % | 53 % / 63 % |
| Emerald | 60 % | — | 422 / 696 / 1,038 | 72 % / 98 % | 32 % / 46 % | 55 % / 69 % | 40 % / 48 % |

Limits of the estimate: the vertex count is approximated (1.5 per course face examined); covered pixels come from
the outline backend's clipped polygons, so they count overdraw but know nothing of the order; the cost figures
were measured on other programs. It ranks the configurations; it does not prove 30 fps.

What it means:

- **C-level loops do not fit** anywhere but Emerald: the world loop must be the lean kind (assembly or
  assembly-grade C on the scratchpad), as the workspace's other 3D ports found.
- **75 % of the PC distance does not fit** on the GPU with Gouraud-textured quads; **60 % fits at the 95th
  percentile on every course (68–86 %) and touches the limit in the worst tick (81–101 %)**; 50 % has 10–25 %
  of margin in the worst tick. 60 % is the game's own draw-distance level 2 (639 against 1,023).
- Mixing in flat-textured faces (13–45 % of the course qualify) moves the 60 % column to roughly 70–90 % worst.

## 5. Textures and VRAM (MEASURED: `tools/ps1/texcensus.py`, `tools/ps1/vramplan.py`)

A course loads 13–15 pages of 256×256 (its own, pages borrowed from other courses, and six shared pages for
racers, items and HUD) plus 120 ground tiles of 32×32. The course faces use far less than that: 86 % of them map
exactly one 32×32 cell.

| Course | Cells used by course faces | = pages | ≤ 16 colours | 16-colour CLUT within the threshold | over it | over it, snow set |
|---|---:|---:|---:|---:|---:|---:|
| Resort Island | 203 | 3.2 | 26 | 139 | 38 | 74 |
| Radical City | 182 | 2.8 | 24 | 100 | 58 | 91 |
| Regal Ruin | 205 | 3.2 | 12 | 143 | 50 | 129 |
| Reactive Factory | 193 | 3.0 | 33 | 97 | 63 | 93 |
| Radiant Emerald | 129 | 2.0 | 12 | 97 | 20 | — |

Threshold: mean error ≤ 1.0 and 99th percentile ≤ 4.0 steps of 15-bit RGB with a 16-colour CLUT per cell (median
cut, colour key kept). It is a cautious line: the 40 worst cells of all courses (mean error 2.1–2.8) were put
side by side with their 16-colour versions and looked at — the checkers, hazard stripes and logos are
indistinguishable at that size; smooth orange and blue gradients show mild banding. (The sheet is game pixels:
written to the scratch directory, looked at, deleted.) Ground tiles: 1–28 of 120 over the threshold on the normal
sets, 28–76 on the snow sets. Shared pages: PLAYER00 / PLAYER01 mostly 4-bit; MISC00, MISC01 and ICON00 (HUD
icons, 3,390 colours) mostly over it, but each is within mean 0.9 with one 256-colour CLUT for the whole page.
Sky: one 1,664×128 image per course, weather and light (9 per course, 1 on Emerald), 650–4,800 colours; a
256-colour CLUT is within mean 0.6, a 16-colour one is not (mean 0.7–2.4).

VRAM plan (two 320×240 framebuffers, a 320×32 CLUT strip, 22 texture slots of 64×256 pixels; one slot = a 4-bit
page of 64 cells or half an 8-bit page; all six shared pages counted whole; sky at half resolution):

| Course | Variant | Conservative: slots used / 22 | free pixels | Lean (all 4-bit): slots used / 22 | free pixels |
|---|---|---:|---:|---:|---:|
| Resort Island | normal / snow | 18 / 19 | 65,536 / 49,152 | 13 | 147,456 |
| Radical City | normal / snow | 17 / 19 | 81,920 / 49,152 | 11 | 180,224 |
| Regal Ruin | normal / snow | 18 / 20 | 65,536 / 32,768 | 13 | 147,456 |
| Reactive Factory | normal / snow | 17 / 18 | 81,920 / 65,536 | 13 | 147,456 |
| Radiant Emerald | normal | 13 | 147,456 | 9 | 212,992 |

`vramplan.py --check`: no overlap, everything inside 1,024×512, both scenarios. **VRAM fits in every case**; the
conservative plan leaves 32,768 pixels in the worst case (Ruin, snow), which is where a full-resolution sky would
not fit and a half-resolution one does. One CLUT per cell is an upper bound (up to 662); they fill the strip
under the framebuffers and, in the lean plan, part of one slot.

## 6. RAM (file sizes MEASURED; totals INFERRED)

| Item | KiB | Basis |
|---|---:|---|
| BIOS area | 64 | fixed |
| Shared game code as compiled today: `.text` 329 + `.rodata` 117 + `.data` 49 | 495 | MEASURED, `tools/ps1/check_link.sh` (67 files, `-Os`, nothing dropped by a link) |
| − the desktop renderer path, replaced | −96 | MEASURED (`render*`, `r_*`, `nearclip`, `weather`, `hud_full`) |
| + PS1 renderer, platform, psyqo | +80 | INFERRED from the other psyqo ports |
| Small static arrays (each under 64 KiB) as they are | 391 | MEASURED: `.bss` 7,225,064 − 6,824,368 in the 15 large arrays |
| Course pack, largest (Factory): compact geometry 396 + terrain 62 + tile map 64 + AI 22 + positions 17 | 561 | MEASURED sizes, proposed formats |
| Five racers, the default five: models and animations 218 + lighting tables 153 | 371 | MEASURED file sizes (the five largest: 461) |
| Primitive buffers ×2 for 2,300 primitives of 52 bytes, ordering tables | 250 | worst tick at 60 % far is 1,830; 25 % headroom |
| Stack, CD and SPU transfer buffers | 48 | plan |
| **Total as is** | **2,164** | 116 KiB over 2,048 |

Cuts that bring it under, each with its phase:

| Cut | KiB | Phase |
|---|---:|---|
| Front end (`screen_*`, title, logo, credits: 82 KiB of code and constants) as an overlay that shares the course memory, since it never runs during a race | −82 | P07, P11 |
| Small static arrays cut to what the PS1 build uses (PC-only: 15-bit remap table 32, foot-shadow and title vertex work 36, configuration slots 35, duplicate lighting buffer 44, …) — target 200 | −191 | P06 |
| Racer lighting: the per-vertex lighting tables (25–45 KiB a racer) replaced by GTE lighting from normals, which the model files carry | −153 | P08 |
| **Total with the three cuts** | **1,738** | reserve 310 KiB = 15 % |

With only the first two the reserve is 157 KiB (8 %), under the plan's 10 % rule: the third cut, or an
equivalent one (a smaller vertex, racer animations loaded per race), is needed. The 15 large arrays (6.5 MiB:
vertex, polygon and lighting storage, sky buffers, …) are worst-case PC buffers; the compact course pack and the
converter replace them, as the plan already said.

## 7. Code and floats (MEASURED: `tools/ps1/check_link.sh`)

- 67 files compile for the R3000 with soft float; none fails. Totals: `.text` 337,380, `.rodata` 119,296,
  `.data` 50,642, `.bss` 7,225,064 bytes. Largest: `screen_misc.c` 48,844, `hud_full.c` 20,444,
  `render_character_d3d.c` 13,404, `main.c` 12,072, `camera_per_track.c` 11,456.
- **Floats: 1,284 soft-float or maths-library call sites in 76 functions of 32 files; 35 files have none.**
  Of them about 1,020 are in the renderer and screen-drawing path that the PS1 build replaces (`render_grid_d3d.c` 212,
  `render_track_d3d.c` 149, `render_character_d3d.c` 96, `hud_full.c` 95, `render_helpers.c` 95, …).
  The game logic has few: `player_movement.c` 61 in one function, `ground_collision.c` 28, `physics_main.c` 14,
  `physics_small.c` 13, `track_surface_ai.c` 6, `vehicle_physics.c` 5 — 127 call sites in 11 functions.
  The camera: `camera.c` 37, `view_matrix.c` 16, `render_scene.c` 25, `player_camera.c` 6, `camera_per_track.c` 2.
  That is the list P06 turns into integer code and proves against the oracle's traces.
- Code overlays: not needed for the race code. The front end is the one candidate (§6).

## 8. Configuration after gate G1

§1–§7 are the report as presented at the gate. The user's answer (2026-11-15) changed two points of the
recommendation — the water reflection and the racers' lighting tables stay — and §10 has the analysis. The
configuration of record:

1. **Far distance: the game's level 2 (about 60 % of the PC distance)**, with 50 % as the reserve step; the
   fade follows the far distance as in the game.
2. **Effects are simplified, never removed** (plan D17). Removing one needs the user's OK.
3. **World loop of the lean kind** from the first version (P05).
4. **Water reflection kept as strips**: 8 rows (the retail game's own row count) × 6 columns of flat-textured
   strips of the sky, with the game's per-row ripple shift and the blue gradient in the strips' colours.
5. **Racer lighting tables kept, all 32 directions, stored as 15-bit colour** (plan D19).
6. **Primitive types**: Gouraud-textured quads by default, flat-textured where the baked colours of a face are
   within 16 of 255 (decided per face by the converter).
7. **Textures**: 4-bit cells with a CLUT per cell for course and ground tiles; 8-bit for the HUD icon page, the
   item pages and the sky (half resolution); snow sets are separate packs.
8. **Memory**: front end as an overlay, small static arrays cut to 200 KiB, lighting tables at 15 bits, track
   faces stored as strips (§10).

Reserve ladder when the console measurement (P05) is over budget, in this order: flat-textured faces → simpler
models for racers far from the camera → merged far rows of the ground grid → water rows 8 → 6 → far distance
50 %. Effects are simplified further only after the distance step.

Risks, by evidence:

| Risk | Evidence | Answer |
|---|---|---|
| GPU setup time of Gouraud-textured quads | worst tick 88–109 % at 60 % far with the water strips (INFERRED, §10) | the flat-textured mix (to about 75–95 %), then the ladder; measured in P05 (G2) |
| RAM reserve | 116 KiB over without cuts, about 12 % with the four of §10 | the small-array cut is an exit gate of P06; tracked every phase |
| The CPU estimate assumes lean loops | C-level loops 129–153 % in the worst tick | P05 builds the lean loop first |
| Two-player split screen draws the scene twice | not measured (the Factory attract demo is a two-player reference) | P15: lower far distance per view |
| Covered pixels reach 3.2–4.6 screens in the worst tick | outline backend, no hidden-surface order | sky and grid drawn only where visible (P05) |
| Decoration faces up to 910 units long near the camera | census | subdivision or clip for decorations only (P05) |

## 9. How to reproduce

```bash
python3 -I tools/ps1/census.py table            # and: detail, json
tools/ps1/census_sweep.sh                       # 20 oracle races, 1 minute -> build/census/
python3 tools/ps1/census_stats.py summary build/census/c1_f100.csv
python3 tools/ps1/census_cost.py
python3 tools/ps1/make_poses.py                 # tests/ps1/poses/
python3 -I tools/ps1/texcensus.py report        # 6 s;  json build/texcensus.json for the next line
python3 tools/ps1/vramplan.py --check [--scenario lean] [--map] build/texcensus.json
tools/ps1/check_link.sh
```

## 10. Gate G1 decision (2026-11-15) — the effects stay

The user's answer to the gate: cut the draw distance, keep the water reflection and the lighting tables,
simplify heavy effects instead of removing them.

### 10.1 Water reflection

What the game draws (`render_track_d3d.c`, `RenderWaterBandSWRipple`): the sky panorama again below the horizon,
mirrored, as 32 rows × about 11 columns of quads (the 360 primitives of §3; the retail Direct3D game used 8 rows,
`WR_SUBROWS_SPLIT`), each row shifted sideways by a sine of the frame counter, under a blue tint layer that
covers everything below the horizon. In snow the phase is fixed.

PS1 form: 8 rows × 6 columns of flat-textured strips of the sky texture already in VRAM, the same per-row shift,
the gradient as each strip's colour, and one plain quad for the rest of the area below the horizon.

MEASURED by the oracle (`below_area`, `band_area` columns of the census, Resort Island): the area below the
horizon is 0.55 of a screen at the median and the whole screen in the worst tick; the reflection band is at most
0.53 of a screen. Priced with `census_cost.py` (INFERRED), worst tick / 95th percentile of the GPU frame:

| Course | 60 % far, no water (§4) | 60 % far, water as strips, all Gouraud | the same, all flat | 50 % far, strips, all Gouraud |
|---|---|---|---|---|
| Resort Island | 81 % / 68 % | 88 % / 75 % | 54 % / 49 % | 82 % / 65 % |
| Radical City | 99 % / 81 % | 109 % / 88 % | 70 % / 57 % | 99 % / 77 % |
| Regal Ruin | 100 % / 86 % | 108 % / 92 % | 70 % / 59 % | 93 % / 78 % |
| Reactive Factory | 101 % / 83 % | 109 % / 91 % | 69 % / 58 % | 94 % / 74 % |
| Radiant Emerald (no water) | 69 % / 55 % | 69 % / 55 % | 48 % / 40 % | 60 % / 50 % |

The strips cost 7–10 % of the GPU frame (the PC mesh: 16–25 %) and about 1 % of the CPU. With them the 95th
percentile fits on every course at 60 % and the worst ticks of three courses are 8–9 % over if every face were
a Gouraud-textured quad: the flat-textured mix (13–45 % of the faces qualify, §2) or the 50 % step covers it.
CPU with lean loops: 61–74 % in the worst tick.

### 10.2 Racer lighting tables

A table is 32 heading directions × vertices × 3 bytes (`model_load.c`, `LoadCharacterGouraud`); the game copies
the row of the racer's heading into the vertex colours and tints the table for the weather at load.
MEASURED (`tools/ps1/grdcheck.py`), errors in steps of 255:

| Storage | Default five racers | Error |
|---|---:|---|
| As on the PC | 156,288 bytes | — |
| **15-bit colour, 32 directions (chosen)** | **104,192 bytes** | mean 2.2–2.4, worst 7: the quantisation of a 15-bit picture, nothing more |
| 16 directions + interpolation | 78,144 bytes | mean 1.7–2.9, worst 18–74 |
| 8 directions + interpolation | 39,072 bytes | mean 4.0–6.7, worst 33–133 |

Fewer directions stay a reserve step that needs the user's OK.

### 10.3 Other effects under the same rule

| Effect | Original | PS1 form | Phase |
|---|---|---|---|
| Distance fade | alpha fog on far faces (30–45 % of drawn course faces are in the band) | colour fade to the horizon tone over the same band | P05 |
| Ground grid | up to 974 tiles a view | the same tiles; far rows merged into larger quads | P05 |
| Rain, snow, splashes | particles and ring sprites | the same systems, particle count capped per view | P09 |
| Shadows | blended quads | one semi-transparent quad each | P08 |
| Time of day, weather tint | tables tinted at load | the same | P09 |
| Radiant Emerald colours | random vertex colours at load | the same generator and seed | P12 |
| Environment-mapped models | second texture pass | one pass with a sphere-map texture | P09 |
| Sky | 1,664×128, 24-bit | half resolution, 256 colours | P05 |

### 10.4 RAM after the decision (replaces the cuts table of §6)

| | KiB |
|---|---:|
| Total as is (§6) | 2,164 |
| Front end as an overlay (P07, P11) | −82 |
| Small static arrays cut to 200 KiB (P06, exit gate) | −191 |
| Lighting tables at 15 bits (P04) | −51 |
| Track faces stored as strips: texture cell and flags in 6 bytes instead of 12, vertex indices implicit (P04); Factory −35, range −23 to −53 | −35 |
| **Total** | **1,805** |
| **Reserve** | **243 KiB = 11.9 %** |

Above the plan's 10 % rule with little slack: the primitive buffers (250 KiB) are sized from the measured worst
tick, and every phase report states the reserve.
