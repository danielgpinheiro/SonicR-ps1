# World renderer (P05)

Status: P05 bench; the race wiring (racers, game logic) comes in P06–P08.
Scope: `source/ps1/render/world.{hh,cpp}`, the bench scene `source/ps1/demo.*`, the course pack
(`asset-format.md`, format 5). Measurements: `p05-report.md`.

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
- **Face**, cheapest first: a vertex past the far distance or every vertex past the fog end → skipped; a vertex
  nearer than the perspective-split depth (`kAffineZ`, 600 world units) or the near plane → the general path;
  back face (the game's cross product and flags; `NCLIP` on the GTE in the hot loops) → skipped; off the screen →
  skipped; larger than the GPU allows → the general path; else one packet.

## Paths

| Path | Used for | Where |
|---|---|---|
| Lean loops (`easyStrip`, `easyDeco`, lean grid block) | an object wholly inside every limit (past the split depth, short of the fade band, small on screen): no per-face tests but the back face | `easyObject`, `easyGridBlock` |
| Hot loops (`stripFaces`, `decoFaces`, `gridTiles`) | every other face: the tests above, then a 2Ch / 3Ch / 34h packet with the fade inline | limits read from the scratchpad context; vertex SXY / SZ on the scratchpad, re-read rather than kept live (register spills go to the stack in RAM) |
| General face (`faceOut` → `face`) | what the hot loops hand over: near the eye, wider than the GPU's limit, the band variant | out of line |
| Clip path (`slowFace` → `cell`) | faces crossing the near plane or strongly foreshortened: corners through `RTPS` for camera-space positions, split at midpoints, clipped against the near plane (Sutherland–Hodgman) and projected on the CPU | counted (`near`, `split`, `big`, `cells`) |

Vertices: three at a time through `RTPT` into `s_xy` / `s_z`, on the scratchpad for up to 100 vertices
(`kSpVerts`; every track part and piece), in RAM above that (whole rotating decorations).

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
its tiles drawn flat-textured (the game's grey) by the lean loop or `gridTiles`. Tiles are affine (no split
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
| `g_srExp` (PERF) | experiments: 1 no face loops; 3 / 4 / 5 strip faces stopped after the far / back-face / screen test; 6 no decoration faces; 7 no track faces |
| `g_srWorldTint` (TEST) | 2 = every face through the clip path |

The DuckStation host takes no pokes: `world_sweep.sh` writes them into a copy of `CAM1.BIN` (header word 3:
bit 0 start at boot, byte 1 experiment, byte 2 far %, byte 3 fade; byte 10: flat %).
