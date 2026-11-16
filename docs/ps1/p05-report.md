# P05 report — world renderer bench on Resort Island (draft, filled per work package)

Status: in progress (WP1–WP8 done; WP9 measurement and speed work under way). Gate G2 at the end.
Scope: `source/ps1/render/world.*`, `tools/ps1/world_poses.sh`; brief
`PS1/docs/ports/sonic-r/execution/p05-world-renderer.md`.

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

## WP9 — measurement and speed (in progress)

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

Pack format 4: a texture reference is three GP0 words (`asset-format.md`).

## Open notes for the final report

- TMAP fixes the game applies at init (`s_islandMapFix`) are not applied by the bench; the game code applies them in P06.
- Grid tiles are drawn affine and always sort behind the track. Decorations sunk below y = 0 would show the grid through them.
- The angles of mode-2 (rotating) decorations come from the game logic; the bench draws the pack's starting angles.
- The water gradient colours are halved for the GPU's modulation; the sky strips are raw-textured; the host preview has no sky.
