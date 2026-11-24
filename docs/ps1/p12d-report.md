# P12d report: the speed-pad ribbon

Status: done 2026-11-24 (fully autonomous after the plan). Brief: `PS1/docs/ports/sonic-r/execution/p12d-speed-pad-ribbon.md`.
Plan decision: D45.

The user played the P12c licensed disc (port `58e854a1`). Driving over a speed pad showed no trail behind the racer.
After the first fix, the pictures showed the ribbon broken into steps and loose pieces. The user does not want that:
the ribbon has to be one continuous band, as on the PC.

| Item | Result |
|---|---|
| The ribbon shows | each segment is a Gouraud quad in the colours of the strip the PC samples (D45) |
| The far segments | a segment is drawn when two of its corners are opaque on the PC; no solid quad is left where the PC fades it |
| One continuous band | the ribbon sorts at half its nearest corner's depth; the road no longer cuts it into steps |
| Logic | unchanged: all 22 logs equal the oracle on DuckStation, and the twin passes |

## What the game does

The speed pads are the type-4 ring pads (`camera_per_track.c`). They spend up to 50 rings, play SFX 0x1F and set the
racer's gate timer (`_unk_0x78`). While it runs, the racer's positions go into a history ring
(`g_gateHistoryBuf`, up to 15 segments). `RenderAirWaterEffect` (`render_char_sprites.c`) then draws a ribbon from
it:
- segment k joins history entries k and k + 1;
- each entry gives a point on the ground and a point raised by `remaining + 1` (100 at the head, less by 100 / count
  per entry);
- the segment samples a 16 × 16 cell of the effects page at u = (k & 7)·16, v = 240;
- the blend is ADD_SIGNED white at alpha 0x80, with a fog alpha per corner (the first corner opaque to 0.9 of the far
  distance, the other three to 0.7).

That cell is not in the game's files. `GenerateSkyGradientTpage` (`sky_gradient.c`) paints it at every course load:
8 strips, each bilinear between four random corner colours, every channel 0 or 31. The same strips colour Regal
Ruin's two start-line flags (`InitAnimRuin`).

## Why the console showed nothing

P09 added the ribbon (`game/objects.c` `gateTrail`), sampling the same cell of `MISC00`. The console build has
`SR_NODRAW`, so `GenerateSkyGradientTpage` draws its random numbers (the game's random stream stays exact, D27) and
returns before writing a texel. In `MISC00.RAW`, rows 240–255 are key green (0, 31, 0) everywhere. Every ribbon
texel was transparent.

P09's counters saw the ribbon quads built, but no picture showed them drawn. Its "Tails' ribbon, the same brown
streak" was Tails himself (`look.md` and `p09-report.md` are corrected).

The strips cannot be baked (random per race), no CLUT holds them (smooth 15-bit gradients), and the VRAM has no free
15-bit room (D39).

## The fix (drawing only)

1. **The colours** (`source/sdl/src/sky_gradient.c`, under `SONICR_PS1`). Just before the `SR_NODRAW` return, the
   function's 9 top and 9 bottom entries (5-bit, 0 or 31) are kept in `g_srTrailGrad`. The random draws and their
   order are unchanged. The oracle never compiles it.
2. **The quads** (`game/objects.c`, `render/objects.cpp`). A ribbon segment is the new kind `SR_BLEND_GRAD`, keeping
   its strip (k & 7). `drawQuads` writes:
   - a GP0(E1h) word, `MISC00`'s page with blend mode 0 (the word the frame's other quads use), since an untextured
     semi-transparent polygon takes its blend from the last E1h;
   - a semi-transparent Gouraud quad (GP0 3Ah), with corners top[s], top[s + 1], bottom[s], bottom[s + 1].
   - Each corner's colour is 128 + c·127/31 per channel. The GPU's half mode then gives B/2 + (T + 1/2)/2, the PC's
     ADD_SIGNED at alpha 0x80.
   - One approximation: inside a strip the PC clamps T + 1/2 at 1, and Gouraud is linear. The middle of a 0 → 31
     edge is 0.75 instead of 1.0, a slightly softer blend.
3. **The fade.** The GPU has no per-vertex alpha. A segment is drawn when at least two of its corners keep the PC's
   alpha 0x80 (the first to 0.9 of the far distance, the others to 0.7). Before this rule, far segments and other
   racers' ribbons were drawn as solid quads, where the PC shows a faint wedge: the user's "left some polygons".
4. **The sort.** The PC's depth buffer keeps the ribbon in front of the road it crosses. In the ordering table, a road
   face reaching nearer than the ribbon sorted in front of it and cut it into steps. Each segment's sort depth is half
   its nearest corner's depth:
   - by the mean depth, the steps showed in every pad picture;
   - by the nearest corner, they still showed; by the nearest corner minus 64 units, they still showed;
   - by half the nearest corner, the band is whole in every picture below;
   - a wall nearer than that still hides the ribbon. A wall between half and all of the ribbon's depth does not: the
     ribbon then shows through it, translucent. No picture showed this.

A measured fact on the way: the history points are on the ground (every segment drawn in `race_course2` had
`posY == groundHeight`), and the raised points are above them on the screen. The ribbon stands up from the road;
nothing of it is buried.

## Verification (DuckStation SCPH-101 host, gametest)

- **Pictures** (`ps1_shots.sh --ref`, the game's frame beside the console's; scratch, deleted):
  - `race_course2` rows 1750 and 3175, Radical City: one band from the near edge to the far wall, the same shape as
    the PC's;
  - `race_course1_snow` rows 957–1883, Resort Island in snow, and `race_course3` rows 1579–4385, Regal Ruin: the
    ribbons are continuous behind the racer, with the strips' colours, no steps and no loose pieces;
  - `attract` row 798: the thin far ribbon is drawn as the PC draws it.
  - The colours: a texel dump of the reference build's strips equals `g_srTrailGrad` (for example, strip 0 from
    (0, 0, 31) to (0, 0, 2); strip 2 from magenta to green). This was checked once by hand, not by an automatic test.
- **Guard** (`ps1_trace.sh`, test build): it prints the segments built, the gradient quads drawn, how many times the
  colours were set, and the oracle's pad SFX. It FAILs when the oracle took a pad but no gradient quad was drawn, or
  when one was drawn before the colours were set.
  - Proof: with the old textured path put back, `race_course2` FAILs ("a racer took a speed pad (3 pad SFX, 311
    segments) but no ribbon quad was drawn"). With the fix it PASSes.

| Log (DuckStation) | Segments built = gradient quads drawn | Pad SFX in the oracle |
|---|---:|---:|
| `race_course2` | 448 | 3 |
| `race_course3` | 455 | 3 |
| `race_course1_snow` | 461 | 3 |
| `attract` | 378 (colours set at each of the 5 course loads) | 3 |

- **Logic.** All 22 logs are equal to the oracle on DuckStation: the trace, the sound log and the menu log. The twin
  passes (`make -C source/ps1 twin`).
- **Cost.** It was not measured on its own. A ribbon segment is an untextured quad (10 words, as the textured quad
  it replaces), and it covers the same pixels the P09 quad covered.

## Release

- `make dist` builds the release image (`4e770c94…`, stamp `c5615db9`).
- The game kind boots through SCPH-101 to the attract demos' race (`ds_boot.sh --kind game`): 19 checks pass, 0 fail,
  no CRC, stack or guard fault. At 24,000 frames the last check (the final frame's vertical blanks) sampled one of the
  attract race's ~2,040 slow frames (3 vertical blanks; 30 fps is P16's, D32) and failed. At 24,030 it passes: the
  sampling effect the P12c report records.
- **The licensed disc** (game kind, port `c5615db9`): `~/Files/Sonic R PS1 (c5615db9)/` (`SonicR.bin` + `.cue`,
  `SHA256SUMS`; image `f4933ec0…`).
  - Sectors 0–11 carry `data/LICENSE.DAT` (user data and subheaders equal).
  - It boots through SCPH-101 with the full BIOS intro to the attract race at 24,030 frames: 19 checks pass, 0 fail.

## Found with the same cause, left for P12 WP3

Regal Ruin's two start-line flags are recoloured by the same strips (`InitAnimRuin`: the faces at obj+0xD3E4 and
+0x10B68 move to `g_tpageCharBase`, u 0–31 and 48–79, v 240–255). That code is skipped by D26, so the console draws
the flags with their file texture. They are course faces (texture references), not object quads, so they need
another path. This is recorded for P12 WP3 (Regal Ruin).
