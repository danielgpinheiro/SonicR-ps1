# The debug overlay

Since P12e (plan D46, `PS1/docs/ports/sonic-r/execution/p12e-debug-overlay.md`). The Mania port's overlay
(`ports/RSDKv5-ps1/ps1/debug_overlay.cpp`), with the same box, lines, colours, toggle and log line, on Sonic R's
counters. Source: `source/ps1/platform/debug_overlay.cpp`, hooks `platform/debug_overlay.h`.

## Building it

```bash
make -C source/ps1 GAME=1 DEBUG_OVERLAY=1          # build/ps1/gamedbg/: the playable game with the overlay
make -C source/ps1 GAME=1 TEST=1 DEBUG_OVERLAY=1   # build/ps1/gametestdbg/: the input-log build with it
tools/ps1/mkdisc.sh gamedbg                         # its disc (full CD audio, as the game kind)
SR_TRACE_KIND=gametestdbg tools/ps1/ps1_trace.sh NAME --ds   # an input log on it
tools/ps1/ds_boot.sh --kind gamedbg --frames 24030 --keep   # through SCPH-101 (delete build/ps1/gamedbg/ds after)
```

- `DEBUG_OVERLAY=1` is a game kind's switch only: without `GAME=1` the Makefile stops.
- The debug kinds have their own build directories. The release, game and gametest images do not change: the hooks
  are empty macros there (`SR_DBG(...)`), and the overlay's file is not linked.
- `make dist` builds the release kind only, and refuses an ELF that has `g_srDbgVisible`.
- Licensed discs for the user are built from `gamedbg` unless the user says "without debug" (the Mania rule).

## What it shows

A black box in the top-right corner: right edge x 304, top y 16, 93 × 35 pixels (x 211–303, y 16–50). White 5 × 7
text, four lines:

```
FPS 30/30
RAM 1934/2048K
VRAM 812/1024K
SPU 459/508K
```

| Line | Counts |
|---|---|
| FPS | frames shown in the last second (one per `frame()`, a psyqo flip) / the game's rate: refresh rate / 2 (30 NTSC, 25 PAL). The line turns yellow while it is under the target |
| RAM | main RAM in use / 2048 KiB. Free = psyqo's heap less its blocks in use (the `--wrap` counters of `platform/heapcount.h`, headers included) + the course arena's unused part. Used = the kernel's 64 KiB, the EXE (text, data, bss: the `.bss` stack and the game's pools), the heap's blocks, the arena's used part, and the 4 KiB of boot frames above the arena (`front.ld`) |
| VRAM | VRAM holding what the scene uses, in cells of 32 halfwords × 1 row (64 bytes): psyqo's two 320 × 240 buffers, the system slot (960, 0) 64 × 256 (font, HUD atlas), the racers' shared pages (`CHR/SHR.PAK`, `ICN<n>.PAK`) while they are valid, and every upload since the scene began |
| SPU | `SFX.BNK` (from boot) + the replay clip at `SR_SND_CLIP_ADDR` / the sample area: 512 KiB less 0x0000–0x0FFF and the 32-byte silent block at 0x7FFE0 = 508 KiB. Reverb is off; it is read back each second (SPUCNT bit 7), as Mania does |

The course arena's used part:
- in a race, the course pack (its header's size);
- in the front end, 64 KiB (lists and a screen's scratch, `game/front.c` `claim()`) + the scene pack, and
  `FRONT.OVL`'s code at 192 KiB while it is loaded.

The VRAM map:
- every upload is marked where `sr_consoleVramUpload` is asked for it (`game/game_glue.cpp`), the one path every
  upload of the game kinds takes;
- a scene begins when a course load starts (`sr_courseLoad`) or when the front end takes the arena back (`claim()`);
  the map of uploads is cleared then;
- the shared pages have their own map, cleared when the front end writes over them (`sr_courseSharedLost`).

## Rules

- Shown from boot. **L2 + R2** pressed together hides it or shows it again (the pair's rising edge). L2 and R2 are
  outside the game's ten buttons (`docs/ps1/controls.md`): the game never sees them.
- The values are recomputed once a second (one window = refresh-rate vertical blanks). A load (a file wait since the
  last frame) or a frame longer than a second starts the window again.
- Once a second, also while hidden, a `[PERF]` line goes to the TTY (BIOS write): PCSX-Redux's log, DuckStation's TTY
  channel, `ds_boot.sh`'s log.
- Drawn on every frame: Sonic R has no video.
- GDB: `g_srDbgVisible` (draw), `g_srDbgLog` (the line), and the values `g_srDbg*`.

## How it draws

- Opaque monochrome rectangles (GP0 60h) only. No texture, CLUT or texpage, no E1–E6 word, no semi-transparency:
  the GPU state the game relies on is never touched. It uses no VRAM.
- The glyphs come from `tools/ps1/overlay_font.py` (`platform/debug_overlay_font.inc`, Mania's table), checked at
  compile time.
- Two lists in `.bss`, one per buffer parity (the GPU may still read the other one), rebuilt once a second, in
  12-word fragments (≤ 14 words: PCSX-Redux's order quirk). They are chained after the frame's ordering table and
  text through psyqo's public `chain(first, last)`, so the box is over the race, the HUD, the menus and the load
  screens.
- `g_srDbgBadPrims` counts list words that are not a GP0 60h rectangle; it must stay 0.

## The [PERF] line

```
[PERF] t=S fps=F/T logic=L ram=U/2048K P% peak=K kern=K text=K data=K bss=K heap=K hpeak=K arena=K/546 course=K
front=K ovl=K stackfree=NB fiberfree=NB vram=U/1024K P% fb=300 sys=32 shared=K scene=K spu=U/508K P% spures=4128B
reverb=0 overlay_vram=0 overlay_prims=N/MAX overlay_buf=NB overlay_lines=M/R/L/W
```

KiB unless B. `logic` = game ticks a second. `peak` = the most RAM in use seen at a frame's end; `hpeak` the same for
the heap (a peak inside a load is not seen). `stackfree` = the `.bss` stack's bytes never written; `fiberfree` = the
game fiber's stack low-water. `overlay_lines` = the overlay's own cost in lines: the last measuring frame, the last
rebuilding frame, the worst log frame, the worst of all.

## The CD line (P16 WP-HW1, plan D69)

A fifth line, `CD S… E… G…` (glyphs C, D, E, G added to `tools/ps1/overlay_font.py`): S = sectors a console's drive
skipped and the read healed by a re-seek, E = failed or aborted runs + packs read again + CD audio waits over 3 s,
G = the largest gap between two data readies of a run in ms (7 = one sector at double speed). Yellow once S or E is
not 0. Counters: `platform/cdstat.h`; the stop screen prints all of them in two lines.
