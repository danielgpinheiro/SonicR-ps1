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
| `UI.PAK` | the language-free pages: SONICR, ICON01, SCRSE01, EM01, CREDIT00, VIEWS00–02, the env maps EMSONICR and NO1–NO5 (derived on the host); and the 15 pictures: SEGALOGO, TTLOGO, TITLES, and the 12 `BIN/END` images |
| `FRONT.PAK` + `FRTEX.PAK` | the menu scene: 24 objects, 7,854 vertices, 4,711 faces, and its atlas |
| `TITLE.PAK` | the title scene: 6 objects (the five racers on the title and one more), 923 vertices, 629 faces |
| `RES<n>.PAK` + `RTX<n><N\|S>.PAK` | the results (WP3): course n's turning decoration (object 596, 1006, 864, 946, 848: palm tree, …) as a course-0 pack of that one decoration, with its own atlas per texture variant (Radiant Emerald: no snow), plus the six trophies (section `ENVM`, env models 1–6 of `envmap_model_data.c`, 10,704 B). 12–18 KiB each; each `RTX` 110,592 B (45,056 B for course 5) |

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
| A6–A7 | (704, 0) | CTRL00 (`g_uiTexPage + 3`); CREDIT00; NO1–NO5, the results' trophy env map (NO1, NO3 8-bit; NO2, NO4, NO5 4-bit) | (0, 500) |
| A8–A9 | (832, 0) | ICON01 (ICON00's home: ICON00 is the race's) | (0, 501) |
| B4–B7 | (576, 256) | the menu scene's atlas (3 of its 4 slots used); the results' decoration atlas (`RTX<n>`) | rows 240–255 (the course CLUT rows) |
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
| Scenes | every face's corner texels read back through the VRAM the packs upload (SHR.PAK, then FRTEX.PAK, then TITLES00): FRONT.PAK 17,659 texels, mean 0.09 steps, no key mismatch; TITLE.PAK 2,498, mean 0.03. The results' decorations through their `RTX` alone, per variant: 190–848 texels each, mean 0.00–0.57, no key mismatch |
| Homes | the screens' sets above (results: SONICR, RES00, the racer pages, the scene's home, one NO page); the scene's and the `RTX` uploads inside the scene's home and CLUT rows; every atlas face's page in the home; each `RES<n>.PAK` one decoration and its `ENVM` |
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

In the test kind, the heap had 258.2 KiB at 2 MiB after WP2 (256.1 before); the release game kind had 307.0 KiB. WP3
brings them to 245.5 KiB and 294.2 KiB (the front end's 3D drawers, about 12 KiB of code). At 245.5 KiB the test kind
no longer holds courses 4 and 5's racer set (247,784 bytes plus the race's other blocks): `race_course4` and
`race_course5` stop at the race setup with "no heap for the racer packs" until WP4 moves the front end into the
overlay. The release kind keeps 41 KiB above that set. **WP4:** with the overlay and the save-slot lever, the heap has
351.8 KiB (test) and 402.8 KiB (release), and both courses race again: `docs/ps1/memory-map.md` § P11.

The cost: a race after the menus always reads its course pack again, even the same course. Before, a menu → race
trip on the same course kept it. That is 244–272 sectors plus the seek back from the music, about 2–3 s on
DuckStation. WP4's overlay keeps the same flow: its code sits in the arena from 192 KiB on, and loading it at the first
screen after a race takes 0.42 s.

**Not drawn** (out of scope): `R_DrawQuad2DSolid`, which only the network, sign-in and QR screens use, and the debug
text. `ApplySoftwareFade` is never called.

**Pictures in the test kind.** Trace rows are race ticks only, so a menu frame is named by the oracle's presented
frame (`menu.log`'s numbers): `ps1_shots.sh --ref menu_tour f300,f4200`.

## On the console (WP3): the 3D drawers and the results

**Menu models (`Draw3DModelD3D`).** `game/front.c` records each call as a model of the scene pack in place
(`FRONT.PAK`, `TITLE.PAK`, or the results' `RES<n>.PAK`), with the PC's integer matrix of the three angles, its scale
divisor and the offset of the object's mode, folded for the GTE (X row × psX / psY, Y negated, H = psY / 2 on the
half-size screen). `render/front.cpp` draws them into the ordering table by depth (bucket = depth / 2).
- Mode 2 (InitTitleScreen and InitOptionStuff set every scene object to it): the vertex as it is. Mode 1: vertex −
  pivot (`obj[8..10]`). Mode 0: vertex − position (`obj[0..2]`).
- A course decoration at the results is mode 1 and the PC holds its vertices as local + pivot (measured in the oracle
  under lldb at the results, Resort Island object 596: first vertex (4692, 704, −1470) = the pack's local
  (−156, 365, 90) + pivot (4848, 339, −1560)). The pack keeps them local, so the drawer adds the pivot.
- Colours: the scene's tint add of `TintTrackGourauds` at draw time (title 0x80: +30, options 0x60: +26), the
  results' the race's (`sr_courseTintAdd`); Radiant Emerald's the sine offsets.

**Racers on turntables and podiums (`RenderCharacterOnPodium`).** The PC's matrices (global G of angles C, D, E;
per limb L of the frame's angles and its offset) folded for the GTE and drawn by the race's racer renderer
(`render/racers.cpp`, `drawRacers` with an ordering-table shift of 7). The model comes from the racer block
(`sr_racersMenuModel`: a CD read of the missing racer, the models of this frame kept). The menus' block is dropped at
the next course load (`sr_racersDropMenu`), so the race reads its own set into an unfragmented heap. The light row is
0; `DispatchFaceUVAnimation` (face UVs, drawing only) is not done.

**Env-mapped models (`RenderEnvMappedModel3D`).** `render/envmap.cpp`'s drawer (P09's "R") takes any mesh:
- the title's "R" (model 0, resident tables, red / blue, ADD_SIGNED as P09) on EMSONICR;
- the results' trophy of the player's place (models 1–6 from `RES<n>.PAK`'s `ENVM`), white MODULATE, one textured
  triangle each, on `NO<place>` (ResultsScreen's `LoadTextureSubRect` of `BIN/EMAP/NO<place>.RAW`: gold, silver,
  bronze, dim, darkest; `sr_frontSubRect` uploads the page).

**The title's logo** (`RenderTitleLogo`): one textured quad (`sr_frontTitleLogo`).

**The results.** The page RES00 arriving loads `UI/RES<course>.PAK` into the scene's place and streams
`UI/RTX<course><N|S>.PAK` (snow when the race was) over the scene's home; the menu scene's `FRTEX.PAK` is uploaded
again when it comes back. The times are `RenderTimeDigits` on `g_tpageParallax1` (ICON01): in a menu frame ICON01's
rectangles map to the HUD atlas (x 960, never a front home) by the HUD's region table.

**No loading screen.** The PC closes the iris to black and stays black while the course loads (the oracle's frames
730–752 of `menu_results`); the console shows the same.

`menu_results` (`race_course1`'s drive, 4,500 frames) reaches the results. The results beside REFPIC: the gold "1"
trophy turning, the palm tree turning, Sonic on the podium, the lap times and records, the three buttons.

## Pad glyphs (WP5)

The Controls page's View Keys draws each binding as the cap of its key, a 32 × 12 cell of CTRL00 that
`LookupKeycapSpriteUV` (screen_misc.c) finds, plus a pulsing "Esc..." hint (36 × 13 at (0xDC, 0x6B)).

On the console the bindings are always the game's defaults (`init.c` `g_defaultKeyMap`; the install has no
`KEYS.BIN`, and the remap pages are inert, `docs/ps1/controls.md`). So `srconv ui` derives CTRL00 per language
(`tools/ps1/srconv/padglyphs.py`, `build/ps1data/derived/CTRL00_<LANG>.RAW`):
- each default key's cell gets the button of its action: START, ✕, □, L1, R1, △;
- player 1's cursor keys already show arrows; player 2's J / L / I / K get the same arrows;
- the hint becomes "○...", Circle being the console's ESC.

The glyphs are this port's own drawing (shapes and a 5 × 9 font), coloured as the pad's symbols on the page's key
colour. The game's code draws the page unchanged. The page keeps its depth, and `srconv check` passes. The picture
beside REFPIC (a scratch log: one round trip, then Options → Controls → View Keys) shows the pad layout where the PC
shows the keyboard.

## Credits, ending and Radiant Emerald's results (WP5)

The log `menu_credits` reaches them (`docs/ps1/screens.md`).
- **Credits text and pictures** were drawn by WP2 / WP3's layer already.
- **The flying racers** (`RenderCharacterCredits`) are the podium's drawer. The PC's matrices, base and projection are
  the podium's, entry for entry, so the console's version calls `RenderCharacterOnPodium`.
- **The slides** (`ShowCreditsSlide`: emeralds after a full Grand Prix, the winner's character, THE END) are WP1's
  640 × 480 pictures.

Pictures beside REFPIC: the results, the character slide, credits at f9,600, f10,500 and f11,000, THE END, the TT
logo, then the title.

**Radiant Emerald's results decoration** (object 848, an emerald) was blue where the PC's is orange.
`Draw3DModelD3D` colours every vertex on that course from sines of its position. At the results, the PC holds that
position as local + pivot (WP3), so the pivot now joins the sine phase (`game/front.c`).

## Options, Time Attack, VS, attract (WP5)

Console pictures beside REFPIC, all equal in layout and text:
- `menu_tour`: mode select, the Options list, Times, Load Data, and the Graphics, Sound, Controls and Game pages.
  Controls shows View Keys only (Set Keys 1 / 2 and Set Joystick are inert on the console, `docs/ps1/controls.md`).
- The Time Attack menu and the VS join screen.
- `menu_vs`: the VS mode menu (Race, then Get 5 Balloons) and the two-player character select.
- `menu_ta`: Time Attack results.
- `attract`: the TT logo, then the title before the demos.

**The emerald / character unlock screen** (`ShowEmeraldUnlockScreen`: pages EM00 / EM01 and the waving background, both
already converted and drawn by the 2D layer) is not pictured yet. It shows only after a chaos emerald pickup (trigger
type 6), and every course's emerald lies off the racing line: 970 to 2,400 units, behind doors. One autopilot detour
on Resort Island came 687 units short. A route to an emerald is WP7's.

## Languages (WP6)

The PC chooses its language at install time: the installer copies `LOCALISE/<LANG>/_X.RAW` over the game's pages.
The console has every language on the disc and chooses at run time:
- **Pages.** `srconv ui` writes `UI_<LANG>.PAK` (ENG, FRE, GER, ITA, SPA: the 15 localised pages each) beside the
  language-free `UI.PAK`. `game/front.c` reads a localised page from the pack of `g_srUiLang` (0 = English, the
  default; P14 keeps it on the memory card).
- **The race's page ICON00** (banners, Ready / Set / Go, placings, the pause box) is localised too. `srconv chars`
  writes `CHR/ICN1..4.PAK` (ICON00 in FRE..SPA, SHR.PAK's format; SHR.PAK's is English). The course load uploads
  the language's ICN after SHR.PAK (`game/sr_course.c`).
- **The item.** Options item 6 is "Exit to Windows" on the PC; the console has no desktop, so the item is the language
  (`screen_misc.c` under `SONICR_PS1_CONSOLE`). Jump moves to the next language. The screen's localised pages are
  read again at once, so the whole list changes language (`sr_frontNextLang`), and the race's ICON00 follows at the
  next course load.
- **Its label** reads the language's word for "language" (LANGUAGE, LANGUE, SPRACHE, LINGUA, IDIOMA).
  `srconv/langlabel.py` builds it from letters of that language's own labels, in the page's font:
  - a letter is a run of face columns, recoloured to the replaced label's faces row by row;
  - it is set centred on a pill whose text was wiped;
  - the source rows are those whose face runs match their letters (some bold labels' faces touch).
- **Logs.** The PC's item 6 opens the exit confirmation, so no log selects it. Pictures of another language come from
  the test key `SR_LANG=0..4` (`ps1_trace.sh` / `ps1_shots.sh`, `SRTEST/LANG.TXT`), which sets the language at boot.
  The trace equals the oracle in every language, because the language changes no logic.

Pictures (scratch only), all five languages with `SR_LANG`: `menu_tour`'s Options list (the item reads LANGUAGE /
LANGUE / SPRACHE / LINGUA / IDIOMA), the Graphics and Game pages, and `menu_results`' results screen. In French, the race
ends on FÉLICITATIONS / 1ER from ICN1.PAK. Every run equals the oracle. Some page text is English on the PC itself
(GER / ITA "DRAW DISTANCE"); the console shows the pages as they are.

