# Memory map — the console image (P07, P08, P11)

Status: P07 measurement, 2026-11-18 (port `4b0c2ab`); P08's drawing race measured 2026-11-19; P11 WP4's overlay
measured 2026-11-20 (section "P11", first). Scope: main RAM of the game kind (`make -C source/ps1
GAME=1`: the shared game code on its fiber, no-draw data set D27), what the full race will add (P08–P11), and the
reserve against plan 77 §6. Host-side store sizes and pool peaks: `docs/ps1/memory-model.md` (P06).

Tools: `python3 -I tools/ps1/memmap.py build/ps1/game/sonicr.map [--md]` (link map by origin); `tools/ps1/ps1_trace.sh
NAME [--ds]` prints the run-time marks (heap peak, both stacks' free bytes) at the end of an input log.

## P11: the front end as an overlay (WP4, measured 2026-11-20)

**Layout** (`source/ps1/front.ld`, `front_end.ld`):

| Region | Address | Size |
|---|---|---|
| image (`.text` … `.sbss`) | `0x80010000` – image end | game kind 1,033 KiB |
| heap | image end – course arena (`__stack_start` is set to the arena, so nugget's allocator stops there) | game kind **402.8 KiB**, gametest 351.8 |
| course arena (`__sr_arena_course`, no longer a `.bss` pool) | `0x80177000` – `0x801ff000` | 544 KiB |
| boot frames (crt0, `main()`; the program runs on the `.bss` stack) | `0x801ff000` – `0x801fff00` (`__sp`) | 3.75 KiB |

P12c (plan D44, 2026-11-24): the ring doors' tables took Regal Ruin's pack to 559,104 B, so the arena is **546 KiB**
from `0x80176800`; the heap below it is 2 KiB smaller (gametest 374.3 KiB, was 378.4 after P12b). Details:
`ports/SonicR-ps1/docs/ps1/p12c-report.md`.

Between races the front end owns the arena:
- lists 0–40 KiB;
- scratch 40–64 KiB;
- the scene pack 64–192 KiB;
- **its code from 192 KiB on** (section `.front`, 78.7 KiB: `UI/FRONT.OVL` on the disc, left out of the EXE).

The overlay holds the text and rodata of the ten screen files, less what resident code reaches (`ovlgraph.py --ld`
writes `front_sections.ld` from the objects before each link):
- the course loads' `SetupD3DTexturesBegin` / `FinalizeD3DTextures`;
- `WaitForFrameCap`, `InitUVLUT`, the title texture setters;
- a string pool that front data points at.

That is 4.0 KiB kept resident. Front data and bss stay resident, so screen state survives a race.

Resident code enters the overlay only through the 16 `--wrap` stubs of `source/ps1/ui/overlay.c`. A stub reads the
file when it is absent (dropping the course) and flushes the I-cache. A course load marks it gone
(`sr_frontRaceLoad`). After every game-kind link, `ovlgraph.py --check` disassembles the ELF and fails on any jump into
`.front` from outside a stub: 16 jumps, all from stubs.

**Lever applied (behaviour-free, shared code under `SONICR_PS1`):** the save slots (`g_configSlotStorage`, 16 × 2,216
B = 34.7 KiB of `.bss`) are taken from the heap when a save file fills one, as the PC did (`screen_misc.c`). The console
has no save file before P14, so nothing is taken. P14 (memory card) gives back up to 10 × 2,216 B = 21.6 KiB with a
full card: P14 must recount the reserve. Twin and all 18 logs unchanged.

**Reserve as D31 counts it** (free = heap room − the race's heap peak, out of 2 MiB). Peaks from `ps1_trace.sh --ds`
(gametest; they include the input script's 8-byte runs, so they slightly overstate the game kind):

| Courses | Heap peak | Free (game kind, 402.8 KiB room) | Reserve | P10's projection |
|---|---:|---:|---:|---:|
| 1–3 (Resort Island, Radical City, Regal Ruin) | 206.4–211.2 | 191.6 | **9.4 %** | 9.1 % |
| 4–5 (Reactive Factory, Radiant Emerald) | 250.1–255.1 | 147.7 | **7.2 %** | 6.96 % |

Measured, no longer projected; D31's ~7 % is met on every course. Without the save-slot lever, courses 4–5 would be
5.6 %: the P11 front end's resident glue (2D layer, 3D drawers, page streaming, about 21 KiB) ate most of what the
overlay gave.

**P12b (2026-11-24): recount.** P12 and P12b took 15.3 KiB of resident image: baked course colours, texture
animations, the title's glitter, character select's roster read, and the loading icon (8.0 KiB). That put courses
4–5 at 6.5 %. The user chose D31's ghost cap (plan D43): `g_taGhostSource` 64 → 24 KiB (`SR_GHOST_SHORTS`).

| Courses | Heap peak | Free (game kind, 427.5 KiB room) | Reserve |
|---|---:|---:|---:|
| 1–3 | 206.0–210.9 | 216.6 | **10.6 %** |
| 4–5 | 249.8–254.7 | 172.8 | **8.4 %** |

**Round trips** (`menu_roundtrip`: ten Grand Prix races quit from the pause menu, 11 overlay loads, the test kind
counting the allocator's blocks): the heap in use is 200.7 KiB at every return to the menus, and the break stays at
201.6 KiB. No leak.

**Load time.** Reading `FRONT.OVL` takes 25–26 vertical blanks (0.42 s) at each return to the menus or the results.
A race start costs nothing more: the front end already dropped the course in WP2.

## P08: the drawing race (measured 2026-11-19)

The game kind now draws: racer packs on the heap, two primitive buffers, the HUD and object lists.

| Image | End | Heap room at 2 MiB |
|---|---|---|
| game kind (`GAME=1`) | `0x801acf54`, 1,715.8 KiB with the BIOS area | 332.2 KiB |
| gametest (+ oracle layer, trace sink, read log, perf records on the heap when paced) | `0x801bb324`, 1,772.8 KiB | 275.2 KiB |

Largest arrays (game kind):
- course arena 544;
- primitive buffers 183 (2 × 23,424 words);
- object structs 76.5;
- ghost recording 64;
- config slots 34.7;
- scene object 22.4;
- sine table 20;
- foot-shadow store 20.

**Heap break per race.** It is gametest's peak (`ps1_trace.sh --ds`, all 12 logs) less the input script, 8 B a
run. Most of it is the five racer packs and the course's working set.

| Courses | gametest peak | game kind | Free at 2 MiB | With the front end as an overlay (P11, −82, as D31's projection counts it) |
|---|---:|---:|---:|---:|
| 1–3 (Resort Island, Radical City, Regal Ruin) | 221.9–226.7 | 216.5 | 115.7 = 5.6 % | 197.7 = **9.7 %** |
| 4–5 (Reactive Factory, Radiant Emerald) | 265.6–270.6 | 260.0 | 72.2 = 3.5 % | 154.2 = **7.5 %** |

Against D31's accepted ~7 %: met on every course once the front end is an overlay. The 16 KiB of SPU / CD transfer
buffers still inferred in the projection would bring courses 4–5 to about 6.7 %. That is where the ghost cap
(up to −48 KiB, the user's choice by D31) becomes the deciding lever: P09 / P10, when the sound buffers are real.

**Stacks.** The main stack (8 KiB, the renderer's) keeps at least 3,464 B free (race 5). The game stack (8 KiB,
the fiber) keeps 3,328 B free.

**Levers applied in P08:**
- the D31 set at WP0 / WP1 (racer stores to a sink, stacks 8 / 8 KiB, 2 KiB placeholder arenas, the logo's
  env-map models out of the no-draw build);
- WP5's 8-byte input runs (gametest);
- WP7, behaviour-free:
  - the P05 bench's lap records out of the game kinds (`kLapFrames` 1, −19 KiB);
  - the disc scan's directory queue on top of the course arena at boot, given back after the walk (−8 KiB);
  - the PC sampler's histogram from the heap in `--prof` runs only (gametest −8 KiB).

These paid for the primitive buffers growing from 20,480 to 23,424 words: race_course1's worst frame, the start
grid, needs 22,752, and no face is dropped now (it was 227 in the worst frame).

## The P07 image (measured)

| Group | .text | .rodata | .data | .bss | KiB |
|---|---:|---:|---:|---:|---:|
| shared game code | 230.4 | 94.9 | 33.9 | 637.7 | 996.8 |
| P03–P05 program (arenas, stack, scene, pack reader, world renderer) | 16.6 | 25.4 | 0.0 | 629.9 | 672.0 |
| console glue (fiber, CD files, course loader, key mask) | 11.7 | 8.3 | 0.0 | 57.5 | 77.5 |
| psyqo (+ EASTL, nugget libc) | 32.2 | 1.6 | 1.3 | 3.1 | 38.3 |
| shared: twin stand-ins (null renderer, mixer stand-in) | 2.4 | 0.0 | 0.6 | 21.7 | 24.7 |
| libgcc (soft float, 64-bit) | 23.9 | 0.3 | 0.0 | 0.0 | 24.2 |
| console C library (`source/ps1/libc`) | 5.4 | 0.0 | 0.0 | 0.7 | 6.2 |
| **total** | 322.7 | 130.5 | 35.8 | 1,350.6 | **1,839.6** |

Image end `0x801dc304`: 1,904.8 KiB from `0x80000000` with the BIOS's 64 KiB, **143.2 KiB left for the heap**. The
test kind (gametest, + oracle layer, trace sink, PC sampler) ends at `0x801eec4c`, 68.9 KiB left.

Largest arrays: course arena 544 · racer vertex store 232 (`SR_VERTEX_ENTRIES` 3,712 under NODRAW: the ten
racers) · racer faces 96 · object structs 76.5 · ghost recording 64 · config slots 34.7 · scene object 22.4 · sine
table 20 · foot-shadow store (stand-in) 20 · player data 17.8 · ring spawns 16 · both stacks 16 each · resident and
screen arenas 16 each (placeholders in the game kinds) · ground key mask 15.

### Run-time marks (DuckStation, SCPH-101, every input log)

| Mark | Value | Basis |
|---|---|---|
| Heap peak | 18.0–18.2 KiB in the logs without a long script and in the attract demos; 39.3 KiB on race 5, of which 21.3 KiB is the test kind's input script (1,361 runs × 16 B) → **the game's own heap peak is about 18 KiB** | `g_srHeapPeak`, every trace row and at the end |
| Game stack (fiber, 16 KiB) | 11,248 B never written: **5.1 KiB used** | paint scan, `g_srFiber[3]` |
| Main stack (16 KiB) | 15,212 B never written: **1.2 KiB used** | paint scan of `g_ps1Stack` |
| Pools | no overflow in any log (`SR_POOL_CHECK` stops the console); peaks as measured on the twin | `docs/ps1/memory-model.md`, `tools/ps1/twin/peaks.sh` |

The game stack could go to 8 KiB (−8 KiB) and the main stack to 4 KiB (−12 KiB) with room to spare; kept until
P08's renderer runs on the main stack.

## The race on the console (projection, plan 77 §6)

P06's table (1,912 KiB, reserve 6.6 %) with its inferred rows replaced by the console's own numbers. MEASURED =
this image; P06 = measured on the twin; plan = plan 77 §6 or a later phase's figure.

| Main RAM | KiB | Basis |
|---|---:|---|
| BIOS area | 64 | fixed |
| Code and constants, everything linked (`.text` + `.rodata` + `.data`) | 489.0 | MEASURED (P06 counted 395 shared + 80 inferred for the rest = 475) |
| − front end as an overlay (P11) | −82 | P06 |
| Course arena (largest pack) | 544 | MEASURED |
| Resident and screen arenas | 32 | MEASURED, **not in P06's table** |
| Racers: today 328 in their PC form (vertex 232 + faces 96); P08's packs: models and animations 218 + lighting at 15 bits 104 | 322 | plan (P08, D19, D24) |
| Object structs, ghost recording, ground key mask | 155.5 | MEASURED (76.5 + 64 + 15) |
| Stacks, game + main | 32 | MEASURED |
| Scene and application objects (`g_scene`, `g_app`) | 34.5 | MEASURED, **not in P06's table** |
| Other arrays (shared small arrays, stand-ins, CD tables, libc) 225.4 − the front end's 77 (overlay) | 148.4 | MEASURED − P06 |
| Heap peak | 18 | MEASURED, **not in P06's table** |
| Primitive buffers ×2, ordering tables | 250 | plan (P05 worst tick + 25 %) |
| SPU / CD transfer buffers | 16 | INFERRED |
| **Total** | **2,023.4** | **reserve 24.6 KiB = 1.2 %** |

Against P06's 1,912: +14 code, +32 arenas, +34.5 scene objects, +18 heap, +11 other arrays (the rest equal).

### Levers

| Lever | KiB | Cost |
|---|---:|---|
| Stacks at their measured use + margin (game 8, main 4) | −20 | none (re-measure with P08's renderer) |
| Object structs sized for the race (896 entries, P06) once the title scene is an overlay | −17 | none in a race |
| Scene object: the P05 bench's members compiled out of the game kinds (estimate) | about −15 | none |
| Primitive buffers at the measured 60 % worst instead of + 25 % (P06) | about −40 | less margin for P09's effects |
| Resident / screen arenas folded into the course arena's tail or the overlay region | up to −32 | design work in P08 / P11 |
| **Behaviour-free subtotal** | **about −124** | → reserve about 149 KiB = **7.3 %** |
| Ghost recording at the longest race's length (5,210 shorts of 32,768) | up to −48 | the game's own limit for very long races: **user choice** |
| With the ghost cap | about −172 | → reserve about 197 KiB = 9.6 % |

The plan's rule is a 10 % reserve. Even with every lever above, including the ghost cap, the race lands just under
it (9.6 %), and 7.3 % without the ghost cap: plan 77's stop "reserve under 10 % after the behaviour-free levers" —
presented to the user at the end of P07 (report §Stops).
