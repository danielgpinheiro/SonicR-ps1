# P04-A report — converter `srconv`: the world (courses, textures, skies)

Date: 2026-11-15. Brief: `PS1/docs/ports/sonic-r/execution/p04-converter.md` (work packages 1–3 and 7; the approved
plan split P04 into A now and B after gate G2). Result: **done.** One host tool converts the five courses, their
texture sets and their skies into packs the console uses in place; every pack is validated against the source, the
VRAM plan of every course and variant has no overlap, every course pack fits the RAM plan, a host preview of the
converted data matches the oracle's views, and the console reads, checks and uploads Resort Island's packs from
its disc.

## Pins and commits

As `docs/ps1/pins.md`. Commits on `ps1`: `71a1df1` (container, course, textures, VRAM, check), `7015f62`
(preview), `cf07990` (console load test), and the commit that carries this report.

## What exists

- `tools/ps1/srconv/` (Python standard library): `srconv.py` (commands `all`, `course N`, `check`,
  `vram [--map]`, `preview N --pose K`, `vramcrc`, `header`, `doc`), `formats.py` (every record and section, the
  single definition), `course.py` (course file → parts, decorations, positions, terrain, tile map, AI), `tex.py`
  (blocks, 16 / 256-colour quantisation, page layout, CLUTs, ground tiles, skies), `check.py`, `preview.py`.
- `source/ps1/gen/srpack.h` (generated: records, section ids per kind), `source/ps1/pack.{hh,cpp}` (pack check,
  section lookup, VRAM upload from the frame loop, readback CRC in the test build), the load test in
  `source/ps1/main.cpp`.
- `docs/ps1/asset-format.md`: the format, VRAM layout and conventions.

## The packs

| Course | `CRSn.PAK` | of the course budget 538,624 B | Track faces (flat) | Decoration faces | Texture refs | `TEXnN` / `TEXnS` |
|---|---:|---:|---|---:|---:|---|
| Resort Island | 473,088 | 88 % | 3,879 (1,031 = 27 %) | 7,723 | 599 | 299,008 / 299,008 |
| Radical City | 520,192 | 97 % | 6,110 (1,890 = 31 %) | 8,272 | 370 | 299,008 / 299,008 |
| Regal Ruin | 536,576 | 99.6 % | 4,803 (2,183 = 45 %) | 8,475 | 895 | 331,776 / 331,776 |
| Reactive Factory | 526,336 | 98 % | 6,037 (2,544 = 42 %) | 8,329 | 430 | 299,008 / 299,008 |
| Radiant Emerald | 389,120 | 72 % | 8,968 (0: colours replaced at load) | 4,817 | 324 | 151,552 / — |

The course budget is the plan's §6 row: 561 KiB less the 35 KiB of strip faces = 526 KiB = 538,624 bytes. The
texture and sky packs only pass through RAM at load (staged in the course arena before the course pack, then
uploaded); they are not resident. 37 sky packs of 67,584 bytes. Two runs: identical hash lists (51 packs).

Strip faces save 6 bytes a face against the 12-byte form: 22.7 / 35.8 / 28.1 / 35.4 / 52.5 KiB (Island, City,
Ruin, Factory, Emerald), the −23 to −53 KiB the plan counted. Decoration faces are 8 bytes, not the 12 the
plan's arithmetic assumed (9-bit indices, low bytes plus one byte of high bits): without that Regal Ruin would be
33 KiB over and City / Factory 4–20 KiB over. **Regal Ruin leaves 2,048 bytes of the course budget**: nothing
may grow in the course pack without a cut elsewhere (P06 sets the arena from these sizes).

Biggest sections (Factory): part vertices 104 KiB, decoration vertices 102, terrain 62, decoration faces 65, tile
map 64, track faces 35, AI 22, parts 17, positions 17.

## Textures and VRAM

| Course | Blocks 4-bit / 8-bit | Pages 4-bit / 8-bit | Slots used of 22 | 16-colour CLUTs used / free |
|---|---|---|---:|---|
| Resort Island | 106 / 62 | 2 / 2 | 10 | 226 / 362 |
| Radical City | 61 / 77 | 2 / 2 | 10 | 181 / 407 |
| Regal Ruin | 45 / 99 | 1 / 3 | 11 | 165 / 407 |
| Reactive Factory | 57 / 65 | 2 / 2 | 10 | 177 / 411 |
| Radiant Emerald | 90 / 19 | 2 / 1 | 6 | 90 / 514 |

Slots include the ground tiles (2) and the sky (2). Error of the colour reduction in 5-bit steps (mean per block,
then over blocks): 4-bit blocks 0.17–0.61 average, every block within the 4-bit line (mean 1.0, 99th percentile
4.0) by construction; 8-bit pages 0.37–0.79. Ground tiles are all 4-bit (one CLUT per tile, as the game's
layout); over the 4-bit line: normal sets 1–28 tiles, snow sets 29–76 of 120 (worst p99 12 steps, City normal):
P09 judges them in the picture and may move the worst to 8-bit (at least 10 slots stay free). Skies at 256 colours: mean error
0.01–0.91, p99 at most 3.6. The rain-day rainbow is composited into the day / rain sky as the game draws it.
`srconv check` samples every face's four corner texels through the simulated VRAM: mean error 0.17–0.73 steps,
**0 transparency mismatches** in every course and variant. `srconv vram`: no overlap, everything inside VRAM.

## Preview

`srconv preview` draws a course from its packs with the console's rules (15-bit colour, CLUT lookup through the
simulated VRAM, affine UVs, index 0 transparent, Gouraud or the pack's flat colour, painter's order, faces with a
vertex behind the near plane left out, far distance at level 2 = 60 % with the fade band of
`InitFarClipAndFog`). 25 previews (5 poses a course, `tests/ps1/poses/courseN.csv`) were looked at beside the
oracle's outline pictures of the same frames, then deleted (game pixels):

- **Geometry**: a red overlay of the projected pack faces on oracle frame 3560 of Resort Island lies on the
  oracle's own outlines (hill, rock walls, palm, track edges); every other pose shows the same silhouettes in both
  pictures — the transform, the axes and the decoration pivots are right.
- **Texture placement**: track, grass, rock, stone walls and floor tiles sit on the faces they belong to; signs,
  barriers, hazard stripes, checkered start lines and Regal Ruin's pillar and signposts read correctly. No seam
  was noticed at the previews' 320×240; the texel-edge rule is checked numerically by `srconv check`.
- **Transparency**: palm fronds, trees and Regal Ruin's fence mesh are cut out (key green = index 0); no key
  colour shows.
- **Not drawn by the preview, by design**: the ground grid (tile map + tiles), the sky, racers, the rotation of
  rotating decorations, and faces cut by the near plane (the background shows there; the console clips them in
  P05). Radiant Emerald is drawn grey: its vertex colours are random at load in the original.

## Console load test

The boot reads `TEX1N.PAK`, `SKY1DC.PAK` and `CRS1.PAK` (mastered on the disc by `mkdisc.sh` when
`build/ps1data` exists) one after the other into the course arena, checks each (`packCheck`), and hands the first
two to the frame loop, which uploads them to VRAM; the test build then reads every uploaded rectangle back
(GP0 C0h) and CRCs it.

| Run | TEX1N 299,008 B: read / check / upload | SKY1DC 67,584 B | CRS1 473,088 B: read / check | VRAM readback CRC | Boot tests |
|---|---|---|---|---|---|
| PCSX-Redux, OpenBIOS, test build | 71 / 14 / 16 vbl | 25 / 3 / 3 | 105 / 24 | `6cc6ffb6`, `b58fa40a` = `srconv vramcrc` | `3f` / `00` PASS |
| PCSX-Redux, OpenBIOS, release | 70 / 14 / 0 | 25 / 4 / 0 | 104 / 24 | (test build only) | PASS |
| PCSX-Redux, SCPH-101, release | 70 / 14 / 0 | 25 / 4 / 0 | 104 / 24 | | PASS |
| DuckStation host, SCPH-101, release | 62 / 13 / — | 17 / 3 / — | 96 / 22 | | PASS |

Reading runs at 123–144 sectors a second (the 2× drive's 150 less the seeks); Resort Island's packs together take
about 3.4 seconds to read and 0.7 seconds to check (the CRC is table-driven; the check could be dropped from release
loads later, it is kept while formats move). Course arena high-water mark 473,088 bytes of its 524,288-byte
placeholder; **Regal Ruin's 536,576 would not fit the placeholder** — P06 sizes the arena from the packs.
Release EXE 61,440 bytes (`.text` 46,512, `.rodata` 10,396, `.data` 2,432, `.bss` 734,620).

## Exit gate

| Check | Result | Evidence |
|---|---|---|
| Five courses and their variants convert | **PASS** | `srconv all`: 5 course, 9 texture, 37 sky packs (`build/ps1data/srconv.log`) |
| Deterministic | **PASS** | two runs, identical `hashes.txt`; again after the system-slot change |
| Logic data bit-exact | **PASS** | `srconv check`: `TERR`, `TMAP`, `AIDT` equal to the files / `LoadAI`'s buffer; `POSN`, `SUBS` equal to an independent rebuild |
| VRAM plans fit | **PASS** | `srconv vram --map`: 9 plans, no overlap |
| RAM plan holds | **PASS** with a note | every course pack ≤ 538,624 B; Ruin with 2 KiB left |
| Preview right | **PASS** | 25 previews looked at (above), deleted |
| Console reads its pack | **PASS** | table above; `make test` PASS (boot tests, pad, stop path); `make dist` PASS |
| Nothing derived in git | **PASS** | `git status --short --ignored`: packs, previews, discs under `build/` only; scratch pictures deleted |
| Oracle untouched | **PASS** | `oracle_gate.sh`: 11 of 11 SAME |

## Differences from the brief and the approved plan

1. **P04 split** (approved with the plan): characters, screens and fonts, sound, the disc list (`srconv disc`) and
   the shared VRAM sets (racers, items, HUD) are P04-B, after gate G2.
2. **Decoration faces 8 bytes**, not 12 (above): needed for Ruin to fit.
3. **No far-distance / fade / variant fields in the course pack**: the game computes them from its settings at
   race start (`InitFarClipAndFog`); the pack carries what is per course only. Snow and normal textures are separate
   texture packs; the course pack is shared by both.
4. **No `overrides.toml`**: the 4-bit / 8-bit choice is made per block by the error line on every variant, and no
   block needed an override.
5. **Visibility aid**: not built; P02 did not show the need (P05 decides with console numbers).
6. **Load test**: Resort Island only; the other courses are checked by `srconv check` on the host (same reader
   rules) until their phases.

## Found on the way

- **psyqo timer re-entrancy**: `GPU::pumpCallbacks()` erases an expired timer only after its callback returns. A
  coroutine resumed by `co_await gpu().delay()` that then calls anything blocking (`readSectorsBlocking`,
  `uploadToVRAM` — both pump callbacks) is resumed a second time by the same timer while it is running. Seen as a
  corrupt sky pack read (status `magic`) followed by `readSectorsBlocking called with pending action`. The loader
  now waits for the frame loop through an awaiter resumed from the kernel's callback queue, which pops each entry
  before running it (`source/ps1/pack.hh`). Rule added to `AGENTS.md`.
- **VRAM uploads only from the frame loop**: psyqo allows one GPU DMA at a time (`uploadToVRAM` asserts), and the
  previous frame's chain may still be going; `packService()` waits for the chain, then uploads.
- **psyqo's system font sat inside the sky area** (960,464) and the P03 demo texture inside the atlas (640,0):
  both moved to a reserved system slot at (960,0), which `srconv vram` now checks.
- The boot now ends near vertical blank 700 (four seconds of reads): `run.sh` runs 900 vertical blanks and the
  selftest's pad script starts at 770, ten vertical blanks before each read (a frame's phase is not fixed).
- Two Factory faces have every UV byte at 255 (edge 256); the corner rule clamps to texel 255.
- Section 7 of every course's position data is one entry short of its count (51): stored as zeros (the game reads
  undefined values there; the logic reads only the first entries).

## Known gaps (later phases)

- **Texture animations** (`RegisterAnimPolygons`): faces that switch pages by keyframe tables (water, lights) use
  their first frame; the other frames' cells are not yet collected (P05 / P09).
- The ground grid and its key mask are converted and uploaded but drawn nowhere yet (P05).
- Radiant Emerald's random vertex colours are a runtime rule (P05 / P12); its faces are never flat in the pack.

## Not done here (by plan)

P04-B: characters (models, animations, 15-bit lighting tables, D19), items and effects, HUD and fonts, screens in
five languages, sound banks, CD-DA tracks, the disc list.

## Next

P05 (world renderer bench on Resort Island, gate G2): its plan is presented in plan mode first.
