# The front end's pages and scenes (P11)

Status: WP1 2026-11-20, the converter (`srconv.py ui`); WP2 2026-11-20, the console's 2D layer (pages, menu frames,
waving background, tint, pictures). Later work packages add the 3D models and the hand-placed entries.
Scope: `tools/ps1/srconv/ui.py` (the pages), `tools/ps1/srconv/front.py` (the two scenes), `source/ps1/game/front.c`
and `source/ps1/render/front.cpp` (the console's side),
`source/ps1/gen/srui.h` (generated page table), the pack kinds of `docs/ps1/asset-format.md`. The screens are
listed in `docs/ps1/screens.md`.

## What the front end loads

The screens load two kinds of picture data:
- **Pages.** `LoadTPageRGB(tpage, file)` loads a 256 × 256 24-bit `.RAW` page.
- **Pictures.** `SetTitleTextureFile` + `LoadTitleTextureD3D` load a 640 × 480 picture as six tiles: the Sega and
  Traveller's Tales logos, the title, the ending.

They draw them in three ways:
- the 2D quads (`DrawTexturedQuad`);
- the waving background (page SONICR);
- the 3D models (`Draw3DModelD3D`) of two scene files, which `LoadTrack3` loads as objects:
  - `OPTION3.BIN`: the menus (`InitOptionStuff`);
  - `TITLES3.BIN`: the title (`InitTitleScreen`).

The in-scope screens draw at two PC pixels a texel: the "SELECT MODE" banner is 320 pixels from 160 texels, an
icon 112 from 56. So a page keeps its full 256 × 256 texels on the console and draws one texel a pixel, as the race
HUD's pages do (`docs/ps1/hud-layout.md`).

## Packs (`srconv.py ui`)

| Pack | Contents |
|---|---|
| `UI_<LANG>.PAK` (ENG, FRE, GER, ITA, SPA) | the 15 localised pages, from `LOCALISE/<LANG>/_X.RAW`: TITLES00, ICON00, CTRL00, LOAD00, MP00, OPT00, OPT01, RANK00, SCHAR00, SCRSE00, SMODE00, SMPMOD00, STAMOD00, EM00, RES00 |
| `UI.PAK` | the language-free pages: SONICR, ICON01, SCRSE01, EM01, CREDIT00, VIEWS00–02; and the 15 pictures: SEGALOGO, TTLOGO, TITLES, and the 12 `BIN/END` images |
| `FRONT.PAK` + `FRTEX.PAK` | the menu scene: 24 objects, 7,854 vertices, 4,711 faces, and its atlas |
| `TITLE.PAK` | the title scene: 6 objects (the five racers on the title and one more), 923 vertices, 629 faces |

The localised sources:
- The installer's `_<LANG>.BAT` copies `LOCALISE/<LANG>/_X.RAW` over the install's names.
- The install in `data/sonic-r` is the English set: its five checked pages are byte-equal to `LOCALISE/ENG`.
- NET00, the network lobby's page, is out of scope.

**Depth** (`srconv_ui.log`):
- A page is 4-bit when one 16-colour CLUT stays within the course pages' line (mean 1.0, 99th percentile 4.0 steps)
  in every language. Otherwise it is 8-bit with one 256-colour CLUT.
- Two pages are 4-bit (SCRSE01, EM01: 16 colours each, exact). The other pages are 8-bit, at mean 0.01–1.09 steps
  and 99th percentile 1.0–4.1 (ICON00's FRE gradients and SCHAR00's GER portraits are the worst).

**Colour.** The source's 24 bits >> 3, as the game does. The key green (r 0, g 31, b 0 in 5 bits) is CLUT index 0 =
the transparent word 0. Every other CLUT word has bit 15 set: a draw the game blends then blends every texel, and
opaque black is 0x8000. The scene's atlas follows the course pages' rule (bit 15 only on black: its faces are
opaque).

**SONICR, the tint page.** The game recolours the waving background from the blue byte alone:
- `TintBackgroundTPage` uses a 256-step ramp of the tint over the blue byte;
- `ColorizeTpageHiColor` uses a 32-step gradient over the blue channel's 5 bits.

So its texels are the source's blue byte (exact), and the console writes the CLUT from the ramp the game asks for.

**Pictures.** Box-filtered to 320 × 240 (each 2 × 2 block averaged and rounded, then >> 3), 15-bit, opaque (bit 15
set). The game uploads them with no colour key.

**Pack layout.**
- A UI pack is a directory pack (kind 5: `UiInfo`, a `UiEntry` per page), then each page as a texture pack on its
  own sector.
- Every rectangle is at most 16 KiB (whole rows), so the console streams a page through a small buffer.

**Scenes** (`front.py`):
- `OPTION3.BIN` and `TITLES3.BIN` hold decorations only. Each becomes a course pack with course 0 and the decoration
  sections: vertices local in game axes, the file's colours as 15-bit (the console applies `TintTrackGourauds`' rule,
  `sr_courseTint`), no clusters.
- `LoadTrack3File` loads them as mode 1, and `Draw3DModelD3D` subtracts the pivot.
- OPTION3's faces use pages 0–13 (RUIN00, RUIN03, RUIN01, FACT00–02, ISLAND01, 04, 03, 02, CITY02, CITY00, CAS00,
  OPTION00, as `InitOptionStuff` loads them), packed into a course-style atlas (`tex.layout`): 120 blocks, 101
  4-bit, 19 on one 8-bit page; mean error 0.27, worst block mean 0.98. Its faces on pages 14 / 15 point at the
  shared PLAYER00 / PLAYER01 pages.
- TITLES3's faces use page 0 = TITLES00, which the title loads as a UI page; they point at it in its home.

## VRAM homes

The front end runs with no course in VRAM. It owns:
- the course slots of row 0 (x 320–959: A0–A9, columns of 64 halfwords);
- row 256 from MISC00 on (x 576–959: B4–B9).

The race load uploads again the shared pages it takes there (ICON00 at A8–A9; MISC00 and MISC01 at B4–B6). The racer
pages PLAYER00 / PLAYER01 (B0–B3) stay.

| Home | x, y | Pages | CLUT |
|---|---|---|---|
| A0–A4 | (320, 0) 320 × 240 | a picture (15-bit) | — |
| A0–A1 | (320, 0) | SONICR (tint) | (0, 496), written by the console |
| A2–A3 | (448, 0) | the screen's own page (`g_uiTexPage + 1`): SMODE00, SCHAR00, SCRSE00, MP00, STAMOD00, SMPMOD00, LOAD00, RANK00, OPT00, RES00; EM00 | (0, 497) |
| A4 | (576, 0) | `g_uiTexPage + 2`: SCRSE01 (4-bit), OPT01 (8-bit, A4–A5); EM01 (4-bit) | (0, 498) |
| A5–A6 | (640, 0) | TITLES00 (logos, title: beside the picture) | (0, 499) |
| A6–A7 | (704, 0) | CTRL00 (`g_uiTexPage + 3`); CREDIT00 | (0, 500) |
| A8–A9 | (832, 0) | ICON01 (ICON00's home: ICON00 is the race's) | (0, 501) |
| B4–B7 | (576, 256) | the menu scene's atlas (3 of its 4 slots used) | rows 240–255 (the course CLUT rows) |
| B4–B5, B6–B7, B8–B9 | (576, 256), (704, 256), (832, 256) | VIEWS00, VIEWS01, VIEWS02 (credits) | (0, 502), (0, 503), (0, 504) |
| ICON00 (each language) | (832, 0) | the race's HUD page | (0, 506), the shared one |

**Sharing homes.** Two pages share a home only when no screen shows both. `ui.COLIVE` lists what each screen holds
at once:
- logos, title, mode select, character select, course select, VS join, Time Attack, VS mode, options, load / save,
  times, results, emerald, credits.
- Every menu screen keeps the scene, ICON01 and the racer pages.

`srconv.py ui` checks, for every screen, that none of them overlap (texels or CLUTs) and that none touches a
framebuffer. A deliberate collision (CTRL00 at A5) fails with "options: OPT01 and CTRL00 overlap".

## Checks (`srconv.py ui`, exit 1 on any failure)

| Check | How |
|---|---|
| Pages | every page re-read from its pack, back to the source: key texels transparent, no other texel transparent, worst texel within 16 steps; tint texels = the blue byte; pictures = the box filter, word for word |
| Scenes | every face's corner texels read back through the VRAM the packs upload (SHR.PAK, then FRTEX.PAK, then TITLES00): FRONT.PAK 17,659 texels, mean 0.09 steps, no key mismatch; TITLE.PAK 2,498, mean 0.03 |
| Homes | the screens' sets above; the scene's uploads inside its home and CLUT rows; every atlas face's page in the home |
| Determinism | `--twice`: two builds give the same bytes |
| Course packs | after the shared code changed (`tex.layout`, `course.read_decs`, `srconv.course_pack`), all 51 course, texture and sky packs are byte-identical to the previous build |

## On the console (WP2)

**Frames.** The screens draw on the game's fiber. Their calls land in `game/front.c`, which keeps a list of
primitives (256 at most):
- `DrawTexturedQuad` goes through `game/hud.c`, as in the race, but outside `sr_hudFrame`. The rectangle is halved,
  and a quad drawn one texel a pixel becomes a sprite.
- `RenderFadeOverlay`'s iris becomes flat black quads, over everything.
- `RenderWavingMenuBackground` becomes the PC's 8 × 8 grid, halved: 49 textured quads at the grid's mean depth.
- `RenderLogoQuads` becomes the picture: two sprites (a 15-bit page is 256 texels wide) at depth 3000.

The game's present (`FlipD3D`, `twin/null_r_soft_backend.c` under `SONICR_PS1_CONSOLE`) sorts the list far to near.
The key is the depth's float bits, then the call order: the game's depth test, with later calls winning among
equals. The sorted list goes into `g_srFront`, and the scene (`render/front.cpp`) draws it on every frame that is not
a race frame, in one ordering-table bucket.

**Blend.** `R_SetBlendMode` / `R_PushState` / `R_PopState` keep the game's blend state on the console.
- Additive (one / one) is the GPU's B + F.
- An alpha blend is opaque from alpha 0xF0, B/2 + F/2 from 0x60, and below that the source added at its alpha.

The PS1 has no alpha, so this is simplified, never removed (D17). Every UI CLUT word but the key has bit 15 set, so a
blend covers the whole texture.

**Pages.** `LoadTPageRGB` names a file. A page of `gen/srui.h` is streamed from `UI/UI.PAK` or `UI/UI_<LANG>.PAK`:
- The pack's directory is read once, checked with `sr_packCheck` (kind 5).
- The page's texture pack is read through a 16 KiB buffer: the head (header, sections, INFO, RECT), then each
  rectangle in whole rows into VRAM, the bytes between them and the padding too.
- Its CRC is checked at the end, as `sr_packCheck` does.
- A page whose home still holds it is not read again. Every upload marks the pages it overwrites (texels or CLUT) as
  gone.
- `OPTION00`, the page only `InitOptionStuff` loads, brings the menu scene's atlas (`UI/FRTEX.PAK`).

**Race pages.** The race's own pages are not front pages:
- From the course load (`sr_courseLoad` → `sr_frontRaceLoad`) until a front-only page is named again, ICON00 and
  ICON01 stay the HUD's (`hud.c`).
- An upload over ICON00's home or MISC00 / MISC01 makes the next course load upload `CHR/SHR.PAK` again
  (`sr_courseSharedLost`).

**Tint.** The SONICR page's texels are the source's blue byte. Its CLUT (0, 496) is written by the console:
- `TintBackgroundTPage` writes the 256-step ramp, with the pure-green clamp at 0xF7.
- `ColorizeTpageHiColor` writes the 32-step gradient over the blue 5 bits that each index shows now.

**No half-loaded screens.** Every VRAM upload, a front page's or a course load's, sets `g_srFrontFrozen` until the
next present. While it is set, the scene copies the displayed buffer into the one it draws (GP0 80h) instead of
drawing the list. A screen change therefore keeps the last picture until the new screen presents.

**Memory: the course arena between races.** The front end keeps nothing on the heap or in `.bss` that a race needs.
After a race, the racer packs still hold most of the heap: the results' podium draws them.
- Every race setup, a replay's too, loads its course pack again (`main.c` race_setup → `InitLevel`). Between a race's
  end and the next course load, the course arena holds nothing live.
- The first front-only page after a race claims the arena (`claim()`), and `sr_courseDrop` forgets the course pack.
- The arena holds the list (256 primitives of 32 B), its sort keys and order, the 16 KiB stream buffer, the tint
  CLUT, and the two directory caches (UI.PAK and the language's pack).
- After that comes `sr_frontScratch`, a screen's own arrays: `CreditsScreen`'s glyph list (8 KiB) and font tables
  (4.5 KiB), under `SONICR_PS1_CONSOLE`.
- The course load (`sr_frontRaceLoad`) takes the arena back. The scene shows the frozen picture until a menu presents
  again.

In the test kind, the heap now has 258.2 KiB at 2 MiB (256.1 before WP2); the release game kind has 307.0 KiB. The
front end's code (about 10 KiB) moves into the overlay in WP4.

The cost: a race after the menus always reads its course pack again, even the same course. Before, a menu → race
trip on the same course kept it. That is 244–272 sectors plus the seek back from the music, about 2–3 s on
DuckStation. WP4's overlay has the same flow (results drop the course).

**Not drawn** (out of scope): `R_DrawQuad2DSolid`, which only the network, sign-in and QR screens use, and the debug
text. `ApplySoftwareFade` is never called.

**Pictures in the test kind.** Trace rows are race ticks only, so a menu frame is named by the oracle's presented
frame (`menu.log`'s numbers): `ps1_shots.sh --ref menu_tour f300,f4200`.
