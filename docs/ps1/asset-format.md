# Asset format — the packs `srconv` writes (format version 14)

Date: 2026-11-15 (P04-A); kind 5 (the UI packs) 2026-11-20, P11; format 6 (ground LOD page) 2026-11-16, P05b; 7 (impostors) P05d; 8 (`CourseInfo.nsrcdv`) 2026-11-16, P06; 9 (ground LOD page 4-bit, HUD atlas in the texture pack) 2026-11-19, P08; 10–13 P12b–P12 (texture animations, ring doors, particle frames, gradient-strip faces); 14 (menu racer packs `CHM<n>.PAK`, `FMAP`) 2026-11-25, P13. Single definition: `tools/ps1/srconv/formats.py`; the console's header
`source/ps1/gen/srpack.h` and the tables below are generated from it (`srconv.py header`, `srconv.py doc`). A change
to a record changes `VERSION` there, the header and this document in the same commit. The console's reader is
`source/ps1/pack.{hh,cpp}`.

## Files

| File | Kind | What | Size (P04-A) |
|---|---|---|---|
| `CRSn.PAK` | 1 course | geometry and logic data of course n (1 Resort Island, 2 Radical City, 3 Regal Ruin, 4 Reactive Factory, 5 Radiant Emerald), every variant | 389,120–536,576 B |
| `TEXnN.PAK`, `TEXnS.PAK` | 2 texture | the VRAM uploads of course n, normal and snow (no snow set for Emerald), and the ground-tile key mask | 151,552–331,776 B |
| `SKYnTW.PAK` | 3 sky | one sky: T = `D` day, `N` night, `X` sunrise and sunset (one image, as `PickParallaxPath`); W = `C` clear, `R` rain, `S` snow; Emerald has `SKY5DC` only | 67,584 B |
| `UI.PAK`, `UI_<LANG>.PAK` | 5 UI | the front end's pages (P11, `srconv.py ui`): a directory, then each page as a texture pack on its own sector; `UI_ENG/FRE/GER/ITA/SPA` the 15 localised pages, `UI` the 8 language-free pages and the 15 pictures (`docs/ps1/ui-layout.md`) | 1,015,808 B a language, 2,811,904 B |
| `FRONT.PAK`, `FRTEX.PAK` | 1 course, 2 texture | the menu scene `OPTION3.BIN` (course 0: 24 decorations only) and its atlas (P11) | 110,592 B, 143,360 B |
| `TITLE.PAK` | 1 course | the title scene `TITLES3.BIN` (course 0: the 6 decorations; its faces on the UI page TITLES00) (P11) | 14,336 B |
| `CHRn.PAK`, `CHMn.PAK` | 4 racer | racer n (0 Sonic … 9 Super Sonic): the full pack the race and the menus read; the menu pack (P13, INFO flags bit1) character select's roster reads: lighting row 0 and only the frames of its two poses (`chars.py menu_frames`), checked against the full pack | 30,720–77,824 B; 10,240–20,480 B |

All in `build/ps1data/` (ignored by git: game data). `hashes.txt` lists their SHA-256; two runs give the same list.

## Container

```
header         32 bytes (PackHeader)
section table  nsec x 12 bytes (SectionEntry), right after the header, in the kind's order
sections       each aligned to 4 bytes
padding        zeros to a multiple of 2,048 bytes (one CD sector)
```

Little-endian; offsets from the start of the file, never pointers: the console reads a pack whole into an arena and
uses it in place. CRC-32 (zlib's polynomial) over the whole padded file with the `crc` field (offset 16) read as
zero. A pack may leave a section out (Emerald has no `TMAP`), never reorder them. No compression (D11: loaded
once before the race; measured load times in `docs/ps1/p04a-report.md`).

The console checks, before any use (`packCheck`): magic, version, kind, size = the directory entry's and whole
sectors, CRC, the section table (known ids in order, aligned, inside the file), the `INFO` counts against every
section's size, and every index: part and decoration vertex / face / sub-entry ranges, every face's texture
reference, every upload rectangle inside VRAM and outside the framebuffers and the system slot.

## Conventions

- **Axes**: game axes with z negated (the source's `-Z` storage), positions as the game stores them, so the logic
  reads its values unchanged. A texture reference is three GP0 words as they go into a packet (version 4, P05
  WP9). Track part vertices are world positions (version 2, P05: one GTE translation for
  every part, so a vertex two parts share is computed identically; the part origin is only the cull centre);
  decoration vertices are local to the decoration pivot.
- **Colour**: 15-bit `r | g << 5 | b << 10`, from the 8-bit value clamped and shifted right by 3 (the game's own
  rule). In textures key green (`IS_COLOR_KEY_RGB5`: r 0, g 31, b 0) is CLUT index 0 = `0x0000` (transparent);
  opaque black is `0x8000`.
- **Track faces as strips**: face f of a part uses the part's vertices 2f, 2f+1, 2f+3, 2f+2 (GPU slots 0–3); the
  six-byte face holds the texture reference, the file's flags, and the flat bit with its colour (flat when the four
  colours differ by at most 16 of 255 in every channel; the colour is their mean).
- **Decoration faces**: indices in the game's slot order (`+0x20..+0x26`), 9 bits; a triangle repeats index 2.
- **Texture references**: GP0 texture-page attribute (`x/64 | (y/256) << 4 | depth << 7`), CLUT word
  (`y << 6 | x >> 4`) and four inclusive texels in slot order. The source's UV bytes are texel edges (`UVByte`:
  odd values mean edge + 1); the texel of a corner is its start edge, or its end edge minus one, clamped to 255.
- **Logic data byte for byte**: `TERR` (the `.TER` file), `TMAP` (the `.MAP` file), `AIDT` (the AI file as
  `LoadAI` leaves it in memory: section 1's pairs and section 2's words byte-swapped, the tail per course), `POSN`
  and `SUBS` (the values `LoadTrackPositions` stores). Section 7 of the position data is one entry short in every
  course file: the game keeps the count (51) and reads undefined values past the end; the pack stores zeros there
  (the logic reads only its first entries, `g_gateWaypointPtr`).
- **How the game's logic reads a course pack (P06, `SONICR_PS1`)**: the course loaders (`LoadTrack3`, `LoadTerrain`,
  `ParseTerrainHeader`, `LoadAI`, the course `.MAP` through `LoadResource64K`) point the game's globals into the
  pack in place instead of parsing files into worst-case arrays; the sign convention is the pack's (game axes, z
  negated as the game stores it), so no value is negated again on the way. The object structs (0x44 bytes each)
  are filled from `PART` / `DECO` with the values the game's loader leaves there: origin, mode (0 parts, 1
  decorations; `InitTrackObjectModes` then sets mode 2), bounding radius, pivot, rotation (Regal Ruin's two
  objects already carry the pitch `InitTrackObjectModes` subtracts, so the PS1 build skips that step), and the
  vertex / face starts and counts of the pack (PVTX / PFAC for a part, DVTX / DFAC for a decoration: only the renderer
  reads them). The track adds nothing to the game's vertex and face stores, which hold the racers only, so the running
  counters stay at the racers' counts (with the pack's larger decoration counts `TintTrackGourauds` ran past the
  2 MiB vertex store into the ring records: found by the twin, P06). Sub-entries go from `SUBS` to the 16-byte ring records `[X, Z, -Y, 0]`. Radiant Emerald draws three
  `Random()` numbers per source vertex (`npvtx + nsrcdv`), as the game's loader does, so the random sequence is the
  same. The vertex and face records themselves are the renderer's (`source/ps1/render`); the texture animation that
  rewrites face UVs in the game (`SR_TRACK_FACES`, plan D26) is applied by the renderer in P09.

## VRAM (fixed for every course and variant)

| Area | Where | What |
|---|---|---|
| Framebuffers | (0,0) and (0,256), 320×240 | psyqo's double buffer (the second one covers rows 256–495) |
| CLUT strip | (0,240) 320×16 + (0,496) 320×10 | texture pack, two uploads: 16-colour CLUTs (blocks, ground tiles) and the 8-bit pages' 256-colour CLUTs; strip row r is VRAM row 240 + r (r < 16) or 480 + r (rows 506–510: the shared sets' CLUTs, P08). Until P05 the strip was (0,480) 320×31, under the second framebuffer |
| Sky CLUT | (0,511) 256×1 | sky pack |
| Slots | 64×256 at x = 320 + 64c, y = 0 / 256 | 22 one-page slots |
| Atlas pages | from slot (320,0) on: 4-bit = one slot, 8-bit = two of one row | course textures, 32×32 cells merged into blocks of up to 2×2 cells |
| Ground tiles | row 1, slots 7–8 (768,256) | two 4-bit pages, tile t at cell t % 64 (the game's layout), a CLUT per tile |
| Sky | row 1, slots 9–10 (896,256) | one 8-bit page: the 832×64 half-resolution image as four 256×64 panels |
| Ground LOD | the next slot after the atlas (P05b; one 4-bit slot since P08, was two 8-bit) | one 4-bit page, 2×2 texels a ground tile (the mean of each 16×16 quadrant without the key; transparent when under half opaque or the tile is not drawn), a 16-colour CLUT per 64×64 cell (16 CLUTs on the next strip row, cell (v >> 6) · 4 + (u >> 6)); far ground blocks are drawn from it as one quad (`docs/ps1/renderer.md`) |
| Impostors | the next slot after the ground LOD page (P05d, plan D22) | one 4-bit page (only rows in use are uploaded), 8 yaw views per far whole decoration drawn by `tools/ps1/srconv/impostor.py` from the packs, a 16-colour CLUT each from the free CLUT16 spots; only courses with a camera path (`build/ps1data/CAMn.BIN`, `tools/ps1/campath.py`) get them |
| HUD page | row 0, slots 8–9 (832,0) | ICON00 8-bit, CLUT (0,506), a shared set (SHR.PAK, P08 WP5; `docs/ps1/hud-layout.md`); course pages use row 0 slots 0–7 |
| System | row 0, slot 10 (960,0) 64×256 | the program's font (960,0) 64×48; the game kinds: the HUD atlas, uploaded by the texture pack (CLUTs (960,48) 64×16, texels (960,64) 64×192: the ICON01 composite's 62 regions, `tools/ps1/srconv/hud.py`); the other kinds: the boot scene's texture (960,64) |

The front end (P11) runs with no course loaded and puts its own pages in the course slots of row 0 and in row 1
from MISC00 on (`docs/ps1/ui-layout.md`); the race load uploads the shared pages it took again.

`srconv.py vram --map` prints the map of every course and variant and checks overlaps (P05b: 6–13 slots used, the
LOD page included; P04-A: 6–11;
with the system slot reserved, the shared sets of P04-B have at least 10 free slots: (768..959, 0) and
(320..767, 256) in Regal Ruin, the fullest course).

## Records and sections (generated)

**CharInfo** (22 bytes) — flags bit1 (P13): a menu pack CHM<n>.PAK: lighting row 0 only (nverts colours), no ANIM, only the frames FMAP names (character select's poses); flags bit0: frames are int32, 24 bytes an entry (a source file the game reads as little-endian garbage: Egg Robo's MRAN13/14); else 9 bytes an entry, six 12-bit fields from bit 0: x - bx, y - by, z - bz, then the three angles; nentries = animation entries (one per limb per frame, the game's g_animFrameData rows); usedw = 4-byte words up to the end of the last section (the console reads no more)

| Field | Type |
|---|---|
| `chr` | `uint8_t` |
| `flags` | `uint8_t` |
| `nlimbs` | `uint16_t` |
| `nverts` | `uint16_t` |
| `nfaces` | `uint16_t` |
| `nentries` | `uint16_t` |
| `nanims` | `uint16_t` |
| `usedw` | `uint16_t` |
| `bx` | `int16_t` |
| `by` | `int16_t` |
| `bz` | `int16_t` |
| `reserved` | `uint16_t` |

**CharLimb** (8 bytes) — the limb's vertices and faces (triangles, then quads, as the game stores them), in the racer's own index space

| Field | Type |
|---|---|
| `vfirst` | `uint16_t` |
| `vcount` | `uint16_t` |
| `ffirst` | `uint16_t` |
| `fcount` | `uint16_t` |

**CharVertex** (8 bytes) — model position (the file's shorts)

| Field | Type |
|---|---|
| `x` | `int16_t` |
| `y` | `int16_t` |
| `z` | `int16_t` |
| `reserved` | `uint16_t` |

**CharFace** (20 bytes) — the game's face slots 0x20..0x26 (triangles C B A A, quads D C B A) as racer vertex indices; u / t = the UV bytes in the same slot order; page 0 = PLAYER00, 1 = PLAYER01 after RemapCharacterTpages (track_init.c); flags = the game's byte 0x2E ((file flags * 2) | quad)

| Field | Type |
|---|---|
| `v0` | `uint16_t` |
| `v1` | `uint16_t` |
| `v2` | `uint16_t` |
| `v3` | `uint16_t` |
| `u0` | `uint8_t` |
| `t0` | `uint8_t` |
| `u1` | `uint8_t` |
| `t1` | `uint8_t` |
| `u2` | `uint8_t` |
| `t2` | `uint8_t` |
| `u3` | `uint8_t` |
| `t3` | `uint8_t` |
| `page` | `uint8_t` |
| `flags` | `uint8_t` |
| `reserved` | `uint16_t` |

**CharAnim** (4 bytes) — one animation file: its first entry and entries, in load order

| Field | Type |
|---|---|
| `first` | `uint16_t` |
| `count` | `uint16_t` |

**PackHeader** (32 bytes) — 32 bytes; flags: kind-specific

| Field | Type |
|---|---|
| `magic[4]` | `char` |
| `version` | `uint16_t` |
| `kind` | `uint16_t` |
| `nsec` | `uint16_t` |
| `flags` | `uint16_t` |
| `size` | `uint32_t` |
| `crc` | `uint32_t` |
| `pad0[12]` | `uint8_t` |

**SectionEntry** (12 bytes) — 12 bytes

| Field | Type |
|---|---|
| `id[4]` | `char` |
| `offset` | `uint32_t` |
| `size` | `uint32_t` |

**CourseInfo** (22 bytes) — flags bit0: vertex colours are replaced at load (Radiant Emerald); bit1: vertex and flat colours are baked for the GPU (P12, D41: TXMT, srconv/txm.py); nsrcdv = the decoration vertices of the source file (clusters copy shared ones: ndvtx can be more), which the game's loader counts (3 Random() draws each on Radiant Emerald)

| Field | Type |
|---|---|
| `course` | `uint8_t` |
| `flags` | `uint8_t` |
| `nparts` | `uint16_t` |
| `ndecs` | `uint16_t` |
| `npvtx` | `uint16_t` |
| `npfac` | `uint16_t` |
| `ndvtx` | `uint16_t` |
| `ndfac` | `uint16_t` |
| `ntref` | `uint16_t` |
| `nsubs` | `uint16_t` |
| `nblocks` | `uint16_t` |
| `nsrcdv` | `uint16_t` |

**Part** (28 bytes) — track part; origin in game axes (z negated): the cull centre, its vertices are world positions; index order = the file's (the logic indexes parts); txm = its two entries in TXMT (P12, D41): low byte A, high byte B, a vertex with rgb bit 15 maps through B

| Field | Type |
|---|---|
| `ox` | `int32_t` |
| `oy` | `int32_t` |
| `oz` | `int32_t` |
| `radius` | `uint16_t` |
| `vfirst` | `uint16_t` |
| `vcount` | `uint16_t` |
| `ffirst` | `uint16_t` |
| `fcount` | `uint16_t` |
| `sfirst` | `uint16_t` |
| `scount` | `uint16_t` |
| `txm` | `uint16_t` |

**Vertex** (8 bytes) — local position in game axes (z negated) + 15-bit colour r|g<<5|b<<10 (clamped byte >> 3, or the GPU colour baked by srconv/txm.py: P12, D41); a track part vertex's bit 15 picks its part's TXMT entry B

| Field | Type |
|---|---|
| `x` | `int16_t` |
| `y` | `int16_t` |
| `z` | `int16_t` |
| `rgb` | `uint16_t` |

**StripFace** (6 bytes) — track face f of a part uses vertices 2f, 2f+1, 2f+3, 2f+2 (slots 0..3); flags bits 0-2 = the file's, bit 7 = flat: the four colours differ by at most 16 of 255 per channel, `flat` = their mean as 15-bit colour (0 when not flat); `txm` = its part's entry in TXMT (P12, D41: a flat face's colour maps through it)

| Field | Type |
|---|---|
| `tref` | `uint16_t` |
| `flags` | `uint8_t` |
| `txm` | `uint8_t` |
| `flat` | `uint16_t` |

**Deco** (48 bytes) — decoration: position and pivot in game axes (z negated), rotation rx yaw / ry pitch / rz roll as the game holds it (4096 a turn); flags bits 8-15 = its entry in TXMT (P12, D41); flags bit1 = drawn from GRDF, not by the world (P12 WP3); flags bit0 = rotating (the game's mode 2: vertices = L(yaw, pitch, roll) local + pivot, culled at the pivot; else pivot + local, culled at the position); ccount clusters from DCLU[cfirst] (0: none; then faces and vertices are in the file's order)

| Field | Type |
|---|---|
| `px` | `int32_t` |
| `py` | `int32_t` |
| `pz` | `int32_t` |
| `kx` | `int32_t` |
| `ky` | `int32_t` |
| `kz` | `int32_t` |
| `rx` | `int16_t` |
| `ry` | `int16_t` |
| `rz` | `int16_t` |
| `radius` | `uint16_t` |
| `vfirst` | `uint16_t` |
| `vcount` | `uint16_t` |
| `ffirst` | `uint16_t` |
| `ntris` | `uint16_t` |
| `nquads` | `uint16_t` |
| `flags` | `uint16_t` |
| `cfirst` | `uint16_t` |
| `ccount` | `uint16_t` |

**DecoCluster** (16 bytes) — a piece of a large static decoration: sphere centre (local, as the vertices) and radius bounding its vertices; vertices vfirst.. and faces ffirst.., both relative to the decoration's; its faces use only its vertices (a vertex two pieces share is stored twice)

| Field | Type |
|---|---|
| `cx` | `int16_t` |
| `cy` | `int16_t` |
| `cz` | `int16_t` |
| `radius` | `uint16_t` |
| `vfirst` | `uint16_t` |
| `vcount` | `uint16_t` |
| `ffirst` | `uint16_t` |
| `nfaces` | `uint16_t` |

**DecoFace** (8 bytes) — vertex indices (relative to the decoration, 9 bits: low byte here, bit 8 in `hi` bit k for index k) in the game's slot order +0x20..+0x26; triangles repeat index 2 in slot 3; flags = the file's low 7 bits, bit 7 = quad

| Field | Type |
|---|---|
| `i0` | `uint8_t` |
| `i1` | `uint8_t` |
| `i2` | `uint8_t` |
| `i3` | `uint8_t` |
| `tref` | `uint16_t` |
| `flags` | `uint8_t` |
| `hi` | `uint8_t` |

**TexRef** (12 bytes) — UVs per slot (inclusive texels), in GP0 word order: word 0 = slot 0's UV + the CLUT word, word 1 = slot 1's UV + the texpage attribute (x/64, y/256, depth), word 2 = slots 2 and 3

| Field | Type |
|---|---|
| `u0` | `uint8_t` |
| `v0` | `uint8_t` |
| `clut` | `uint16_t` |
| `u1` | `uint8_t` |
| `v1` | `uint8_t` |
| `tpage` | `uint16_t` |
| `u2` | `uint8_t` |
| `v2` | `uint8_t` |
| `u3` | `uint8_t` |
| `v3` | `uint8_t` |

**GridInfo** (20 bytes) — ground grid (RenderPlayfieldGridD3D): corner (x0, z0) and the step of one tile along x and z, 1/16 world units (game axes, the game's floats rounded); tile (row r, column c) spans x0 + c sx .. + sx, z0 + r sz .. + sz at y = 0, its tile number TMAP[r * 256 + c], c and r < 128; rgb = the game's grid colour (0xE0 grey, 15-bit)

| Field | Type |
|---|---|
| `x0` | `int32_t` |
| `z0` | `int32_t` |
| `sx` | `int32_t` |
| `sz` | `int32_t` |
| `rgb` | `uint16_t` |
| `reserved` | `uint16_t` |

**GridLod** (8 bytes) — ground LOD page (P05b): texpage attribute (4-bit since P08: CLUT word + cell (v >> 6) * 4 + (u >> 6)) and CLUT word; its VRAM position. Tile (column c, row r) is texels (2c .. 2c + 1, 2r .. 2r + 1); index 0 is transparent (tile not drawn)

| Field | Type |
|---|---|
| `tpage` | `uint16_t` |
| `clut` | `uint16_t` |
| `x` | `uint16_t` |
| `y` | `uint16_t` |

**ImpInfo** (8 bytes) — impostor page (P05d, plan D22): texpage attribute (4-bit), impostors, its VRAM position

| Field | Type |
|---|---|
| `tpage` | `uint16_t` |
| `count` | `uint16_t` |
| `x` | `uint16_t` |
| `y` | `uint16_t` |

**Impostor** (12 bytes) — a far whole static decoration drawn as one quad: decoration index; zx = the depth (world units) from which it is at most 48 pixels across, the switch is max(zx, the runtime's share of the far distance); depth = the picture's depth D (a texel is D / cz pixels at depth cz); its CLUT word (16 colours, index 0 transparent); views vfirst.. (1, 4 or 8): the eye's yaw sector k of 8 around the decoration (0 +z, 2 +x, 4 -z, 6 -x, the nearest direction, boundaries at |dx| / |dz| = 106 / 256) uses view k % nviews

| Field | Type |
|---|---|
| `deco` | `uint16_t` |
| `zx` | `uint16_t` |
| `depth` | `uint16_t` |
| `clut` | `uint16_t` |
| `vfirst` | `uint16_t` |
| `nviews` | `uint8_t` |
| `reserved` | `uint8_t` |

**ImpView** (6 bytes) — one view: texels u .. u + w - 1, v .. v + h - 1 of the impostor page; (ox, oy) = its top-left corner in texels from the decoration's cull centre on screen (x right, y down)

| Field | Type |
|---|---|
| `u` | `uint8_t` |
| `v` | `uint8_t` |
| `w` | `uint8_t` |
| `h` | `uint8_t` |
| `ox` | `int8_t` |
| `oy` | `int8_t` |

**Sub** (12 bytes) — hidden-object sub-entry exactly as the game stores it: X, Z, -Y

| Field | Type |
|---|---|
| `x` | `int32_t` |
| `z` | `int32_t` |
| `ny` | `int32_t` |

**UiInfo** (4 bytes) — lang 0 = the language-free set (UI.PAK), 1..5 = ENG, FRE, GER, ITA, SPA (UI_<LANG>.PAK)

| Field | Type |
|---|---|
| `lang` | `uint8_t` |
| `npages` | `uint8_t` |
| `reserved` | `uint16_t` |

**UiEntry** (12 bytes) — page = index in gen/srui.h's page table; depth 4, 8 or 16 (a picture); flags bit0 = tint page (no CLUT in the pack: the console writes the game's tint ramp); offset / size = its KIND_TEX pack in this file (sector-aligned)

| Field | Type |
|---|---|
| `page` | `uint16_t` |
| `depth` | `uint8_t` |
| `flags` | `uint8_t` |
| `offset` | `uint32_t` |
| `size` | `uint32_t` |

**TexInfo** (8 bytes) — variant 0 normal, 1 snow

| Field | Type |
|---|---|
| `course` | `uint8_t` |
| `variant` | `uint8_t` |
| `nrects` | `uint16_t` |
| `ntiles` | `uint16_t` |
| `reserved` | `uint16_t` |

**Rect** (12 bytes) — VRAM upload: w x h halfwords at (x, y), pixel data at offset (from the start of the pack)

| Field | Type |
|---|---|
| `x` | `uint16_t` |
| `y` | `uint16_t` |
| `w` | `uint16_t` |
| `h` | `uint16_t` |
| `offset` | `uint32_t` |

**DoorGroup** (8 bytes) — P12c (plan D44): one group of ring doors (tools/ps1/srconv/doors.py): its item (g_itemStateTable row, activeFlag 0 = collected = the door opens), its opening counter (game/sr_course.c s_doorState: 0 g_animStateC8, 1 D0, 2 E0, 3 E4, 4 g_menuAnimY), its first DoorFace and count

| Field | Type |
|---|---|
| `item` | `uint8_t` |
| `state` | `uint8_t` |
| `first` | `uint16_t` |
| `count` | `uint16_t` |
| `reserved` | `uint16_t` |

**DoorFace** (12 bytes) — P12c: one face of a ring door: its index in PFAC (deco 0) or DFAC (deco 1); kind 0 = a quadrant (t0 closed, t1-t3 the opening's steps 1-3 by the counter), 1 = the ring sign (t0 closed, t1 / t2 the blink's two phases by g_animFrameCounter / 4, t3 = t0); t* index TREF

| Field | Type |
|---|---|
| `face` | `uint16_t` |
| `kind` | `uint8_t` |
| `deco` | `uint8_t` |
| `t0` | `uint16_t` |
| `t1` | `uint16_t` |
| `t2` | `uint16_t` |
| `t3` | `uint16_t` |

**GradVert** (12 bytes) — P12 WP3: one slot of a face the game textures with the gradient strips (Regal Ruin's start-line flags): decoration index, the slot's vertex in it, the UV the game writes (texels of the character page, strips at v 240-254, u 16 a strip), the file's vertex colour (before the weather's add); three records a triangle, in slot order

| Field | Type |
|---|---|
| `deco` | `uint16_t` |
| `vert` | `uint16_t` |
| `u` | `uint16_t` |
| `v` | `uint16_t` |
| `r` | `uint8_t` |
| `g` | `uint8_t` |
| `b` | `uint8_t` |
| `pad` | `uint8_t` |

**Sprite** (6 bytes) — P12 WP2: one frame of a particle on a course page (course.SPRITES): the game's page and the frame's top-left texel (u, v), size x size texels; tref indexes TREF (its UVs and VRAM place)

| Field | Type |
|---|---|
| `page` | `uint8_t` |
| `u` | `uint8_t` |
| `v` | `uint8_t` |
| `size` | `uint8_t` |
| `tref` | `uint16_t` |

**TexAnim** (12 bytes) — P12b (plan D42): one piece of a texture animation (tools/ps1/srconv/texanim.py): the game's descriptor (g_animDescTable row), its step count, its first TexAnimStep; the cell the faces sample, w x h halfwords at (dx, dy), which the console overwrites with the step's frame when the step changes

| Field | Type |
|---|---|
| `desc` | `uint8_t` |
| `steps` | `uint8_t` |
| `first` | `uint8_t` |
| `reserved` | `uint8_t` |
| `dx` | `uint16_t` |
| `dy` | `uint16_t` |
| `w` | `uint16_t` |
| `h` | `uint16_t` |

**TexAnimStep** (4 bytes) — the frame of one step of a piece: w x h halfwords at (sx, sy)

| Field | Type |
|---|---|
| `sx` | `uint16_t` |
| `sy` | `uint16_t` |

**SkyInfo** (12 bytes) — half-resolution 832x64, 8-bit: four 256x64 panels stacked at (x, y + 64p); CLUT 256 entries

| Field | Type |
|---|---|
| `course` | `uint8_t` |
| `tod` | `uint8_t` |
| `weather` | `uint8_t` |
| `reserved` | `uint8_t` |
| `x` | `uint16_t` |
| `y` | `uint16_t` |
| `clut_x` | `uint16_t` |
| `clut_y` | `uint16_t` |

**Sections of a course pack (kind 1)**

| Id | Record | Content |
|---|---|---|
| `INFO` | CourseInfo | counts |
| `PART` | Part | track parts |
| `PVTX` | Vertex | track part vertices |
| `PFAC` | StripFace | track faces as strips |
| `DECO` | Deco | decorations |
| `DVTX` | Vertex | decoration vertices |
| `DFAC` | DecoFace | decoration triangles and quads |
| `DCLU` | DecoCluster | pieces of the large static decorations (each culled on its own) |
| `TREF` | TexRef | texture references (VRAM positions final) |
| `SUBS` | Sub | hidden-object sub-entries |
| `POSN` | bytes | the seven position sections: 7 x u32 count, then the int32 triples as the game stores them (sections 1-6: X, Y, -Z; section 3 >> 12; section 7: s0, -s1, s2) |
| `TERR` | bytes | the .TER file, byte for byte |
| `TMAP` | bytes | the .MAP tile map, byte for byte (65,536) |
| `AIDT` | bytes | the AISTUFF file as LoadAI leaves it in memory (sections 1 and 2 byte-swapped) |
| `GRID` | GridInfo | the ground grid (not on Radiant Emerald) |
| `GVIS` | bytes | 120 bytes: tile t is drawn when byte t != 0 (the game's g_gridColorTable row) |
| `GTRF` | TexRef | 120 texture references, tile t: its cell t % 64 of ground page t / 64, its CLUT |
| `GLOD` | GridLod | the ground LOD page: far blocks of 4 x 4 tiles drawn as one quad (the texture pack uploads it; 4-bit, CLUT + cell (v >> 6) * 4 + (u >> 6), P08) |
| `TXMT` | bytes | P12 (D41): u32 n, then n entries (r, g, b: the mean opaque source texel, 8-bit) for each texture variant in turn (normal, then snow): what the tint maps through |
| `IMPI` | ImpInfo | the impostor page (only when the course has impostors; the texture pack uploads it) |
| `IMPO` | Impostor | impostors, by decoration index |
| `IMPV` | ImpView | impostor views |
| `IMPX` | bytes | one byte per decoration: its impostor, 0xFF none (padded to 4) |
| `DOOR` | DoorGroup | P12c: the ring doors' groups (absent when the course has none) |
| `DORF` | DoorFace | P12c: their faces, in group order |
| `SPRT` | Sprite | P12 WP2: the particles' frames on course pages (absent when the course has none) |
| `GRDF` | GradVert | P12 WP3: the faces drawn from the gradient strips (absent when the course has none) |
| `ENVM` | bytes | P11: the results' trophies (env models 1-6, srconv envmap.trophies_section): only in the results packs RES<n>.PAK |

**Sections of a texture pack (kind 2)**

| Id | Record | Content |
|---|---|---|
| `INFO` | TexInfo | counts |
| `RECT` | Rect | VRAM uploads |
| `PIXL` | bytes | pixel data of the uploads |
| `KEYM` | bytes | ground-tile key mask: 120 tiles x 32 rows x 32 bits (bit x of row y = key green) |
| `TANM` | TexAnim | P12b: the course's texture animation pieces (absent when it has none) |
| `TANS` | TexAnimStep | P12b: their steps, in piece order |

**Sections of a racer pack (kind 4)**

| Id | Record | Content |
|---|---|---|
| `INFO` | CharInfo | counts |
| `LIMB` | CharLimb | limbs |
| `CVTX` | CharVertex | vertices |
| `CFAC` | CharFace | faces |
| `LGHT` | bytes | lighting: 32 heading directions x nverts 15-bit colours (r | g << 5 | b << 10 of the GRD bytes >> 3), direction-major as the GRD file |
| `ANIM` | CharAnim | animation files |
| `FRAM` | bytes | nentries x (x, y, z, three angles): 9 bytes of 12-bit fields, or 6 x int32 when INFO flags bit0 |
| `FMAP` | bytes | P13: a menu pack's (INFO flags bit1) frame map: one uint16 per frame of the full pack, the frame's place in FRAM here (0xFFFF = not kept); absent in a full pack |

**Sections of a UI pack (kind 5)**

| Id | Record | Content |
|---|---|---|
| `INFO` | UiInfo | language and page count |
| `UDIR` | UiEntry | the pages; each is a KIND_TEX pack later in the file (its rectangles at most 16 KiB) |

**Sections of a sky pack (kind 3)**

| Id | Record | Content |
|---|---|---|
| `INFO` | SkyInfo | position |
| `PIXL` | bytes | 832x64 indices as four 256x64 panels (128 halfwords a row), then the 256-entry CLUT |

