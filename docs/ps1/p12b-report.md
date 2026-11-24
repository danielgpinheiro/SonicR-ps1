# P12b report: play-test fixes

Status: done 2026-11-24 (fully autonomous since 2026-11-23). The user's listening closed WP4 the same day: "They sound right" (plan D40).
Brief: `PS1/docs/ports/sonic-r/execution/p12b-play-test-fixes.md`. Plan decisions: D39, D40, D42.

The user played the progress disc (port `8496f159`) and found five things: the start-line flag's green background,
the title's missing glitter, a CD read at every move in character select, no loading icon, and muffled sound
effects. Each work package below was verified, committed and pushed.

| Item | Result | Port |
|---|---|---|
| Start-line flag | the game's texture animations on every course, frames copied in VRAM (D42) | `1bafedc` |
| Title glitter | `g_particleArray` drawn by the front end, additive | `db06235` |
| Character select | one roster read at the first move, 0 reads a move after (`menu_tour` 633 → 203 vertical blanks) | `aa08529` |
| Loading icon | the spinning emblem after 250 ms of a load, frames in the EXE (D39) | `aab0dff` |
| Memory stop | courses 4–5 at 6.5 % with the icon: the user chose the ghost cap (D43), now 10.6 % / 8.4 % | `00e24c1` |
| Muffled effects | the SPU's interpolation was the cause: pre-emphasis, the spin dash pair at 14 kHz (D40) | `6333105` |

**Verification (2026-11-24, DuckStation SCPH-101 host):**
- Every log (20) is equal to the oracle: trace, sound log and menu log. The twin passes on every log and the attract
  demos.
- `srconv check` passes. `make dist` builds the release image (`734c158b…`). The game kind boots through SCPH-101 to
  the attract demos' race (`ds_boot.sh --kind game`, 24,000 frames, PASS).

**PCSX-Redux runs (2026-11-24, after the phase; the stock app, OpenBIOS):**
- `race_course2`: PASS (5,010 rows, every 8-row CRC equal, sound log 1,139 lines equal; load icon 1,036 frames shown).
- `menu_tour`: **stops** at vertical blank 3,067 (about 51 s, the same cycle on every run) on psyqo's silent abort
  "ReadSectorsAction got CDROM complete in wrong state" (found with a pause hook in a scratch copy of the harness).
  It is P11's stray INT2 of the old CD model in the installed app (`p11-report.md` "PCSX-Redux and the menu music"),
  reaching psyqo by another route: at the stop the read is in SETMODE (state 2) with `g_ps1CdGameRead` set, and
  the filter had already dropped 9 strays in the run. psyqo's `CDRomDevice::irq()` loops on the Cause register
  inside one interrupt, so a Complete queued behind the Setloc acknowledgement is read in the same pass and never
  reaches `platform/irq_guard.cpp`, which runs only at interrupt entry. DuckStation passes the log; a console is not
  expected to send the INT2. The fix is scheduled in P16 WP3.5
  (`docs/ports/sonic-r/execution/p16-performance-and-hardware.md`): a port-side workaround (console-only), or a
  newer PCSX-Redux app.

**Licensed disc for the user (2026-11-24):** the game kind (`6333105e`, code = HEAD) mastered with the workspace's
licence data (mkpsxiso `<license>`, outside the repository); only sectors 0-11 and the directory records' mastering
time differ from the unlicensed image; boots through SCPH-101 with the full BIOS intro (`ds_boot.sh`, PASS).
In `~/Files/Sonic R PS1 (6333105e)/`.

## WP0: the start-line flag (port `1bafedc`, plan D42)

**Cause.** Not a keying fault. The flag's faces sample page 5's rectangle (64, 32) 64 × 32, which the game never
draws as it is: `RegisterAnimPolygons` (track_anim_init.c) moves every face inside an animation rectangle to the
descriptor's page, and each tick `ApplyAnimationOffsets` sets its UVs to the step's keyframe. D26 keeps the face
lists out on the console, so before P12b every animated face drew its static source cell. The flag's cell has a
background of (10, 254, 11), which becomes 5-bit (1, 31, 1): close to the key colour, but not equal to it
(`IS_COLOR_KEY_RGB5` is exact). A REFPIC run with those texels turned magenta showed none of them on the PC's frame.

**Every course had it.** These are the faces the game animates:

| Course | Faces | What |
|---|---:|---|
| 1 Resort Island | 77 | the shared extra page, the flags, the water |
| 2 Radical City | 426 | the extra page, four groups on pages 8 and 3 |
| 3 Regal Ruin | 92 | the extra page, one group on page 4 |
| 4 Reactive Factory | 521 | the extra page, four groups on page 2 |
| 5 Radiant Emerald | 24 | the extra page |

**Fix: frames copied in VRAM instead of UVs moved.**

- **Converter** (`tools/ps1/srconv/texanim.py`, `tex.py`):
  - reads the groups and keyframes from the game's own tables;
  - cuts each group into pieces, one per texture block;
  - quantises each piece's frames with the CLUT of its block and stores them in free atlas cells;
  - uploads each block's cell holding step 0's frame;
  - writes TANM (one piece: its descriptor, step count, first step, and cell) and TANS (each step's frame) into the
    texture pack, format 10.
- **Console** (`game/sr_course.c` `sr_courseTexAnim`, `demo.cpp`): when a descriptor's step changes
  (`g_animDescTable` a[0], advanced by the game's `TickAnimation`), the race frame copies that step's frame over the
  cell. It emits mask bits off, GP0(80h) copies, then a texture-cache flush, linked last into the farthest bucket so
  the GPU runs them first. The front end's uploads switch the copies off until the next course load (`front.c`).
  This is drawing only.
- **VRAM budget.** The atlas has no room for every frame. The converter halves the costliest group until the slots
  fit (D17, "fewer steps"). A group kept at one frame stores nothing and is never copied.

| Course | Frames kept / the game's, per group |
|---|---|
| Island | extra 4/4, flag 4/8, water 4/8 |
| City | extra 4/4, 3/6, 2/4, 1/4, 6/6 |
| Ruin | extra 2/4, 1/8 |
| Factory | extra 4/4, 1/16, 1/2, 1/4, 1/8 |
| Emerald | extra 4/4 |

Restoring more frames (a better packer, half-width 8-bit pages) is for P16.

**Guard.** `srconv check` now does two more things:
- It checks every animated face's corners at every step, through the copies of TANM / TANS, against the frame kept
  for that step: transparency mismatches 0 on every course and variant.
- It reports the error against the game's own frame of the step: mean 0.6–2.3, transparency equal.

It fails when a face the game animates draws a static cell. Proven: with the converter's animation turned off, all
five courses fail (77 / 426 / 92 / 521 / 24 faces).

**Evidence.**
- Pictures of `race_course1` rows 140–160, in clear weather and in snow (@2-0), beside REFPIC: the console's flags
  show the game's flag frame with no green.
- `race_course4` rows 140 and 400 match the game's frame.
- Every log is equal to the oracle on DuckStation SCPH-101 (20 PASS), and the twin passes.

## WP1: the title's glitter

The PC draws `g_particleArray` on the title (`TitleScreen` → `DrawOtherParticles` after the logo). On the console,
`DrawOtherParticles` was compiled out (drawing only), so the sparkles were missing.

`sr_frontParticles` (`game/front.c`) now draws the particles on the console:
- it uses the PC's integer view transform and projection, at 320 × 240;
- each sparkle is a 16 × 16 texel quad from the title's page 0, additive for flag 0x20 (B + F);
- the quads are sorted by the particle's camera depth among the front end's primitives.

`TitleScreen` calls it under `SONICR_PS1_CONSOLE` only, so the oracle and the twin never see it.

**Evidence.** `menu_tour` frames f240–f360 beside REFPIC: the sparkles land where the game's do, at the same size
and blend (frames 300 and 330 match sparkle for sparkle). The trace is unchanged: `menu_tour` PASS, every log PASS,
and the twin passes.

## WP2: character select without a read per move

**Before.** Each Left / Right read the block again (`sr_racersMenuModel` → `racersRead(keep | 1 << c)`): the kept
racers and the new one, each with a header read first. `menu_tour` (four moves): 5 reads, 215 KiB, 633 vertical
blanks in all, the longest 157 (2.6 s).

**Now** (`game/racers.c`):
- the screen's first racer is read alone, as before (nothing more if the player never moves);
- the first move reads every racer character select can show in one pass: the shown ones, then each unlocked one
  (`g_charUnlockTable` 2; Super Sonic is slot 9), nearest to the cursor first, while the heap keeps 64 KiB spare
  (`SR_MENU_SPARE`) for the rest of the front end;
- that roster read takes each pack whole, in disc order (CHR0–CHR9 are already next to each other on the disc), with
  no header read first, then trims the block in place (nugget's `realloc` shrinks without moving: checked);
- later moves read nothing;
- only character select reads the roster: `screen_charsel.c` sets `g_srPodiumRoster` around its podium call (under
  `SONICR_PS1_CONSOLE`). The other podium screens (the results, the credits, the other `screen_misc.c` screens) keep
  P11's rule: only a missing racer is read (after a race its set is in the block);
- the race's own set keeps the exact-size read (its heap peak is the D31 reserve) and still drops the menu block
  first (`sr_racersDropMenu`).

| Log (DuckStation SCPH-101, gametest) | Before: menu reads, KiB, vertical blanks | Now |
|---|---|---|
| `menu_tour` (open + four moves) | 5, 215, 633 (longest 157) | 2, 205, 203 (the roster read 172, then 0 per move) |

`menu_credits` is unchanged by WP2 (8 menu reads, 592 KiB, the same as before it: P11's rule, one racer missing per
credits page) and its heap peak is the same 340.9 KiB; `menu_results` reads 1 missing racer (35 KiB, 31 vertical
blanks).

The code costs 2.0 KiB of resident image (the release heap room 397.5 → 395.5 KiB): counted in WP3's reserve.

On a fresh save the roster is the four unlocked racers plus whichever is shown (170 KiB). The menu's heap peak is
242.5 KiB of 346.4 in the gametest build (free 103.9); the race's peaks do not change. Over `menu_roundtrip`'s
11 trips the heap's break stays at 242.8 KiB, with no growth.

**A timing trap.** On the test disc a read can coincide with the music starting: the gametest disc's tracks are
10-second loops (`MUSIC=short`), and a read issued while a play command is still seeking waits for the start, the
stop and the seek back (`audio/cdda.cpp` `stopPhys`, `kStarting`). One build measured character select's opening
read at 31 vertical blanks, and the next at 159, for the same read: the music log showed track 5 restarting on the
very vertical blank the read began. The game disc's full-length tracks do not restart there. The trap stays recorded
for P16 (loads), which could avoid a read starting during a play command.

## WP3: the loading icon (plan D39)

**Frames.** `tools/ps1/loadicon.py` writes `source/ps1/gen/srloadicon.h` from `data/media/Memcard icons/
sonic-r-loading.gif` (the spinning Sonic R emblem, fan art by chrispypixels, credited in the README; not the game's
data, so the header is committed, as Mania's `ps1/loading_icon.h` is):
- the emblem's union box at the cell's aspect, reduced to 48 × 36 (Lanczos: a rendered picture);
- 8 frames evenly spaced over the 1.92 s turn (one every 240 ms);
- one 4-bit CLUT shared by every frame: 15 colours chosen from the emblem's pixels only (median cut refined by
  k-means), black (luma under 28) transparent;
- 6,912 B of texels; deterministic, and `--check` decodes the header back.

**Drawing** (`ui/loading.cpp`, called from the scene's non-race frames). After 15 vertical blanks of a load, the
chain does the following:
- it uploads the frame's texels and CLUT to a spot of the drawn buffer (its top-left 32 × 36 pixels);
- it draws the 48 × 36 sprite 8 pixels from the right and bottom edges;
- it puts the spot back: black on a black frame (a course load), or a copy from the displayed buffer on a frozen
  frame (a menu's picture held while its pages change).

A frozen frame copies the displayed picture, and that picture carries the last icon. So the icon's rectangle is
first restored from the clean picture. That picture is read once (GP0 C0h, interrupts off, only when DMA and the
GPU are idle) from the displayed buffer before the first icon of a frozen run. It is kept in the tail of the
scene's primitive buffer 0, which frozen and black frames never reach. No VRAM, heap or arena is kept.

Every chain node is 14 words or fewer, because PCSX-Redux draws longer fragments out of order. The nodes hang at the
tail of the table's nearest bucket: psyqo relinks the table's last entry (`m_table[0]`) to whatever is chained next,
so nodes hung from it were dropped (the first build drew nothing).

- Menu frames that redraw everything (`drawFront`) get no icon: their picture moves anyway. In every log these are
  about 75 of the load frames past 250 ms, the title's.
- The icon replaces the scene's "LOADING n.n" text.

**Evidence.**
- DuckStation SCPH-101 frame dumps every 6 vertical blanks of `menu_tour` (scratch, deleted):
  - the icon shows on the boot's black loads, the logo and title loads, the options and character-select frozen
    frames, and the course load;
  - the frames right after each load end have a clean corner and a clean top-left spot.
- The test counter `g_srLoadIcon` (`ps1_trace.sh` "load icon" line): on `menu_tour`, 1,598 frames shown (169 black,
  1,429 frozen) of 1,681 load frames past 250 ms; none under 15 vertical blanks, by construction.
- Every log is equal to the oracle on DuckStation (20 PASS), and the twin passes.

**Memory (D31's count).** The icon costs 8.0 KiB of resident image (frames 6.75 KiB plus code). The release heap room
is now 387.5 KiB, against P11's 402.8. P12 and P12b took 15.3 KiB in all:

| Step | Image |
|---|---:|
| P12 WP1 baked course colours (D41) | 2.0 KiB |
| P12b WP0 texture animations (D42) | 1.3 KiB |
| P12b WP1 title glitter | 2.0 KiB |
| P12b WP2 character select | 2.0 KiB |
| P12b WP3 loading icon | 8.0 KiB |

(The image grows in 2 KiB steps.)

| Courses | Race heap peak | Free (387.5 KiB room) | Reserve |
|---|---:|---:|---:|
| 1–3 | 206.0–210.9 KiB | 176.6 KiB | 8.6 % |
| 4–5 | 249.8–254.7 KiB | 132.8 KiB | **6.5 %** |

The reserve on courses 4–5 is under D31's ~7 % with the icon in. Without the icon it would be 6.9 %, so fewer frames or
a smaller cell cannot bring it back. This is the brief's stop: the levers go to the user.

**The user's answer (2026-11-24): the ghost cap** (plan D31's lever, D43). The race recording `g_taGhostSource` drops
from the game's 0x8000 shorts (64 KiB) to `SR_GHOST_SHORTS` = 12,288 (24 KiB) under `SONICR_PS1` (`sonicr_types.h`,
`globals_extra.c`, `main.c`; one more short for the end mark `main.c` writes at the cap).
- `g_ghostMaxFrames` = 12,288 / viewports: 6.8 minutes of a one-player race, 3.4 minutes a player in P15's
  two-player split screen.
- The longest input log records 5,210 ticks; the attract demos hold at most 5.2 K shorts.
- A longer race stops recording at the cap, as the game's own does at 0x8000.
- `LoadReplayLog` stops through `SR_POOL_CHECK` if a replay would not fit.
- The 16 KiB first proposed would have cut a normal two-player Radiant Emerald race (2 × 5,210), so the cap is 24 KiB.

The oracle is unchanged (`#ifdef`). The twin passes on every log and the attract demos; all 20 logs are equal to the
oracle on DuckStation.

| Courses | Race heap peak | Free (427.5 KiB room) | Reserve |
|---|---:|---:|---:|
| 1–3 | 206.0–210.9 KiB | 216.6 KiB | 10.6 % |
| 4–5 | 249.8–254.7 KiB | 172.8 KiB | **8.4 %** |

## WP4: the muffled sound effects (plan D40)

**Where the high end went** (`tools/ps1/sfxspec.py`: each effect's bands at each stage against the PC's file, Hann
FFTs on the host; the SPU's interpolation simulated with psx-spx's formula and table):

| Stage | 0.1–2 kHz | 2–4 | 4–6 | 6–8 | 8–11 |
|---|---:|---:|---:|---:|---:|
| psxavenc ADPCM at the stored rate | +0.1 | +0.4 | +0.8 | (11 kHz effects: nothing above 5.5) | |
| + the SPU's 4-point interpolation (P10 bank) | +0.3 | −1.0 | −2.5 | −5.5 | −7.1 |
| + pre-emphasis (P12b bank) | +0.1 | +0.2 | +0.4 | −0.6 | −1.3 |

The ADPCM encode is flat. The cause is the interpolation, a low-pass at every voice's own rate (−3.9 dB at 0.27 of
it, −11.2 at 0.45), which the PC's flat resampler does not have. The six 11.025 kHz effects also lose everything above
5.5 kHz. The volumes, ADSR and mix were not the cause: the sound logs and P10's captures already matched the game's.

**Fix, cheapest in SPU RAM first** (`tools/ps1/srconv/sound.py`; `docs/ps1/sfx-banks.md` has the details):
1. A build-time pre-emphasis: a 15-tap FIR at the source rate, fitted to the inverse response at the stored rate (at
   most +9 dB), in front of psxavenc for every effect and commentary clip. A peak the boost pushes past 16 bits is
   turned down over ±3 ms, never clipped. Sizes and SPU RAM do not change.
2. SPIN and SPINREV, the spin dash pair, go from 11.025 to 14 kHz with the bank's spare (+7.2 KB; 4.3 KiB left
   against the 4 KiB margin). Most of their sound was above 5.5 kHz: console RMS against the PC's −3.4 / −4.8 dB →
   −1.9 / −3.5.
3. 22.05 kHz for all six would need +103 KiB of SPU RAM, so an effect out of the resident bank. That is the brief's
   stop, and it is not taken: the other four lose little (RMS within 0.5 dB), and the listening decides whether it is
   needed.

**Evidence.**
- Every log's sound log is equal to the oracle's on DuckStation (20 PASS), so the key-ons are unchanged.
- The `race_course1` capture passes `sndcheck.py`: the new bank's CRC read back, 834 / 834 key-ons, effects
  correlation 0.87 at +9 ms, 0.93 with the music.
- `srconv check` passes; two encodes give the same bytes.

**Listening set** (outside the repositories: game audio): `~/Files/Sonic R PS1 SFX listening (P12b)/`. For each of the
45 effects it has the PC file, the console before, the console after, and one DuckStation capture. The user's ear
closes D40.
