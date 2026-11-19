# Memory map — the console image (P07, P08)

Status: P07 measurement, 2026-11-18 (port `4b0c2ab`); P08's drawing race measured 2026-11-19 (section "P08", first). Scope: main RAM of the game kind (`make -C source/ps1
GAME=1`: the shared game code on its fiber, no-draw data set D27), what the full race will add (P08–P11), and the
reserve against plan 77 §6. Host-side store sizes and pool peaks: `docs/ps1/memory-model.md` (P06).

Tools: `python3 -I tools/ps1/memmap.py build/ps1/game/sonicr.map [--md]` (link map by origin); `tools/ps1/ps1_trace.sh
NAME [--ds]` prints the run-time marks (heap peak, both stacks' free bytes) at the end of an input log.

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
