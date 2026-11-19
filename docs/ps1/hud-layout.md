# Race HUD (P08 WP5)

Status: P08 WP5 (2026-11-19): the race HUD drawn on the console from the game's own 2D layout code.
Scope: `source/sdl/src/hud_full.c` (its 2D functions compiled for the console), `source/ps1/game/hud.{h,c}` (the
console's `DrawTexturedQuad`, page mapping, order), `source/ps1/render/hud.{hh,cpp}` (the GPU packets),
`tools/ps1/srconv/hud.py` (the HUD atlas), `source/ps1/gen/srhud.h` (its generated table), `tools/ps1/srconv/tex.py`
(VRAM layout). Pack format 9 (`asset-format.md`).

## What runs

The game's `RenderHUD` (`hud_full.c`) draws the 2D HUD with `DrawTimerAndStatus(viewport)` (timer, lap times, ring
count, ability icons, the Grand Prix position list, the token count, the course map, the wrong-way sign) and, after
the viewports, `DrawPauseOverlay` (`pause_menu.c`). All of it is integer code that ends in one helper,
`DrawTexturedQuad(x, y, depth, w, h, tpage, u, v, uw, vh, colour)` in the PC's 640 x 480 space.

On the console those functions are compiled as they are. What they did to the game's state is kept out
(`#ifndef SONICR_PS1_CONSOLE` in `hud_full.c`): the countdown sounds in `DrawTimerAndStatus`, and the wrong-way
detection and its counter in `DrawReverseIndicator`. `SrFrameLogic` (`frame_logic.c`) already makes those writes on
the fiber, as the host twin does. `hud_full.c`'s float 3D functions (item boxes, collect effects, shadows, particles)
stay out of the console build too; `game/objects.c` draws those (P08 WP4).

The scene calls `sr_hudFrame()` once a race frame, after the racers and the objects. It calls `DrawTimerAndStatus`
when `g_demoMode == DEMO_NONE`, then `DrawPauseOverlay`. The console's `DrawTexturedQuad` (`game/hud.c`) does what
`render_helpers.c` does on the PC:
- the same rectangle and clip test, halved to 320 x 240;
- the page mapped (below);
- the colour (the PC modulates; white = the texel, the GPU's 0x808080).

The quads are then sorted far to near on the game's depth (its D3D depth test; call order among equals).
`render/hud.cpp` links them into the frame's nearest bucket, `m_table[1]` (psyqo's `insert(.., 0)`; `m_table[0]` is
the chain's tail, which `GPU::chain` re-links). The world, the racers and the objects link from bucket 2 up.

Every HUD quad of the game draws at two PC pixels a texel, so on the console it is one texel a pixel. Such a quad is a
GPU sprite (GP0 65h raw, 64h modulated, exact texels) after a draw-mode word (GP0 E1h with its page). Any other quad
is a textured quad over texels u .. u + w - 1.

The trace stays equal to the oracle's: the HUD reads the game's state and writes none of it (all 11 logs, below).

## Pages

| Game page | Holds | Console | VRAM |
|---|---|---|---|
| `g_tpageObjects` | ICON00: banners, placings, pause box, demo mark | shared 8-bit page, as it is (SHR.PAK) | (832,0) row 0 c 8–9, CLUT (0,506) |
| `g_tpageParallax1` | the ICON01 composite (below) | the HUD atlas: 62 regions, a 16-colour CLUT each | texels (960,64) 64 x 192, CLUTs (960,48) 64 x 16, per course and variant (its texture pack) |
| `g_tpageCharBase` | MISC00: the ring icon | the shared MISC00 page (P08 WP4) | (576,256), CLUT (0,508) |

The page is told by the file the game last loaded into it. `texture.c`'s `LoadTPageRGB` calls `sr_tpageLoaded` in
the console build, and `game/hud.c` keeps a kind per page (ICON00 / ICON01 / MISC00). A quad on any other page, or
outside every region, is not drawn and counts in `g_srHudMiss`. The menus and results screens (later phases) call
`DrawTexturedQuad` on the fiber too; those calls fill the list between race frames and are dropped at the next one.

### Why ICON00 is 8-bit

ICON00's art is gradients and anti-aliased edges (120–1,000 colours a group). At 16 colours a group of the rectangles
the HUD reads it loses mean 1.5–3.0 / p99 6–11 steps (of 31). At 16 colours a 16 x 16 tile it still loses mean 1.47,
median tile p99 5.2. At 256 colours: mean 0.87, p99 3.0 (srconv's SHR.PAK line).

The 8-bit page takes two slots of one row. To give every course the same two (c 8–9 of row 0), the ground LOD page
(P05b) went from 8-bit to 4-bit with a 16-colour CLUT a 64 x 64 cell. Its loss is small: mean 0.13–0.64, worst cell
p99 3.0–7.1 (course 2), median cell p99 1.4–4.1. A far block's 8 x 8 texels never cross a cell. Course pages now use
row 0 c 0–7 (atlas, LOD page, impostor page).

### The ICON01 composite, as the PC draws it

`track_per_level.c` builds the page in this order:
1. ICON01;
2. `LoadPlopSprites` puts the splash sprites at (224,0) 32 x 224 (PLOP2 / FLAKE2 on snow; near-black becomes the key;
   courses 1–4);
3. `R_FreezeTexture` uploads the page;
4. `LoadTextureSubRect` copies PLOP / FLAKE at (0,224), the course map `MAP_?.RAW` at (128,0) 96 x 80 and the env-map
   at (0,0) 128 x 128;
5. only the map and the env-map are uploaded again (`R_UploadTextureSubRect`).

So the copy at (0,224) never reaches the drawn texture, and ICON01's own heads and placing labels there are what the
PC shows. `hud.py` builds that page (env-map left out: no HUD rectangle reads it) and keeps only the regions:

| Regions | Composite | Used by | 16-colour loss (mean / p99) |
|---|---|---|---|
| `digits` | (0,0x88) 0x53 x 16 | timer, ring count, token count (digits 8 wide, colon at 0x50) | exact (15 colours) |
| `rdigit0-9`, `rcolon` | (0x56 + 8 d, 0x88) 8 x 16 | results timer (baseX 0x56) | up to 2.8 / 9.3 |
| `small`, `rsmall`, `scolon` | rows 0x92 / 0x95, 3 high | small timer (display 0) | small |
| `lap`, `lapb` | (0 / 0x40, 0x80) 0x3E x 8 | lap times | exact (4 colours) |
| `icons`, `times` | (0x80,0x70) 0x40 x 16; (0xAC,0x8A) 5 x 13 | ability / emerald icons, the "x" | small |
| `head0-9` | (16 c, 0xD8) 16 x 16 | position list | up to 1.1 / 8.1 |
| `rank1-5` | (0x90 + 16 p, 0xE0) 16 x 8 | "1ST".."5TH" | small |
| `bighead0-9` | (24 c, 0xE8) 24 x 24 | the viewport racer, finishers | up to 2.3 / 11.2 |
| `splash0-6` | (224, 32 k) 32 x 32 | ground particles: `game/objects.c` `splash` (the game's `DrawGroundParticlesD3D`: y = 0, depth + 16, frame age / 2), half blended (STP set in their CLUTs) | small |
| `map` | (0x80,0) 0x60 x 0x50 | course map | exact (11 colours) |
| `dot0-9` | ((c % 5) 16 + 0x80, (c / 5) 16 + 0x50) 16 x 16 | map dots | small |

The weakest regions are the 24 x 24 big heads and the results digits (mean about 2–2.8 steps). That is a D17-style
simplification, kept unless the pictures show it. A region whose quads are always drawn whole could be split in two
CLUT bands by splitting its sprite; that is not done.

The atlas layout is the same on every course; only the texels differ. `srconv.py header` writes it to `gen/srhud.h`
(composite rectangle → atlas texels and CLUT). Regions may overlap in the composite; the atlas holds a copy of each.
A quad maps to the first region that holds its whole texel rectangle. The system slot is now the font's (960,0)
64 x 48 plus the HUD atlas below it. The game kinds no longer upload the boot scene's test texture there
(`demo.cpp`), and `pack_core.c` forbids only the font.

## The fade iris

`RenderFadeOverlay` (`fade_overlay.c`) runs as it is while `g_fadeLevel < 0`, as `RenderHUD` calls it, after the
pause overlay. Its 32 ring segments go to `sr_irisQuad` (`game/hud.c`) in place of the float `RenderIrisQuad`
(`SONICR_PS1_CONSOLE`): integer corners, halved, in the GPU's order. `render/hud.cpp` links them first into bucket 1,
so they are drawn last, over the HUD, as flat black quads (GP0 28h).

The game's outer ring is 2,000 PC pixels from the centre (its sin table has 16384 for 1), 1,000 on the console,
which is past the GPU's 11-bit coordinates and its 1023 x 511 polygon size. The outer corners are pulled to a third
around the centre (about 333 pixels), which is still outside the screen's corners (200) and the open inner ring
(267 x 200). The segments still tile the ring, so the screen shows the same black: closed at a fade level of -219
and below, opening to nothing at 0 (fade speed 12 a frame).

The 3D passes (world, racers, objects) get the primitive buffer less 1,216 words (`kHudWords`: 96 HUD quads of 10
words and 32 iris quads of 6). Without that share, the start grid's racers filled the buffer and the closed iris
was lost (`ps1_shots.sh` records the fade level, the iris and HUD quads, and the words of each pass with each shot).

## Checks

| Check | Result |
|---|---|
| VRAM | `srconv.py vram`: every course and variant, no overlap (shared sets, HUD page, HUD atlas included) |
| Pictures | `ps1_shots.sh race_course1 400,1800`: timer, lap times, ring count + icon, position list with heads and labels, course map with dots, token count in the PC's places (scratch only) |
| Parity | `ps1_trace.sh --ds` on all 11 logs with the HUD built in; `make -C source/ps1 twin` PASS |
| Misses | `g_srHudMiss` counts quads the console cannot draw; in a race it stays at the results screen's (RES00 page, later phases) |

## Open

- The results screen, the menus and the time-attack checkpoint pictures (`DrawCheckpointComparison`,
  `DrawLapCheckpoint`, `DrawPlayerCheckpoint`: page 18, the mode's own files) come with their phases.
- The replay "R" (`RenderEnvMappedModel3D`) is not drawn yet.
- The start grid's frames need about 25,000 primitive words (world 11,600, racers 7,700 plus about 500 faces
  dropped at 12 words) against the game kinds' 20,480 a buffer (two buffers, 160 KiB): racer faces are dropped
  there (`g_srRacerStats[3]`), most under the closed iris. WP7 sizes the buffers from the whole race's need, per
  frame, against the D31 reserve.
- The region lookup is a linear walk over 62 regions per composite quad (about 40 quads a frame); WP7 measures it.
