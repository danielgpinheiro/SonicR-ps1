# World renderer (P05)

Status: P05 bench + P05b speed work (2026-11-16); the race wiring (racers, game logic) comes in P06–P08.
Scope: `source/ps1/render/world.{hh,cpp}`, the assembly face loops `source/ps1/render/hot.S` (+ `hot_abi.h`), the
bench scene `source/ps1/demo.*`, the course pack (`asset-format.md`, format 6). Measurements: `p05-report.md`.

The world is drawn from the course pack in place (no copies), through the GTE, as raw GP0 packets linked into one
ordering table. What is drawn and in which order follows the game (`render_track_sdl.c` `RenderTrackD3D`,
`render_grid_d3d.c`, `sky_render.c`); how it is drawn is the PS1's own. No soft float anywhere in the frame.

## Frame

`World::draw(cam, ot, buckets, prims, words)`, once per 30 Hz frame:

1. Frame context on the scratchpad (`WorldCtx`): limits (far, fog, near, perspective-split depth), fade
   constants, counters. The GTE gets the view rotation, H = 256, offset (160, 120) and the fade colour (FC).
2. Ground grid (`drawGrid`), then the backdrop (`drawBackdrop`): both into the farthest bucket, so the backdrop
   draws first and the grid over it, and every track face over both.
3. Track parts, one GTE translation for all (their vertices are world positions).
4. Decorations: static ones under the pivot's translation; rotating ones (the game's mode 2) with their rotation
   composed into the GTE matrix; large static ones piece by piece (below).
5. The counters to `g_srWorld[]` (the runner reads them from the map).

The bench (`demo.cpp`) clears the ordering table (`srOtClear`), calls `draw`, adds the status overlay and sends
the chain; it waits for the second vertical blank (30 Hz).

## Units and camera

The game's camera, verified against the oracle (P04 preview): `cx = (m00 dx + m20 dz) >> 12` (no `dy` term),
`cy = (m01 dx + m11 dy + m21 dz) >> 12`, `cz = (m02 dx + m12 dy + m22 dz) >> 12`, screen
`160 + 256 cx / cz, 120 − 256 cy / cz`. On the GTE the rotation is those rows × 4 (y row negated), so SZ, the
far test and the ordering depth are in quarter units and the divide does not saturate until 32 world units from
the eye (`kNearSz` = 128). Translations `R (origin − camera)` are computed on the CPU in 32 bits.

## Culling, in the game's order

- **Object** (part, decoration, piece, grid block): radius 0xFFFF hidden; sphere past the **fog end** (0.9 of the
  far distance) or behind the eye, or its projection off the screen → skipped. The game skips every face whose
  vertices are all past 0.9 (fully transparent), so a sphere past it draws nothing: exact.
- **How it is computed (P05b)**, every decision the same as `objectVisible`'s (the C test, kept as the reference):
  - parts and decorations: `bind` sorts them into 8 × 8 course cells (`buildCells`), each with a sphere holding its
    members' spheres for the test's linear forms (radius = 301/256 × the centres' half diagonal + the largest
    member radius + 4: the forms' gradient is at most 301 long, the 4 covers the floors); a cell that fails holds
    no visible member. The members of the passing cells go into a bitmask (`cand`, index order kept), then one
    pass (`cullBits`) tests them with the camera in registers and the products on the GTE (MVMVA, no shift, no
    translation, through the view already loaded: 4 × the C sums, exact; `>> 14`), clearing the bits that fail
    and setting `easyObject`'s answer from the same depth in a second mask. The C test cost about 145 cycles a
    call, mostly RAM loads; 600 calls a frame were 40 lines;
  - grid blocks: each row's y and z products once, a block adds its x products (3 multiplies instead of 9);
  - pieces: `cullVisible` (the same GTE test, one object);
  - the TEST build checks every GTE decision and every rejected cell against the C test (`sr::stop` on a
    difference).
- **Face**, cheapest first: a vertex past the far distance or every vertex past the fog end → skipped; a vertex
  nearer than the perspective-split depth (`kAffineZ`, 600 world units) or the near plane → the general path;
  back face (the game's cross product and flags; `NCLIP` on the GTE in the hot loops) → skipped; off the screen →
  skipped; larger than the GPU allows → the general path; else one packet.

## Paths

| Path | Used for | Where |
|---|---|---|
| Lean loops (`easyStrip`, `easyDeco`, lean grid block) | an object wholly inside every limit (past the split depth, short of the fade band and of `easyZ`, small on screen): no per-face tests but the back face, and no bucket clamp | `easyObject` (from `cullBits`), `easyGridZ`; `easyZ` = `fog0` capped so four depths + `kRoadBias` stay inside the ordering table (P09 fix below) |
| Hot loops (`sr_stripFaces`, `sr_decoFaces`, `sr_gridTiles`, `sr_gridLean` in `hot.S`; the C loops with `WORLD_ASM=0`) | every other face: the tests above, then a 2Ch / 3Ch / 34h packet with the fade inline | assembly (P05b WP1): context offsets in `hot_abi.h` (static_assert in `world.cpp`), load-delay and branch slots filled, the screen tests as sign-bit ANDs and one OR of offsets; faces nearer than the perspective limit get the back-face and screen tests and the clip path's edge rule (`EDGE`) there too (P05c); only faces at the near plane, faces too large for the GPU and real splits go to the C `sr_faceOut` |
| General face (`faceOut` → `face`) | what the hot loops hand over: near the eye, wider than the GPU's limit, the band variant | out of line |
| Impostor (`drawImpostor`, P05d) | a whole static decoration with a picture in the pack (`IMPO`), past max(its size limit, `g_srImpPct` % of far), 5 % hysteresis; off by default (`kImpPct` 100) | one 2Ch quad at the cull centre, view of the eye's yaw sector (8), faded at the centre's depth |
| Clip path (`slowFace` → `cell`) | faces crossing the near plane or strongly foreshortened: corners through `RTPS` for camera-space positions, split at midpoints, clipped against the near plane (Sutherland–Hodgman) and projected on the CPU | counted (`near`, `split`, `big`, `cells`) |

Vertices: three at a time through `RTPT` into `s_xy` / `s_z`, on the scratchpad for up to 100 vertices
(`kSpVerts`; every track part and piece), in RAM above that (whole rotating decorations). A grid block's 25
corners are built in registers and transformed in `hot.S` (`sr_gridCorners`).

The C loops stay as the reference build: `WORLD_ASM=0 make …` (delete `world.o`, `hot.o` and the ELF when
switching). `tools/ps1/world_ab.sh` builds both test builds and compares the 20 poses: counters and pictures must
be identical (the test build freezes the water ripple, `g_srWaterStill`, so pictures do not depend on frame
counts).

Clip path (P05b): a corner's camera-space position from `MVMVA` (the GTE's own first step of `RTPS`, bit for bit
the fast path's), its frustum outcode kept in the corner, colours and UVs computed once per emitted corner.

## Decoration pieces (plan D20)

Static decorations of more than 32 faces are cut by the converter into pieces of at most 24 faces (median
splits of the face centres along the longest axis), each with an exact bounding sphere and its own contiguous
vertex range (`DCLU`, `asset-format.md`). The renderer tests the decoration's own sphere (the game's rule), then
each piece's: a piece past the fog end or off the screen is neither transformed nor tested. Face indices stay
relative to the decoration; the vertex arrays are offset by the piece's first vertex.

## Ordering and buffers

One ordering table of 2,048 buckets per frame in flight; bucket = (sum of the four SZ + bias) >> 6, i.e. depth / 4
in world units; track faces get `kRoadBias` so that what stands on the road wins; triangles count their third
corner twice. Grid and backdrop always go to the last bucket. Two primitive buffers of 24,576 words
(`kPrimWords`); before each object the write pointer is checked against its worst case (13 words a face) and an
object that does not fit is dropped and counted (`kWdDropped`, must stay 0). The lap's peak is 14,485 words at 60 %
far (`p05-report.md`); the size is final once the racers draw (P08).

## Ground grid

The 128 × 128 tile map in blocks of 4 × 4 tiles (`m_gridBlocks`: the blocks holding a drawn tile), only the
rows and columns within the far distance: each block's sphere is tested, its 25 corners built and transformed,
its tiles drawn flat-textured (the game's grey) by the lean loop or `gridTiles`.

**Far blocks (P05b WP2, the Dreamcast port's LOD idea, `render_grid_d3d.c` `BuildGridLODTex`)**: a block whose
sphere lies wholly past 40 % of the far distance (`kLodPct`) is one quad over its 4 × 4 tiles, from its four
corners only, textured from the course's ground LOD page (`GLOD`, `asset-format.md`: 2 × 2 texels a tile, the mean
of each 16 × 16 quadrant, transparent where no tile is drawn), flat in the grid colour, faded at the corners' mean
depth. A block past the fog end or off the screen is skipped; one near the eye or too large for the GPU goes back
to its tiles. Pictures at the 20 poses: no visible difference (the far ground is a thin band at that distance);
the lap: grid section 88 → 67 lines at the median. 30 % would buy 4 more lines. Tiles are affine (no split
depth), double-sided, always behind the track. TMAP fixes the game applies at load (`s_islandMapFix`) are the
game code's, from P06.

## Backdrop

The sky panorama (half resolution, 8-bit) as raw-textured strips scrolled by the view heading, the sky colour
above them, and the water reflection: eight rows of the mirrored panorama in 32-pixel substrips with the game's
per-row ripple and blue gradient (Gouraud-textured), then one flat fill (plan D17: the effect kept, as strips).
Horizon and scroll come from the view matrix as `ComputeParallaxAndPlayfieldState` computes them.

## Distance fade (D8)

Variant 2 (default, `kFadeDefault`): between 0.7 and 0.9 of the far distance the vertex colours move towards the
horizon tone (the panorama's mean colour) with the GTE's `DPCS` (FC = tone × 16, IR0 = depth ramp); flat faces by
their mean depth. Variant 1 (cull at the fog end only) and 3 (+ one semi-transparent band) stay as test options
(`g_srWorldFade`).

## Test and measurement switches (TEST / PERF builds only)

| Global | What |
|---|---|
| `g_srPose` | pose of `tests/ps1/poses/course1.csv`, or 65535 = the lap path `CAM1.BIN` |
| `g_srFarPct` | far distance in % of the PC's (60, plan D18) |
| `g_srWorldFade` | fade variant 1–3 |
| `g_srFlatPct` | reserve step 1: faces wholly past this % of the far distance drawn flat-textured (0 = off) |
| `g_srLodPct` | far grid blocks from the LOD page past this % of the far distance (0 = `kLodPct` 40, 100 = off) |
| `g_srImpPct` | impostors past this % of the far distance (0 = `kImpPct`, 100 = off, the default until G2) |
| `g_srWaterStill` (TEST) | 1 = the water ripple restarts every frame (pictures comparable between builds; `world_poses.sh` sets it) |
| `g_srExp` (PERF) | experiments: 1 no face loops; 3 / 4 / 5 strip faces stopped after the far / back-face / screen test; 6 no decoration faces; 7 no track faces |
| `g_srWorldTint` (TEST) | 2 = every face through the clip path |
| `g_srFaceIn[4]`, `g_srLoopLines[4]`, `g_srOutLines`, `g_srCyc[8]` (PERF) | faces handed to the hot / lean strip and decoration loops, lines in them and in `faceOut`; system-clock cycles in the clip path (root counter 2, read once: a double read until equal never ends on DuckStation). `world_sweep.sh` prints their lap means |

The DuckStation host takes no pokes: `world_sweep.sh` writes them into a copy of `CAM1.BIN` (header word 3:
bit 0 start at boot, byte 1 experiment, byte 2 far %, byte 3 fade; byte 10: flat %; byte 11: LOD %).

## P09 fix: the lean loops' buckets (2026-11-19)

The lean loops link without clamping the bucket. `easyStrip`'s comment said the depth sum stays "under 1,500 buckets
at the largest far distance", because an easy object ends short of `fog0`. But `fog0` follows the game's far clip
(`g_farClipDepth` × 8 × far % × 4 × 0.7 = 13.4 × the far clip at 60 %), and any far clip past about 2,440 put easy
decorations past bucket 2047. The attract demos and the rain race reach that; the clear race does not.

The bad links wrote past the ordering table, into the other table, then into psyqo's application object. From there
the corruption reached code: in the rain race on DuckStation, four words of `.text` held ordering-table links. The CPU
took a reserved-instruction exception (cause 0x28) in `drawPieces`, and the BIOS sat in its exception loop with
interrupts off. Only one memory layout crashed that way; the others corrupted data silently.

- **Fix:** `draw()` sets `easyZ` = min(`fog0`, (otLast << 6) / 4 − kRoadBias / 4 − 512). That is 32,112 with
  2,048 buckets, so the deepest lean link is bucket 2015. `easyObject` and `cullBits` test against `easyZ`, and a
  deeper object takes the general path, which clamps. The release picture changes only by losing the stray links.
- **Test:** in the test kind, `linkEasy` stops the console on any lean bucket outside 1..otLast. `ps1_trace.sh` fails
  a run whose console stopped, even after its traced rows ended.
- **Proof:** with the cap removed, `race_course1_rain` and `attract` fail with "a lean-path bucket outside the ordering
  table". With it, all 13 logs and attract pass on DuckStation, the rain race passes on PCSX-Redux, and the game kind
  races the attract demos through SCPH-101 for 24,000 frames.


## P09 WP2: the backdrop's own bucket

`draw()` keeps the last ordering bucket (`buckets − 1`) for the backdrop alone (sky, strips, water): every other link
clamps to `otLast` = `buckets − 2`, and `drawBackdrop` runs with `otLast` raised by one. The lightning flash
(`render/weather.cpp`, `docs/ps1/look.md` §2) sets the mask bit in that bucket and clears it from the next one on, so
its additive rectangle lands on the world and the racers only. `easyZ`'s cap follows the new `otLast` (32,096: the
deepest lean link is bucket 2014). The bucket the world loses is the farthest one, past every easy object.
