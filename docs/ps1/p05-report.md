# P05 report — world renderer bench on Resort Island

Status: WP1–WP10 done; G2 answered 2026-11-16 ("speed work, keep 60 %"); P05b speed work done; G2 answered again
("more speed work, 60 %"); **P05c done (GTA III / Driver 2 / LOD techniques measured, one exact step kept), gate G2
presented a third time, waiting for the user's answer** (section P05c below).
Scope: `source/ps1/render/world.*`, `tools/ps1/world_poses.sh`; brief
`PS1/docs/ports/sonic-r/execution/p05-world-renderer.md`.

## Gate G2 in one table

DuckStation (SCPH-101, the timing of record), lap 1 of Resort Island along the oracle's camera (983 frames),
PERF build, CPU lines of the frame build (a 30 fps frame is 526 lines) and the GPU's own time:

| Configuration | CPU median / 95th / worst | GPU median / 95th / worst |
|---|---|---|
| WP8 state (first complete renderer) | 674 / 839 / 924 | 173 / 211 / 227 |
| **after WP9, far 60 % (plan D18)** | **411 / 558 / 594** | 180 / 219 / 231 |
| + ladder step 1: faces past 40 % of the far distance flat-textured | 405 / 550 / 578 | 165 / 197 / 212 |
| ladder step 5: far 50 % | 359 / 481 / 520 | 157 / 190 / 204 |
| far 50 % + flat past 40 % | 355 / 476 / 508 | 147 / 176 / 187 |
| **P05b, far 60 % (the user's choice)** | **318 / 426 / 457** | 174 / 213 / 223 |
| P05b, far 50 % (reference) | 279 / 379 / 404 | 155 / 187 / 200 |
| **P05c, far 60 %** | **308 / 412 / 558** | 174 / 213 / 223 |
| P05c, far 50 % | 268 / 366 / 530 | 155 / 187 / 200 |
| P05c, far 50 % + flat past 50 % | 260 / 353 / 526 | 145 / 173 / 186 |

(P05b worst: the lap's frames 1–982; frame 0 carries the course bind, 571 / 540 lines, a load-time cost. P05c worst:
frame 0 included.)

Budget line (`PS1/docs/3d/00-hardware/budgets.md` §2, P02's estimates; an allocation, not a measurement): the
game's simulation about 130 lines, fixed costs 9, the five racers 7 lines at the median and about 55 at the 95th
percentile (P02: 96 / 610 primitives at the lean figures), HUD and sound about 10; no CD streaming during a race
(CD-DA music). **The world's share is therefore about 365 lines at the median and 320 at the 95th percentile.**
The GPU is not the limit (at most 231 of 526 lines). The CPU is: at the game's level 2 (60 %) the median is 46
lines over and the 95th percentile 238 over; at 50 % the median fits (−10) and the 95th percentile is 156 over.

Pictures (scratch, deleted after viewing) at the 20 poses: the track, decorations, grid, sky and water as the P04
preview and the oracle show them, no holes at the near plane, decorations in front of and behind the track; the
same with the pieces. Dropped objects 0 in every run, buffer peak 14,485 of 24,576 words, stack guard intact.

## WP1–WP7 — the renderer

Design and paths: `renderer.md`. Verified at the 20 poses of `tests/ps1/poses/course1.csv`
(`tools/ps1/world_poses.sh --shots`) against the P04 preview and the oracle outlines: same content. Low-camera
poses show no holes (clip path: near-plane clip and midpoint splits), decorations sort against the track with
the road bias, the grid stays behind the track. Water: eight rows of strips with the ripple and the gradient.

## WP8 — distance fade (plan D8)

The PC fades alpha per vertex: opaque up to 0.7 of the far distance, gone past 0.9 (`render_track_internal.h`
FOG_NEAR / FOG_FAR), and it skips a face whose every vertex is past 0.9. A PS1 textured polygon cannot fade
its alpha cheaply. Its semi-transparency blends only texels with the STP bit set, so it would need a second
CLUT per palette. Three variants were built (`g_srWorldFade`, test and PERF builds) and run on the 20 poses of
course 1:

| Variant | What it draws | Faded faces | CPU (PCSX-Redux lines, mean / most of draw + grid) | Look |
|---|---|---|---|---|
| 1 cull at the fog end | the game's rule (a face wholly past 0.9 is skipped); no fade | 0 | 655 / 849 | far track pops in at 0.9 |
| 2 colour fade (**default**) | 1 + vertex colours lerped towards the horizon tone over 0.7–0.9 (per vertex; flat faces by mean depth; the clip path the same) | 5,923 of 13,632 drawn (43 %) | 702 / 923 (+7 %) | far rock and hills take a blue haze; detail stays |
| 3 colour fade + band | 2 + one semi-transparent rectangle (`(B + F) / 2`, horizon tone) over the rows of the faces deeper than 0.8, linked at that depth | as 2; band 0–97 rows | 716 / 939 (+9 %) | the band's top and bottom edges show across the sky as a lighter rectangle |

Two choices of horizon tone were tried:

- **The panorama's bottom row (rejected).** On Resort Island that row is the dark coast and sea, so far faces went dark teal.
- **The mean of the whole panorama (kept).** The far geometry takes a blue tint.

The GPU modulates (texel × colour / 128), so a faded face takes on the tone's tint and brightness. It cannot become the tone itself. Choosing the tone per course against the oracle is left to P09's look pass.

Recommendation: **variant 2**, set as the default (`kFadeDefault`). Variant 3 stays as a test option. A truer
alpha fade would need STP copies of the far palettes and semi-transparent far faces; that is a P09 option and
costs VRAM CLUT rows.

## WP9 — measurement and speed

Lap sweep: lap 1 of course 1 along the oracle's camera (983 frames, `tools/ps1/world_sweep.sh`), far 60 %, fade
variant 2, PERF build (the GPU's work waited out before the frame is built, so CPU and GPU are measured apart). A
30 fps frame is 526 lines; the world must leave the game its share (five racers, logic, HUD, sound).

| Step (DuckStation, record) | CPU lines median / 95th / worst | GPU tail |
|---|---|---|
| WP8 state | 674 / 839 / 924 | 173 / 211 / 227 |
| objects culled at the fog end (exact: the game skips faces wholly past 0.9); face loops out of line; vertex SXY / SZ on the scratchpad | 616 / 788 / 847 | 174 / 212 / 227 |
| frame context on the scratchpad; lean loop for grid blocks inside every limit | 554 / 698 / 739 | 178 / 218 / 230 |
| fade on the GTE (DPCS); hot strip / decoration loops (no inlined general face, limits read from the scratchpad context) | 534 / 665 / 724 | 178 / 217 / 230 |
| hot loops re-read the scratchpad instead of keeping values live (the stack spills went 111 → 29 words); branchless off-screen test | 512 / 633 / 682 | 178 / 217 / 230 |
| hot loop for ground tiles (grid tiles 72 → 54 lines) | 499 / 612 / 656 | 178 / 218 / 231 |
| decoration pieces (pack format 5, plan D20): static decorations over 32 faces cut into pieces of at most 24, each culled and transformed on its own | **411 / 558 / 594** | 180 / 219 / 231 |

Sections at that point (median lines): faces 263, ground grid and backdrop 138, object tests and transforms 87,
clip path 57. PCSX-Redux gives about the same totals but charges no less for the scratchpad, so only DuckStation
shows that step. Experiments with `g_srExp` (PCSX-Redux) located the face time: the early tests (far, near,
back face) about half, the size and split tests a fifth, the packet the rest; each step costs 3–4 times its
instruction count, the price of main-RAM loads with no data cache.

Experiments in the hot strip loop (DuckStation, `world_sweep.sh --exp N`, faces section median): every face
stopped after the far test 95, after the back-face test 167, after the screen test 197, complete 232. The same
lap with DuckStation's instruction-cache model on (`DS_SETTINGS="-setting CPU/RecompilerICache=true"`) costs
547 instead of 515 lines: cache misses are about 6 %, not the main cost.

Decoration pieces: decorations hold two faces in three (7,723 against 3,871 track faces on Resort Island) and
cost twice the track's face time (experiments 6 and 7: no decoration faces → faces 80 lines, no track faces → 161).
A large rock or cliff was transformed and tested whole even when most of it lay past the fog end or off the
screen. The converter now cuts every static decoration of more than 32 faces into pieces (median splits of the
face centres, at most 24 faces) with an exact bounding sphere; the console tests each piece's sphere against the
fog end and the screen before transforming its vertices. Per pose: faces skipped past the fog 611 → 394, back faces
tested 398 → 340, the same pictures. Piece size, lap median: 16 faces 410, 24 faces 411, 48 faces (over 64) 431.
A vertex two pieces share is stored in both: course packs grow 8–18 KiB (Regal Ruin 538,624 → 557,056 B), more
than the 2 KiB the plan left, so the course budget is raised to 544 KiB from the RAM reserve (243 → 225 KiB,
11.0 %; plan D20, to be confirmed at G2). Sharing vertices between pieces instead (a piece transforms the window
of vertices that covers its own) costs 50–100 % extra transforms; the decorations have no duplicate vertices to
merge.

Tried and kept out:

- **Branchless depth tests (sign bits of limit − z, ORed / ANDed) in the hot loops.** Slower: 516 against 499.
- **The back-face test on the GTE (NCLIP) in the hot loops.** No change (515 against 512): the multiplies were
  not the cost. It is kept, being no slower and shorter.

- **A per-vertex colour pass.** It cost more than the per-corner conversion it replaced: decorations transform many more vertices than they draw faces.
- **A lean loop for objects wholly inside every limit.** Only 11 % of the faces qualify, because track parts are long strips; it is kept for those faces.
- **Slimmer arguments for the rare calls.** No change.

Pack format 4: a texture reference is three GP0 words (`asset-format.md`); format 5 adds the decoration pieces.

Sections at the end of WP9 (lines, median / 95th): faces 173 / 263, ground grid 114 / 158 (block tests 19,
corners 25, tiles 54, backdrop 15), objects and transforms 71 / 92, clip path 51 / 81.

Not done in P05, listed for the gate: the face loops in assembly (the lean figures of `budgets.md` §3 are 25 / 120
clocks per face tested / drawn; these loops are 2–3 times that), merged far grid rows (the game's LOD textures,
VRAM), a cheaper clip path. `gpu_time.py` was not needed: DuckStation's GPU time is at most 44 % of the frame; the
captured chain is priced in P08 when the racers add their primitives. The primitive buffers stay at 24,576 words
(lap peak 14,485 for the world) until the racers draw. `run.sh`'s 30 Hz gate stays off: the frame does not fit
yet.

## WP10 — reserve ladder (G1's order)

| Step | Taken in P05 | CPU / GPU effect (lap median) | Look |
|---|---|---|---|
| 1. flat-textured faces | the converter's flag from the start (13–45 % of the faces); by distance as a switch (`g_srFlatPct`) | past 40 % of far: −6 CPU / −15 GPU lines | the far rock's shading flattens slightly; nothing else visible |
| 2. simpler far racers | not measurable here: no racers in the bench | — | P08 |
| 3. merged far grid rows | built in P05b (LOD page, blocks past 40 % of far) | grid section 88 → 67 lines | none visible at the 20 poses |
| 4. water rows 8 → 6 | not taken: the backdrop costs 15 lines in all | at most a few lines | — |
| 5. far 50 % | measured (`world_sweep.sh --far 50`) | −52 CPU / −23 GPU lines; 95th −77 | the far rock fades sooner; the start gate area thins out in the distance |

## P05b — speed work at 60 % (G2 answer, 2026-11-16)

Plan: assembly face loops (WP1), cheaper culls and corners (WP3), merged far grid blocks (WP2), clip path (WP4),
re-measure (WP5). Each step measured on the DuckStation lap, checked at the 20 poses (counters identical to the
C reference where the picture must not change; pictures viewed, deleted), committed and pushed:

| Step (port commit) | What | Lap CPU median / 95th / worst |
|---|---|---|
| start (end of P05) | | 411 / 558 / 594 |
| WP1 strip faces in assembly | `hot.S` `sr_stripFaces` | 407 / – / – |
| WP1 decoration faces in assembly | `sr_decoFaces` (with the PERF counters) | 387 / 517 / 551 |
| WP4 clip path | corner positions from `MVMVA`, outcodes kept per corner, `emitPoly` once per corner | 374 / 500 / 532 |
| WP1 grid tiles in assembly | `sr_gridTiles`, `sr_gridLean` | 368 / 490 / 521 |
| WP3 grid corners (`7650781`) | 25 corners built in registers, `RTPT` in `hot.S`; `world_ab.sh` | 360 / 479 / 511 |
| WP3 object culls (`8db2dc7`) | course cells, one GTE pass over the candidates, `easyObject` from the same depth; grid block tests with per-row products | 338 / 457 / 482 |
| WP2 merged far grid blocks (`804bcc5`) | ground LOD page (pack format 6), one quad per block past 40 % of far | **318 / 426 / 457** |

Sections at the end (median / 95th): faces 149 / 216, clip path 38 / 63, objects and transforms 62 / 89, grid and
backdrop 67 / 92 (block tests 14 / 20, corners 7 / 13, tiles 30 / 47, backdrop 15 / 17). GPU 174 / 213 / 223.
Buffer peak 13,315 words, dropped objects 0, stack guard intact. Checks: `world_ab.sh` identical, `oracle_gate.sh`
SAME, `srconv check` PASS, `srconv vram` no overlap (6–13 of 22 slots: the LOD page takes 2 slots and a CLUT row),
`make test` PASS, `make dist`, SCPH-101 boot PASS.

What each step found:
- The assembly loops: the C reference build measured 420 lines at the median where the assembly measured 408
  (after the strip and decoration loops); a face's cost is mostly RAM loads (7 cycles each on the timing of record).
- `objectVisible` cost about 145 cycles a call, mostly RAM loads of the camera and the object, not its
  multiplies; 600 calls a frame were 40 lines. Cells cut the calls to about 350 and the batch pass halves each.
- The LOD page changes nothing visible at the 20 poses (the far ground is a thin band at 40 % of far); going
  to 30 % buys 4 more lines.
- WP4: 52 → 38 lines; the plan's 30 is not reached. What is left: about 30 faces a frame through the clip path at
  about 2,900 cycles each (corner loads 620, outcodes 260, edge tests 640, primitives 730). Edges shared by
  neighbouring cells are tested twice, the projection is 64-bit, a primitive costs about 550 cycles: perhaps 5–8
  lines for a rewrite in assembly.

**Where it stands against the world's share (about 365 median / 320 95th percentile):** the median fits with 47
lines to spare; the 95th percentile is 106 over at 60 % (59 over at 50 %); 483 of 982 frames are over 320 at 60 %
(298 at 50 %). Faces (216 at the 95th percentile) are the largest section, then objects and the grid.

What further steps would cost (the first two rows are measured; the rest are guesses):

| Step | Saves (95th) | Cost in look or work |
|---|---|---|
| far 50 % (G1 ladder step 5) | measured: 47 | the far rock fades sooner |
| faces past 40 % of far flat-textured (ladder step 1) | about 8 (P05: 8) | the far rock's shading flattens slightly |
| clip path in assembly | 5–8 | work only |
| face loops: SXY / SZ kept in registers across a strip (pairs of faces share two corners) | 15–25 | work only; assembly rewrite of the strip loop |
| decorations: a lower-detail model past a distance (converter-made, like the pieces) | 20–40 | far decorations simplified (D17 allows a simpler look, never removal) |
| 20 fps when a frame is over budget | – | changes the plan's 30 fps lock: the user's call |

## P05c — GTA III, Driver 2 and LOD techniques at 60 % (second G2 answer, 2026-11-16)

The user asked for more speed work at 60 % and to look at the GTA III port, the Driver 2 decompilation and LOD work.
Plan: profile and estimate first (WP0), then the steps the estimates support. Each was measured on the DuckStation
lap; what is kept is identical to the C reference (`world_ab.sh`) and was committed and pushed.

### What the research says, and what the measurements answered

| Technique (source) | Measured on Sonic R's data | Outcome |
|---|---|---|
| PVS: a visibility set per world cell (Driver 2's cell walk, GTA III F2.2; `PS1/docs/ports/gta3/38` §2) | Host estimate `tools/ps1/occl` (depth buffer over the lap's camera path): objects wholly hidden behind other geometry hold 13.1 % of the in-view faces on Resort Island, 16.7 % on Radical City, 19.2 % on Regal Ruin (19.8 % in Resort Island's slowest frames). But a per-cell set is the union over the whole cell in every direction: with cells of 256 / 512 / 1,024 units (3 × 3 × 2 samples per cell, 360° each) it removes only **3.2 / 3.0 / 2.7 %** of the in-view faces, for 22 / 11 / 5.6 KB (Resort Island), and those sets are not yet conservative (small objects missed at the sampling resolution) | not adopted |
| Lower-detail decoration models (Driver 2's LOD models, GTA III's LOD switch; `PS1/docs/3d/20-techniques/06-lod.md`) | 67 % of the in-view decoration faces lie in pieces wholly past 40 % of far, the right target. But the models are already coarse: a decoration face's longest edge is 186 world units at the median (Regal Ruin 121), about 24 pixels at 40 % of far. Vertex clustering (`tools/ps1/srconv/lod.py`) keeps **100 %** of the faces at a 2-pixel error, 97 % at 8 pixels, 80 % at 16 pixels | not adopted: nothing to remove without a visible change |
| Impostors for far decorations (GTA III F2B: build-time views, one quad) | Whole decorations past 40 % of far: about 126 faces in 8 decorations a frame on Resort Island, 201 in 13 on Regal Ruin. One quad each would save about 18–28 lines (estimated from the loops' cost per face and vertex) | not built: a look change and a large step; an option for G2 |
| Per-face RTPT + NCLIP, 4th corner only for front faces (Driver 2 `PlotBuildingModel`) | Decorations share vertices (1.67 a face); our vertex pass costs about 27 cycles a vertex against 3 RAM vertex loads + RTPT + NCLIP a face for Driver 2's way | not adopted |
| Frustum planes on the GTE (Driver 2 `FrustrumCheck16`) | GTA III measured it as not worth it; our sphere tests already run on the GTE (P05b `cullBits`) | not adopted |
| Quad pairing (GTA III) | decorations are already 90 % quads | does not apply |
| Ground subdivision by distance (Driver 2) | done in P05b (ground LOD page) | — |

### Steps

| Step (port commit) | What | Lap CPU median / 95th / worst |
|---|---|---|
| start (end of P05b) | | 318 / 426 / 457 |
| faces nearer than the perspective limit stay in assembly (`4de5224`) | They went to the C `faceOut` before the back-face test (every face nearer than 600 units, about 38,000 cycles a frame). Now the back-face test, the screen test and the clip path's edge rule (`EDGE` in `hot.S`) run in the loops; only faces at the near plane and real splits reach C. Counters and pictures identical at the 20 poses | **308 / 412 / 558** (worst: frame 0, the bind) |
| clip-path projection by one 32 × 32 multiply (`d6e1c38`) | was 64 × 64 | no measurable change |
| tile mask per ground block (2 KB) | skip undrawn tiles without RAM loads | 306 / 411: reverted (2 KB of RAM for about 1 line) |
| ground rows in segments of 8 blocks | one sphere test per segment | 306 / 413: reverted (the row window already holds few blocks that fail) |
| strip loop carries the shared edge (planned) | estimated from the counters: about 28 cycles a consecutive Gouraud strip face, about 2 lines | not done |

The heavy frames are one stretch of the lap (frames 737–831). Their mean sections: faces 197, objects and transforms
84, grid and backdrop 87 (tiles 43), clip path 51 (`lap.csv` now carries the sections per frame).

### Where it stands

At 60 % the 95th percentile is **412 lines, 92 over the world's share of 320**; the median (308) fits. The
look-preserving work has converged: each remaining exact step is worth 1–3 lines, and the clip path in assembly
perhaps 15–25 at the 95th percentile (60 lines there now, about 30 faces a frame at 2,900 cycles each).

Measured options (DuckStation lap, CPU median / 95th):

| Option | Lap | Look |
|---|---|---|
| far 60 % (now) | 308 / 412 | — |
| + faces past 70 % of far flat-textured | 300 / 400 | the far fade band loses its shading |
| + faces past 50 % flat-textured | 297 / 398 | the far half loses its shading |
| + ground LOD at 30 % instead of 40 % | 304 / 406 | coarser far ground |
| far 50 % | 268 / 366 | the far rock fades sooner |
| far 50 % + flat past 70 % | 262 / 355 | both |
| far 50 % + flat past 50 % | 260 / 353 | both |
| impostors past 40 % (estimate, not built) | about −18 to −28 | far trees and small decorations as camera-facing cards |
| 20 fps when a frame is over budget | – | changes the plan's 30 fps lock (D2): the user's call |

No measured combination reaches 320 at the 95th percentile at 60 %; at 50 % with flat far faces it is 33 over.

Checks at the end: `world_ab.sh` identical, dropped objects 0, buffer peak 13,315 words.

## P05d — impostors for far decorations at 60 % (third G2 answer, 2026-11-16)

The user picked "Build impostors, 60 %". Plan: a host payoff and budget study (WP0), the converter (WP1), the runtime
quad behind a switch (WP2), the clip path in assembly (WP3), then this report. New decisions, in the plan of record:
D22 (one 4-bit VRAM slot per course for impostors) and D23 (their tables come from the RAM reserve).

### What was built

| Piece | What | Where |
|---|---|---|
| Payoff study | the lap's camera path (`CAMn.BIN`) against every whole static decoration (not a piece, not rotating): faces in view past their switch, a frame | `tools/ps1/srconv/impostor.py report [COURSE] [--y 40] [--px 48] [--nv 8]` |
| Pictures | 8 yaw views per decoration, drawn on the host from the converted packs with `preview.py`'s rasteriser (the console's texel, CLUT, key and colour rules), at the decoration's median elevation seen from the lap; a square of 2 × its farthest vertex, at most 32 texels, cropped to the opaque texels; views merged when alike (all, or opposite pairs) | `impostor.py` `views` |
| Switch | max(Y % of the far distance, the depth where the decoration's largest side is 48 pixels): large decorations switch later, magnified at most 1.5 times | `Impostor.zx`; runtime `g_srImpPct` |
| Selection | ranked by faces saved on the lap per texel, packed into one 4-bit page (shelf packing), one 16-colour CLUT each from the free CLUT16 spots | `impostor.py` `build`, run by `srconv all` when `build/ps1data/CAMn.BIN` exists |
| Pack | format 7: `IMPI`, `IMPO`, `IMPV`, `IMPX` in the course pack; the page and CLUTs in each texture variant | `asset-format.md` |
| Runtime | before a decoration's transform: past its switch (5 % hysteresis), one 2Ch quad at its cull centre, the view of the eye's yaw sector (8, integer rule), a texel D / cz pixels, faded as the faces are, at the centre's depth | `World::drawImpostor` (`world.cpp`) |
| Check | mesh against impostor at the first lap frame past the switch (host pictures, scratch only) | `impostor.py pairs 1 --png DIR` |

### Measurements

Payoff (WP0, host, lap 1 camera paths; faces of whole decorations past their switch, a frame):

| Course | Whole static decorations | Far whole-decoration faces past 40 % | With 4 views (one slot) | With 8 views (one slot) |
|---|---|---|---|---|
| 1 Resort Island | 134 | 140 | 63 (70 decorations) | 50 (47) |
| 3 Regal Ruin | 244 | 244 | 94 (54) | 60 (25) |

Three things cap the payoff. The large whole decorations switch late, because a picture past 1.5× magnification shows. One
slot holds about 60,000 texels. And with 4 views, a view seen up to 45° off its angle looked visibly narrower or wider than
the mesh in the host pairs, so 8 views were taken: worse coverage, better look. Ranking without the camera path
(faces per texel, or track samples) kept 17–70 % of the camera-ranked payoff, so the converter uses the oracle's path,
and a course without `build/ps1data/CAMn.BIN` gets no impostors (only course 1 has one now).

Course 1 as built: **49 impostors** (48 with 8 views, 1 with 4), 60,797 texels, all 256 rows of the page at (832, 0);
course pack +3,144 B of sections (497,664 → 499,712 B on disc); texture packs +32 KiB (397,312 B, inside the 512 KiB
load arena); CLUT16 300 used / 164 free.

DuckStation lap (course 1, 60 % far, CPU lines median / 95th / worst; GPU tail):

| Run | Lap | GPU | Faces a frame | Impostors a frame |
|---|---|---|---|---|
| off (now the default) | 308 / 414 / 562 | 174 / 213 / 223 | 603 | 0 |
| impostors past 40 % | **300 / 404 / 558** | 170 / 208 / 220 | 576 | 2.6 |
| impostors past 55 % | 302 / 405 / 558 | 171 / 209 / 219 | 581 | 2.1 |

The gain is **about 8–10 lines**, under the P05c estimate (18–28). That estimate counted every whole-decoration face past
40 %; on the lap only 2.6 decorations a frame are both past their own size limit and in the slot.

Look (20 poses, test build, impostors at 40 % against off): the drawn pictures change in a few dozen pixels at most (0 /
54 / 47 pixels at poses 8 / 16 / 17): most far whole decorations sit behind nearer ground. Where one shows (a signpost
at poses 16–17), the outline matches and the arrow loses some contrast (16 colours shared by its 8 views). The poses
and a zoom were shown to the user; no picture is kept.

### The clip path in assembly (WP3): not done

The PERF lap puts the clip path at about 30 calls a frame and 2,900 cycles a call (about 41 lines). The cost is spread
over five stages: corners 620 cycles a call, outcodes 260, edge tests 640, near clip + projection + packet 740, entry
and recursion the rest. An assembly version of the recursive subdivider is several hundred lines for an estimated 10–15
lines at the 95th percentile. It is left as the one exact option below.

### Where it stands

| Option | Lap (median / 95th) | Look |
|---|---|---|
| far 60 % (now, impostors off) | 308 / 414 | — |
| + impostors past 40 % | 300 / 404 | far small decorations as pictures (8 views) |
| + flat past 70 % (measured in P05c, without impostors: −8 / −12) | about 292 / 392 (sum, not measured together) | the far fade band loses its shading |
| clip path in assembly (estimate) | about −10 to −15 at the 95th | none |
| far 50 % (P05c) | 268 / 366 | the far rock fades sooner |
| far 50 % + flat past 50 % (P05c) | 260 / 353 | both |
| 20 fps when a frame is over budget | – | changes the 30 fps lock (D2): the user's call |

No combination at 60 % reaches 320 at the 95th percentile. Impostors are kept in the packs and the runtime, off by
default (`kImpPct` 100), until the user decides at G2.

Checks: `srconv check` PASS, `srconv vram` no overlap, `make test` PASS, `world_ab.sh` IDENTICAL (impostors off),
dropped objects 0, primitive-buffer peak 12,719 words with impostors (13,315 without).

## Open notes (for P06–P09)

- TMAP fixes the game applies at init (`s_islandMapFix`) are not applied by the bench; the game code applies them in P06.
- Grid tiles are drawn affine and always sort behind the track. Decorations sunk below y = 0 would show the grid through them.
- The angles of mode-2 (rotating) decorations come from the game logic; the bench draws the pack's starting angles.
- The water gradient colours are halved for the GPU's modulation; the sky strips are raw-textured; the host preview has no sky.
