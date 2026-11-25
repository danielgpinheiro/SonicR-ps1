# P12e report: the debug overlay

Status: done 2026-11-25 (fully autonomous after the plan). Brief: `PS1/docs/ports/sonic-r/execution/p12e-debug-overlay.md`.
Plan decision: D46. Page: `docs/ps1/debug-overlay.md`.

The user asked, before P12 goes on: "Lets made a debug overlay exactly made on Rsdkv5 ps1 port. Same location, same
status, same enabling rules etc". The Mania port's overlay (`ports/RSDKv5-ps1/ps1/debug_overlay.cpp`) now runs on
Sonic R.

| Item | Result |
|---|---|
| Same place | the box's constants are Mania's: right edge x 304, top y 16, 6 × 8 cells, 2-pixel margin: 93 × 35 pixels at x 211–303, y 16–50 |
| Same values | FPS, RAM, VRAM, SPU, as Mania's lines; FPS yellow under the target |
| Same rules | a build switch (`DEBUG_OVERLAY=1`) that `make dist` refuses; shown from boot; L2 + R2 toggles it; a `[PERF]` TTY line a second, also while hidden; no VRAM |
| Logic | unchanged: all 22 logs equal the oracle on the debug build (DuckStation), the twin passes |
| Other builds | release, game and gametest images byte-identical to HEAD's |

## What carried over and what changed

Copied as they are: the font tool (`tools/ps1/overlay_font.py`, only its paths changed) and its table
(`platform/debug_overlay_font.inc`, the same 23 glyphs), the layout, colours, list format, the compile-time font
check, the toggle's rising edge, the window rules and the `[PERF]` line's two-half formatting and 96-byte chunks.

Sonic R's own:
- **Kinds.** `make -C source/ps1 GAME=1 [TEST=1] DEBUG_OVERLAY=1` builds `gamedbg` / `gametestdbg` in their own
  directories (Sonic R builds each kind apart; Mania has one build directory). Without `GAME=1` the Makefile stops.
  The hooks in the game's files are `SR_DBG(...)`, an empty macro in the other kinds. `make dist` refuses an ELF with
  `g_srDbgVisible`.
- **FPS** is against the refresh rate / 2 (30): the game steps at 30 Hz and a frame is two vertical blanks. Mania's
  target is 60.
- **RAM** = 2048 KiB less the free memory: psyqo's heap less its blocks in use, plus the course arena's unused part.
  The heap counters are gametest's `--wrap` wrappers, moved into `platform/heapcount.h` so both kinds link them. The
  arena's used part is the course pack in a race; between races it is the front end's 64 KiB of lists and scratch,
  its scene pack, and `FRONT.OVL` (78.5 KiB) while loaded.
- **VRAM** cannot come from a build-time plan as in Mania: the front end loads its pages on demand. A map of
  32-halfword × 1-row cells (2 KiB) is marked where `sr_consoleVramUpload` is asked for an upload. Every upload of the
  game kinds goes through that one function. The map is cleared when a course load starts and when the front end takes
  the arena back. The racers' shared pages have their own map, cleared when the front end writes over them. The
  resident part is fixed: psyqo's two 320 × 240 buffers and the system slot (960, 0) 64 × 256 (font, HUD atlas),
  checked at compile time.
  - The plan named three upload sites (`pack.cpp`, `gameVramService`, `demo.cpp`). `pack.cpp` and `demo.cpp`'s
    uploads run only in the bench kinds; the game kinds have the one site.
- **SPU** = `SFX.BNK` (469,056 B, resident from boot) + the replay clip while loaded, against the same 508 KiB area
  (the same SPU driver as Mania's). Reverb is read back the same way.
- **Chaining.** Two lists in `.bss`, one per buffer parity, each of 12-word fragments, linked into the frame through
  psyqo's public `chain(first, last)` after the ordering table and the frame's text.
- **The toggle** reads the pad word the scene already makes (`g_srPad`, bits 8 and 9 = L2, R2). The game reads only
  its ten mapped buttons.

## Verification

- **Other builds unchanged.** HEAD (`ac6ce3b`) built in a shadow worktree and this tree built with the same stamp:
  `release`, `game` and `gametest` `.ps-exe` and `Overlay.front` byte-identical. The release image matched once both
  had the same `test_crc.h` (`mkdisc.sh` writes the CRC of TEST.BIN there).
- **Logic.** All 22 logs (`SR_TRACE_KIND=gametestdbg tools/ps1/ps1_trace.sh NAME --ds`) equal the oracle: trace,
  sound log and menu log. The twin passes (`make -C source/ps1 twin`).
- **Fit.** The debug kinds are larger than the kinds without it:
  - `gamedbg`'s image ends 15.0 KiB after `game`'s (text 5.9 KiB, rodata + data 6 KiB, with the 2 KiB steps; bss
    8.6 KiB: the two lists 4,480 B and the two VRAM maps 4,096 B);
  - `gametestdbg`'s heap free at its lowest (break high-water, `ps1_trace.sh`): `race_course5` 2.6 KiB,
    `menu_roundtrip` 6.1, `race_course4` 7.6, `menu_credits` 16.5, every other log above 100 KiB. Every log ran to
    its end. `gamedbg` is 51.6 KiB smaller than `gametestdbg`.
- **Numbers.**
  - RAM: at boot `ram=1094` = `memmap.py`'s image end 1,089.6 KiB + the 4 KiB above the arena (heap and arena empty);
    `ovl=79` = `FRONT.OVL`'s 78.5 KiB; in a race the arena is full (546) and the heap holds 200 KiB: 1,839 KiB.
  - VRAM against a host count of the same cells from the packs' rectangles (`SHR.PAK`, `TEX<c><v>.PAK`,
    `SKY/SKY<c>*.PAK`): shared pages 290.5 KiB (overlay 291); Resort Island and Regal Ruin 400.8 KiB of scene, 1,023.2
    in all (overlay 401 / 1023); Radical City and Reactive Factory 368.8 / 991.2 (overlay 369 / 991).
  - SPU: 458 KiB = `SFX.BNK`'s 469,056 B.
  - FPS: 30/30 on the menus; 19–29 in the attract races (the race's slow frames, P16's: D32, D33), in yellow.
- **Cost** (lines a frame, `overlay_lines` in the `[PERF]` line, over the 24,060-frame SCPH-101 boot):
  - a measuring frame (once a second): 1–2 lines; 20–21 on the first one after a load, when the VRAM map is counted
    again (512 rows; the map is counted only after a change). The first build counted it every second with libgcc's
    `__popcountsi2` (29 lines); an inline count and the change flag took it to this;
  - a rebuilding frame (a list, once a second per parity): 5–6 lines; a log frame: 3 lines; the worst frame: 25;
  - every other frame: the toggle and the chain call, under a line.
- **Pictures** (DuckStation SCPH-101 dumps every 150 vertical blanks, scratch, deleted): all 154 full-size dumps
  have the box at its place, over the BIOS-to-game black screens, the SEGA logo, the title, the load screens with
  the icon, the attract races on every course and their iris transitions; the FPS line is yellow on the slow race
  seconds (18–29/30) and white on the menus (30/30). The box's constants and glyph table are Mania's, unchanged; no
  Mania picture was taken beside them.
- **Toggle** (headless PCSX-Redux, the scripted pad: L2 + R2 at vertical blanks 1500 and 1800): `g_srDbgVisible`
  1 → 0 → 1. In the screenshots the box's left margin (70 pixels) is black and its text has 759 white pixels at
  1490, none of either at 1700, 70 and 767 at 2050.
- **Boot through SCPH-101** (`ds_boot.sh --kind gamedbg --frames 24060`): 19 checks pass, 0 fail, no CRC, stack or
  guard fault, 2,061 slow frames (the attract races'). At 24,030 frames the last check (the final frame's vertical
  blanks) sampled a slow attract frame and failed alone, as the P12c and P12d reports record.
- **The switch.** `make -C source/ps1 DEBUG_OVERLAY=1` stops ("a game kind's switch"); `make dist`'s symbol check finds
  `g_srDbgVisible` in the `gamedbg` and `gametestdbg` ELFs and nothing in the release one.

## Release

- `make dist` builds the release image (`84a7a8d0…`, stamp `4a9bf1d4`); the release kind has no overlay.
- **The licensed disc**, from now on the debug build (the Mania rule; "without debug" gives the plain game disc):
  `gamedbg`, port `4a9bf1d4`, in `~/Files/Sonic R PS1 DEV (4a9bf1d4)/` (`SonicR.bin` + `.cue`, `SHA256SUMS`; image
  `c1bcf853…`).
  - Sectors 0–11 carry `data/LICENSE.DAT` (subheaders and user data equal).
  - It boots through SCPH-101 with the full BIOS intro to the attract race at 24,060 frames: 19 checks pass, 0 fail.
