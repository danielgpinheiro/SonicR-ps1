# P12c report: play-test fixes, second round

Status: done 2026-11-24 (fully autonomous). Brief: `PS1/docs/ports/sonic-r/execution/p12c-play-test-fixes-2.md`.
Plan decision: D44.

The user played the licensed disc of P12b (port `6333105e`) and found two things. First, character select still
loaded on the first move (Sonic → Tails), then never again. Second, on Resort Island the 50-ring Emerald door played
its sound and let the racer through, but stayed drawn closed.

| Item | Result | Port |
|---|---|---|
| Character select | the roster is read with the screen's opening read; 0 reads on any move, the first included | `0953b75` |
| Ring doors | the doors open on every course: each door face's texture reference is switched from the game's own state (D44) | WP2 commit |

**Verification (2026-11-24, DuckStation SCPH-101 host, gametest):**
- Every log (22, the new `race_course1_door` included) is equal to the oracle: the trace, the sound log and the menu log.
- The twin passes on every log.
- `srconv check` passes, and fails with the door tables off on all five courses.
- `make dist` builds the release image (`14ea2aa2…`). The game kind boots through SCPH-101 to the attract demos' race
  (`ds_boot.sh --kind game`, 24,000 frames, PASS).

**The licensed disc** (game kind, port `58e854a1`): `~/Files/Sonic R PS1 (58e854a1)/` (`SonicR.bin` + `.cue`,
`SHA256SUMS`; image `cf6dc55c…`).
- Sectors 0–11 carry `data/LICENSE.DAT` (user data and subheaders equal).
- It boots through SCPH-101 with the full BIOS intro to the attract race: 19 checks pass, 0 fail, no CRC, stack or
  guard fault.
- `ds_boot.sh`'s last check samples only the final frame's vertical blanks. The BIOS intro moves the run by about 5
  frames, so at 24,000 and 24,090 frames that sample lands on one of the attract race's ~2,040 slow frames
  (3 vertical blanks; 30 fps is P16's, D32), and at 24,030 it PASSes. The game disc passes at 24,000.

## WP1: character select's first move

**Cause.** P12b WP2 read the roster through `menuSet` only when a menu block already existed. When the screen
opened, an earlier screen or the last race could have left the first racer in the block. `sr_racersMenuModel` then
found it and returned before reading the roster, so the roster was read at the first move. `menu_tour` measured
that move at 172 vertical blanks, about 3 s: the user's loading.

**Fix** (`source/ps1/game/racers.c`). A flag (`s_roster`) records whether the block holds character select's
roster. When character select asks for a racer (`all`), the early return now needs that flag too, so the screen's
opening read always takes the whole roster. The flag is cleared when the block is read or dropped.

**Gate.** `ps1_trace.sh` counts character select's reads after it has shown a racer (`g_srRacerReads[8]`, test build).
It fails when that count is above 0.

| Log (DuckStation, gametest) | Move reads | Opening read, longest |
|---|---:|---:|
| `menu_tour` | 0 (was 1, 172 vertical blanks) | 71 vertical blanks |
| `menu_roundtrip` | 0 | 200 vertical blanks (a roster read at each entry to character select) |
| `race_course1_door` | 0 | 72 vertical blanks |

- The opening read already shows the loading icon (D39).
- Proof: with the flag's test removed (`if (s_model[c].info && 1)`), `menu_tour` FAILs with "character select read the
  racers on 1 move(s)", at 172 vertical blanks.
- Heap: the roster now sits in the menu block from the opening. The front end's heap peak is 351–358 KiB (gametest
  `menu_roundtrip`: free 27.1 KiB; `menu_credits`: free 16.8 KiB). The race drops the menu block before it loads
  (`sr_racersDropMenu`), so the race's reserve is not touched.
- The opening read was measured on gametest only. The game kind reads the same files, through the same path.

## WP2: the ring doors open (plan D44)

**Cause.** The game's logic opens a door (`CollectibleCollision`, `player_movement.c`): it takes the rings, swaps the
collision masks and clears the item's `activeFlag`. The drawing is done by `AnimateTrackGeometry`
(`camera_per_track.c`), which:
- plays the door SFX (0x21 + 0x1A);
- moves the UVs of the faces that `InitAnim*` registered (`track_anim_init.c`), on the course's extra page:
  - pass 2: the four quadrants go to the open picture in three steps;
  - pass 1: the ring sign then blinks every fourth frame.

Under D26 the console keeps no face lists, so nothing was registered. The sound and the way through came from the
logic, but the picture never changed. Every course has these doors: 12 groups, 227 faces.

**Design.** The console does what the game does to the faces, by switching each door face's texture reference.
It does this from the game's state, every race frame, before the world is drawn. No game code changed.

- **Converter** (`tools/ps1/srconv/doors.py`). It reads `InitAnim*` and `UpdateTrackWorld_*` from the game's source
  (the door objects, mode, group and state counter), and the offset tables from `camera_per_track.c`. It then finds
  the faces each registration takes, with the same tests as `RegisterQuadBlock` / `ScanAnimatedObject`. For each
  face it makes one face per step, with that step's UVs. These step faces join the course's texture blocks
  (`course.all_faces`), so the open pictures reach the atlas.
- **Pack (format 11).**
  - `DOOR`: one row per group: its item, its state counter, and its faces.
  - `DORF`: one row per face: the face's index in `PFAC` / `DFAC`, its kind, the closed TexRef, and the step
    TexRefs.
  - Sizes: 16–24 B of `DOOR` and 420–672 B of `DORF` per course, plus the step TexRefs in `TREF`.
- **Console** (`game/sr_course.c` `sr_courseDoors`, called from `demo.cpp` before `m_world.draw`). For each group:
  - while the item's `activeFlag` is not 0, the door is closed (t0);
  - otherwise a quadrant face takes step `g_animState*` (1–3, clamped);
  - a sign face takes phase `(g_animFrameCounter >> 2) & 1`.
  - It writes the face's tref. The renderer reads the tref from the pack at draw time (`world.cpp`, `hot.S`).
  - A new race re-reads the pack and the game resets its items, so the doors show closed again.
- **Impostors.** `impostor.candidates` skips decorations that hold door faces, so a door is never frozen in an
  impostor picture. Impostors stay off by default (D23).

**VRAM (`srconv.door_layout`).** The open pictures need room on each course's texture pages. The converter tries
`DOOR_LEVELS` in order:
1. the doors' blocks at the depth their error asks;
2. 8-bit;
3. 4-bit;
4. then the same three with only the last step (the door opens at once).

It takes the first level whose D42 animation frame counts equal the layout without doors. If no level fits, it stops
the build (a plan stop). Results: Island 8-bit, City 4-bit, Ruin natural, Factory 4-bit, Emerald natural. No course
needed the last-step fallback, and no D42 frame was cut. Step errors against the source page (`srconv check`):
- mean 0.51–1.20;
- the 4-bit quadrant blocks p99 ≤ 6.5;
- the sign block 0.23.

**Memory.** With the tables, Regal Ruin's pack is 559,104 B, 736 B over the 544 KiB arena. The arena is now
**546 KiB** (`memplan.h`, `front.ld`, `arena.cpp`, `check.py`'s limit). The other packs keep their sector sizes:
- CRS1 501,760;
- CRS2 557,056;
- CRS4 546,816;
- CRS5 409,600.

The game kind's heap room goes from 427.5 to 425.4 KiB (the arena's 2 KiB and the door code). The race heap peaks are
unchanged (`race_course2` 209.9 KiB in use at the race load, `race_course5` 253.8).

| Courses | Race heap peak | Free (425.4 KiB room) | Reserve (D31) |
|---|---:|---:|---:|
| 1–3 | 206.0–210.9 KiB | 214.5 KiB | 10.5 % |
| 4–5 | 249.8–254.7 KiB | 170.7 KiB | **8.3 %** |

**Guards.**
- `srconv check`, for each course and variant:
  - every registered door face has a `DORF` row with the right face, decoration flag, kind and closed TexRef;
  - each step's TexRef samples the source page at that step's corners (mean ≤ 2.0, key texels kept).
  - With the door tables off, all five courses FAIL ("52 of 52 ring door faces have no DORF row", …).
- `ps1_trace.sh` (test build, `g_srDoor`): it prints the groups opened, the race frames with a door open, the step
  TexRefs written, and the oracle's door SFX. It FAILs when the oracle opened a door but the console wrote no step.
  Proof: see "Console guard proof" below.

**A new log: `race_course1_door`** (`tests/ps1/inputs/race_course1_door.txt`, 720 lines). It is a Grand Prix on
Resort Island through the 50-ring door, recorded by `record_race.sh`'s method: the autopilot on racer 2's line, two
laps long. Lap 2 takes a detour from (4721, 1637) through the door at (6654, 1463) and the passage, then back to the
line at (4182, −1847).
- The first detour crossed the type-4 ring launcher, which spends up to 50 rings (SFX 0x1F), so it starts later.
- The door opens at tick 2035 (54 → 4 rings, SFX 0x21 at frame 2786).
- Three laps in 3,338 ticks, first place. The replay is the autopilot run (3,594 rows, 0 differences).

| Log (DuckStation) | Door groups opened | Race frames with a door open | Oracle door SFX |
|---|---|---:|---:|
| `race_course1_door` | 0x2 (the 50-ring door) | 488 | 1 |
| `race_course2` | 0x2 | 941 | 2 |
| `race_course5` | 0x3 | 616 | 3 |
| `attract` | 0x2 (Radiant Emerald) | 85 | 1 |
| `menu_credits` | 0x3 | 588 | 4 |

The other 17 logs open no door in the oracle, and none on the console.

**Pictures** (`ps1_shots.sh --ref`, the game's frame left and the console right; scratch, deleted):
- `race_course1_door` rows 2028–2060: at row 2036, both sides show the Emerald door open, with its dark passage behind
  the frame. At 2048 and 2060 the racer is in the passage on both sides.
- `race_course2` rows 2042–2062 and `race_course5` rows 3120–3760: the camera is behind the racer as it goes through,
  so the door faces are out of view. The frames match the game's, and the counters above show the switching.
- A picture of a door closed again after a restart was not taken. Two things cover it instead:
  - the console writes t0 whenever the game's `activeFlag` is set;
  - the attract run plays four races with a door opened in one, and every race is equal to the oracle.

### Console guard proof

With the `sr_courseDoors()` call removed from `demo.cpp` (a scratch edit, restored), `race_course5` on DuckStation
FAILs: "the game opened a ring door (3 door SFX) but no door face switched to an open step". Rebuilt with the call,
it PASSes again (groups 0x3, 20,664 step TexRefs written).
