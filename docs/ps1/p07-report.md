# P07 report — the game core on the console

Status: done 2026-11-18; memory stop answered the same day (plan D31: levers in P08) (WP0–WP6; port `00da554`, `0152347`, `e4e608b`, `4b0c2ab`).
Scope: brief `PS1/docs/ports/sonic-r/execution/p07-game-core-on-ps1.md`, plan
`PS1/docs/ports/sonic-r/77-sonic-r-ps1-port-plan.md` decisions D27–D30.

The game's own logic runs on the PlayStation at 2 MiB:

- the shared C compiled for MIPS;
- its `main()` and blocking loops on a fiber;
- its files read from the CD.

No world picture is drawn yet. Its trace and sound log equal the oracle's on every input log.

## Exit gate

| Check | Result | Evidence |
|---|---|---|
| Host proof of the data set (D27) | NODRAW twin: 11/11 logs exact; normal twin unchanged; oracle traces identical across every oracle rebuild | `make -C source/ps1 twin` |
| Links at 2 MiB | game kind ends at `0x801dc304` (143 KiB of heap), gametest at `0x801eec4c` (69 KiB) | `tools/ps1/memmap.py` |
| No float in the console's logic | `floatcheck_console.sh` on both game kinds: only the allowed front-end / fade / ADX sites (129 calls in 13 functions); `sfx_sdl`'s volume `powf` shown equal in integer gains on all 5,002 cases | `make -C source/ps1 test`, `powcheck.sh` |
| Boots to the title flow and through the menus | every log starts at boot and drives the menus by pad words into the race, as the oracle does | the trace check below |
| **Trace parity on the console** | **PASS on all 11 logs**: 5 Resort Island scripts, 5 full 3-lap races (one per course: 3,356 / 5,010 / 4,852 / 3,436 / 5,361 rows), the attract demos (7,872 rows): every 8-row CRC-32 of the 688-byte rows, the row count and the whole sound log equal the oracle's | `tools/ps1/ps1_trace.sh NAME`, PCSX-Redux (OpenBIOS) |
| Retail BIOS | all 11 logs PASS in the windowless DuckStation host on SCPH-101 (`--ds`); `race_course1` also PASS in PCSX-Redux on SCPH-101 | `ps1_trace.sh NAME --ds`, `--bios ../../data/bios/SCPH101.BIN` |
| Nothing overflows | no pool overflow (`SR_POOL_CHECK` stops the console), no stack guard broken; game stack 5.1 of 16 KiB used, main stack 1.2 of 16 KiB | `docs/ps1/memory-map.md` |
| Memory measured | image by origin, heap peak about 18 KiB, race projection **2,023 KiB: reserve 1.2 %**, 7.3 % after the behaviour-free levers | `docs/ps1/memory-map.md` — **stop, see below** |
| Logic cost measured | race logic per tick, DuckStation: median 128–167, 95th 134–177 scanlines of 526 (test layer included) | below |
| Release inert | release EXE byte-identical with and without the P07 work (two same-length worktrees, one stamp: `272109ab…`) | WP4 |
| Blocking loops | 246 loops in `main.c`, `screens.c`, `screen_*.c`, `pause_menu.c`, `race*.c`: 21 wait for the frame, 189 counted, 36 reviewed (string / list terminators, slot scans 0–9, the options menu's cursor-skip loops over its items, `main.c`'s screen loops whose screens wait, one unreachable network loop) | WP2 audit; every log runs to its end on the console |

## Work packages

### WP0 — the console's data set, proved on the host (`00da554`)

`SR_NODRAW` (plan D27) leaves the draw-only data out of the console build and the NODRAW twin:

- racer lighting and animation frames;
- the front-end scenes' records (sent to a sink);
- the fonts.

The vertex store holds the ten racers (3,712 entries); the polygon store is one entry. The twin opens 205 files:
`tools/ps1/game_files.txt`, all of them present on the game disc.

### WP1 — the shared code on MIPS (`0152347`)

- **Build:** `build.mk` compiles the twin's file list (taken from the twin's Makefile, so the two cannot drift) through one-line wrappers, with the console C library first on the include path.
- **C library:** `source/ps1/libc` provides stdio over devices, strto*, qsort, getenv, getopt and exit.
- **Platform:** `game/platform_ps1.c` holds the tick clock, the pad → key map (the oracle's `fill_keys`) and null network, region and audio.
- **Fit at 2 MiB:**
  - `s_posDataBuf` went from 128 to 8 KiB (`SR_POSDATA_WORDS` with `SR_POS_CHECK`);
  - the game kinds drop the P05 bench (192 KiB of primitives);
  - gametest drops the VRAM readback buffer;
  - the unused arenas went to 16 KiB.

### WP2 — fiber and frame

- **Fiber:** `fiber.cpp` + `fiber_switch.S` (context switch in assembly), with a 16 KiB painted `.bss` stack and guard words.
- **Frame:** `platform_frame()` yields. The scene's `frame()` resumes the fiber, and while the fiber waits for a file it pumps callbacks and resumes it within the same frame.
- **Measured:** the fiber yields once per tick; 5.1 KiB of its stack used.

### WP3 — files over the CD (`e4e608b`)

- **File table:** `game/cdfile.cpp` walks the disc at boot (psyqo's ISO9660 parser) into a hash table of normalised paths. This gives 465 files in 55 directories plus the music sizes; a hash collision stops with both paths.
- **Reads:** reads go through a 4-sector cache. Whole aligned sectors go straight to the destination (the 544 KiB course pack). A failed read is retried 3 times, then stops.
- **Course packs:** the pack is read whole into the course arena and checked (`sr_packCheck`); a failure stops.
- **Music:** the tracks (558 MB) are not on the P07 disc. `MUSIC.SZ` gives their sizes and the device serves zeros (CD audio is P10).
- **Disc:** the game disc mirrors the install's data directories (`tools/ps1/game_disc.py`, 375 files) beside the packs, about 84 MB.

### WP4 — test mode and trace parity (`e4e608b`)

- **Test mode:** gametest links the oracle layer unchanged, so the console builds the trace rows byte for byte as the oracle does. `game/testmode.c` reads the run from the disc's `SRTEST` directory (the oracle's own run file).
- **Trace sink:** it keeps a running CRC-32 of the rows every 8 rows and of the sound log every 256 frames, plus an 8-row ring for field diffs (`--ring`).
- **Speed:** ticks run back to back, so a full race takes 2–4 minutes in PCSX-Redux and about 5 s in the DuckStation host.
- **Input script:** under `SONICR_PS1_CONSOLE` only, the script is kept as runs instead of an array per frame (course 5's script would take 82 KiB, twice that while growing). The oracle compiles its original code.

Bugs found by the console runs and fixed (each covered by the logs that found it):

| What | Fix |
|---|---|
| Title screen ran at one tick per 6 vertical blanks: the env-mapped "R" logo (`RenderEnvMappedModel3D`) in soft double, drawing only | skipped under `SR_NODRAW` after its tpage gate; NODRAW twin exact |
| `fiberStackFree()` scanned 16 KiB on every resume: 12 % of the CPU | every 64 resumes |
| The attract demo stopped at its second course: each course load opens `SONICR.BIT` and the course file and never closes them; the console's 8 FILEs ran out | `track_load.c` (`SONICR_PS1`) closes the pair at the next load; stdio now stops with the open files' names when its table is full |
| Silent sound-effect samples (176 KiB a second) allocated on the console | `abuf` not allocated (`SONICR_PS1_CONSOLE`), lengths kept for the log |

### WP5 — memory

See `docs/ps1/memory-map.md`. Image 1,839.6 KiB + BIOS; heap peak about 18 KiB; stacks as above. The race
projection with the measured rows is 2,023 KiB, **reserve 1.2 %**. The behaviour-free levers bring it to about
7.3 %, and 9.6 % with the ghost cap.

### WP6 — logic cost (`4b0c2ab`)

Scanlines spent in the game's fiber per race tick (one trace row to the next; a 30 Hz tick is 526 lines). Ticks run
back to back, so nothing else shares the time. Release would be about 12 % less: the test layer's CRCs, trace rows
and menu watch are 12.7 % of the race samples (INFERRED from the profile).

| Log | DuckStation, SCPH-101 (record): median / 95th / worst | PCSX-Redux: median / 95th |
|---|---|---|
| basic_* (Resort Island, 947 ticks each) | 138–140 / 146–149 / 805 | 171–174 / 182–186 |
| race_course1 Resort Island | 140 / 150 / 804 | 175 / 188 |
| race_course2 Radical City | 146 / 154 / 899 | 179 / 190 |
| race_course3 Regal Ruin | 164 / 172 / 925 | 193 / 203 |
| race_course4 Reactive Factory | **167 / 177** / 927 | 197 / 210 |
| race_course5 Radiant Emerald | 128 / 134 / — | 141 / 149 |
| attract (5 demo races) | 140 / 169 / — | 172 / 201 |

The worst single tick (about 800–930 lines) is one tick per race. The "—" rows hold a course load between demo
races in one interval. Why that tick is slow is not yet known: P08.

**Against the budget.** Plan 77 §6 gives rendering 565,000 of the frame's 1,128,960 cycles. P05 counted a world share
of about 365 / 320 lines (median / 95th), which leaves about 161 / 206 for the game: logic, racers, HUD and sound.

- **Median:** the release logic (about 113–147) is inside that share on every course.
- **What is left:** only 14–48 lines remain for the racers, HUD and sound, which P08 will draw.
- **95th percentile:** the frame was already over before the racers (world 412 at 60 % far, gate G2's known gap).

So this is not the plan's logic stop (the logic is within its share), but the frame is tight. Profile of the costliest
race (course 4, race ticks only, PC sampler):

| Share | Function | Note |
|---:|---|---|
| 23.4 % | `UpdateRaceObjects` | the object loop: first lever for P08 |
| 14.4 % | `roundPack` | the binary32 helper of `sr_imath` (one grid transform, D25): a fixed-point path that stays exact is worth measuring |
| 7.7 % / 3.8 % | `sr_sqrtD` / `sr_atan2Steps` | exact integer maths (D25) |
| 5.2 / 4.5 / 1.7 / 1.3 % | `memcpy` / `sr_crc32` / `oracle_trace_tick` / `memcmp` | mostly the test layer |
| 4.9 % | `UpdateWeatherEffects` | snow on Reactive Factory |
| 4.0 % | `FindNearestWaypoint` | AI |
| 2.4 % | `DrawSnowParticles` | drawing inside the logic: a NODRAW candidate |

No optimisation was made in P07 (plan: report first). The list above is P08's starting point.

## Decisions logged (plan 77)

| ID | Decision |
|---|---|
| D27 | The P07 console runs the no-draw-data build, proved on the host (user OK 2026-11-18) |
| D28 | The game kinds (`GAME=1`, `GAME=1 TEST=1`) carry no P05 world bench; resident and screen arenas at 16 KiB there |
| D29 | Console trace parity by CRC checkpoints (every 8 rows, sound every 256 frames) plus an 8-row ring, against `trace.py ck` of the oracle's cached trace; ticks back to back in the test kind |
| D30 | The game disc mirrors the install's data directories at P07; music tracks as size-only entries (`MUSIC.SZ`) until P10's CD audio |

## Stops

- **Memory (plan stop: reserve under 10 % after the behaviour-free levers):**
  - the projected race is 2,023 KiB, reserve 1.2 %;
  - about 7.3 % after the behaviour-free levers;
  - about 9.6 % with the ghost-recording cap (the game's own limit for very long races).

  Answered 2026-11-18 (plan D31): the behaviour-free levers go into P08, about 7 % is accepted for now, and the
  ghost cap is decided once P08 has measured the racers and the primitive buffers.
- **Logic cost:** within the game's share at the median (not a stop), with the profile above for P08.
- **Console-only mismatch:** none.

## Open items

- The one slow tick per race (about 900 lines): find it in P08 (likely a load or a table built at the start).
- `peaks.sh` (`SR_TWIN_PEAKS=1`) reports row-count FAILs on races 2–5 and attract while the normal suite passes: a
  harness issue to look at.
- `UpdateRaceObjects`, `roundPack` and `DrawSnowParticles`: speed levers for P08.
