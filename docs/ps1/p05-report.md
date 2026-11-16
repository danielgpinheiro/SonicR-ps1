# P05 report — world renderer bench on Resort Island (draft, filled per work package)

Status: in progress (WP1–WP8 done; WP9 measurement next). Gate G2 at the end.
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

## Open notes for the final report

- TMAP fixes the game applies at init (`s_islandMapFix`) are not applied by the bench; the game code applies them in P06.
- Grid tiles are drawn affine and always sort behind the track. Decorations sunk below y = 0 would show the grid through them.
- The angles of mode-2 (rotating) decorations come from the game logic; the bench draws the pack's starting angles.
- The water gradient colours are halved for the GPU's modulation; the sky strips are raw-textured; the host preview has no sky.
