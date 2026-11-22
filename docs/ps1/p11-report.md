# P11 report — the front end: logos, menus, results, credits, languages

Status: done 2026-11-21 (WP0–WP7; port `823937e` … this report's commit).
Scope: brief `PS1/docs/ports/sonic-r/execution/p11-front-end.md`, plan `PS1/docs/ports/sonic-r/77-sonic-r-ps1-port-plan.md`
(D17, D27, D31, D37, D38), the P11 plan of 2026-11-20. Inventory: `docs/ps1/screens.md`; drawing, packs and
languages: `docs/ps1/ui-layout.md`; memory: `docs/ps1/memory-map.md` § P11.

Before P11 every screen around the race ran its logic on the fiber and drew nothing: a black screen from boot to the
first race. Now the console draws the whole front end:
- the Sega and Traveller's Tales logos;
- the title with its env-mapped logo and racers, the attract demos after it;
- mode, character and course select, Time Attack, VS, Options with its pages, the rankings;
- results and the podium, the credits and the ending;
- in English, French, German, Italian and Spanish.

The game's screen code is the decompilation's, unchanged in logic: all 21 input logs equal the oracle (trace, sound log
and menu log) on DuckStation SCPH-101 and the host twin. The front end runs as an overlay in the course arena between
races (D37), so the race keeps the reserve D31 asked for.

## Exit gate

| Check | Result |
|---|---|
| Logic unchanged | met: 21 logs (P10's 15 + `menu_tour`, `menu_roundtrip`, `menu_results`, `menu_credits`, `menu_vs`, `menu_ta`) = oracle on DuckStation and the twin. PCSX-Redux: `menu_tour` = oracle with the menu music since the 2026-11-22 fix (below, "PCSX-Redux and the menu music") |
| Full loop on a pad | met through the test kind: `menu_roundtrip` goes from a cold boot through the title, mode select, character select (a chosen racer) and course select to a Grand Prix race on Resort Island, back to the menus, ten times; `menu_results` finishes the race and passes the results and the podium. The release EXE takes input only from a pad, so no script can drive it; the test kind is the same game code plus the input and trace layer (`#if SR_TEST`, which `make dist` refuses in a release EXE), and the release disc itself boots to the title and idles into the attract demos on SCPH-101 |
| Every screen | met: each in-scope screen pictured beside the game's own frame (REFPIC), text readable at 320×240 (scratchpad only, deleted). Not pictured: the emerald unlock screen (no log reaches an emerald, below) |
| Five languages | met: Options and results in each language; the longest labels (German Options) fit their pills |
| Memory | met: reserve as D31 counts it 9.4 % on courses 1–3, **7.2 %** on courses 4–5; ten round trips with the heap in use constant (200.7 KiB) and the break fixed |
| Music | met: the menu logs' sound logs, music events included, equal the oracle's on DuckStation; the drive-side check `cdacheck.py` ran on P10's 15 logs, not on the six menu logs |
| Retail BIOS | met: the release `game` disc boots through SCPH-101 to the logos (frame 1,800) and the title (frame 2,600); `ds_boot.sh --kind game` PASS (its verdict no longer asks the game kinds for the bench's CD tests) |
| Release | met: `make dist` clean; twin PASS |

## How it works

**Pages.** `srconv ui` converts the PC's 256 × 256 24-bit pages at build time: `UI.PAK` (language-free pages and the
ending images) and `UI_<LANG>.PAK` per language, 8-bit or 4-bit CLUT with the textures' colour keys. A screen's pages
go into the course's VRAM, which is free in the menus; the previous picture stays on screen until the new pages are
complete (no black frames).

**2D layer.** The one `DrawTexturedQuad` the race HUD uses (P08) now has a "front" page kind: the 640 × 480 rectangles
are halved, colours, blends, solid rectangles and the iris fade follow the game's calls. The waving menu background
is rows of textured strips (D17: simplified, not removed).

**3D.** Menu models (`FRONT.PAK`, from `OPTION3.BIN`) draw with a small GTE renderer built from the racers'. The
racers on turntables, podiums and in the credits use the race's racer renderer; the title logo the P09 env map.

**Overlay (D37).** The front end's code (78.7 KiB) is `UI/FRONT.OVL`, loaded into the course arena when a screen
needs it (0.42 s) through 16 link-time stubs; `ovlgraph.py --check` fails a build where resident code jumps into it
any other way. A course load drops it.

**Languages.** Options item 6 ("Exit to Windows" on the PC) is the console's language item. Its label is built from
the language's own letters (`srconv/langlabel.py`), and the race's ICON00 page is localised too (`CHR/ICN1..4.PAK`).
P14 keeps the choice on the memory card.

## Boot time (WP7)

A cold boot of the release disc on DuckStation SCPH-101 took about 42 s from the program's start to the Sega
logo, most of it on a "LOADING" screen. The test kind's read log (`g_srCdLog`) and DuckStation's drive log
showed where:

| Step | Before | After | Change |
|---|---:|---:|---|
| ISO directory walk (59 directories; mkpsxiso writes each directory's records beside its files, so the walk seeks across the whole disc) | 9.8 s (63 reads) | one read | `FILES.TBL`: the file table written at mastering by `tools/ps1/filetable.py` (fixed size, second pass, checked against the image), read at boot; a missing or stale table falls back to the walk |
| P03–P05 bench steps (TEST.BIN, the long seek to PAD.BIN, course 1's load test, the camera path) | about 5 s | none | skipped in the game kinds, which never used them; the test kinds keep them |
| The effects bank SFX.BNK (451 KiB to SPU RAM) | 4.0 s (30 reads) | 2.0 s (2 reads) | streamed through the course arena, empty at `InitDirectSound`, instead of a 16 KiB heap buffer |
| The game's 45 `Mix_LoadWAV` calls (each read a WAV header for the mixer length) | about 7 s | none | `srconv sound` writes each effect's length into `gen/srsound.h`; the console answers from it |
| The front end's texture pages (UI.PAK, UI_ENG.PAK, SHR.PAK: rectangles of at most 16 KiB, each read through the 4-sector cache) | 12.8 s (128 reads) | 5.5 s (19 reads) | the stream buffer is the claimed arena past the overlay's code (about 270 KiB, not the lists' 16 KiB), a page that fits is read whole in one straight read and uploaded from memory; `cdRead` also reads straight into a destination 1–3 bytes off a word (data slid up) |

From the program's start to the overlay's load (the title's first screen) went from about vertical blank 2,200 to 795
in the test kind: **about 23 s less**. On the release disc through SCPH-101 (DuckStation, full BIOS intro, frames dumped every 50), the program starts at
frame 1,050; the Sega logo now shows at frame 1,800 (12.5 s later; it was about 42 s) and the title at 2,600 (26 s;
about 62 s before).

What is left: SHR.PAK (299 KiB) is larger than the stream buffer and still streams in 11 reads (2.1 s); the title's
scene and the course select's models (`TITLES3.BIN`, `FRONT.PAK`) are single reads. Later load-time work starts from
the read log (`g_srCdLog`, test kind) and `tools/ps1/isofiles.py`.

## PCSX-Redux and the menu music

The menu logs had run on DuckStation only. On PCSX-Redux (the stock app, OpenBIOS) `menu_tour` stopped about 32 s
into the run on `Abort at src/cdrom-device-readsectors.cpp:96: ReadSectorsAction got CDROM complete in wrong state`.
The build of `99ea0dd` (WP6) stopped the same way, so the abort was not WP7's. Without music (`MUSIC=none`) the log
passed.

**Cause (found 2026-11-22).** A test-only log of the drive's interrupts and of `audio/cdda.cpp`'s events (since
removed) showed the order: the music starts (Setmode, Setloc, SeekP, Play), a read comes, the music's Pause gets its
INT3 and INT2, and then the read (Setloc, Setmode, ReadN, all acknowledged) gets a second INT2 before its data.
psyqo's read action only expects an INT2 after its own Pause.
- The installed PCSX-Redux app dates from 2026-09-19, before the emulator's CD rewrite of October 2026. Its drive is
  the old pcsxr model: Pause leaves a play interrupt scheduled, the read's ReadN with a long seek sets "seek pending",
  and that play interrupt then ends the seek with a Complete (INT2).
- DuckStation never does this on any of the 21 logs. A console is not expected to: the INT2 belongs to no command.

**Fix.** The port's interrupt filter (`platform/irq_guard.cpp`, which already clears stale latches before psyqo
sees them) drops a Complete that reaches one of the game's reads (`game/cdfile.cpp` sets `g_ps1CdGameRead` around
it) before the read's Pause: psyqo's read states 1–4 (Setloc to data). The real Complete, in PAUSE_ACK, is never
touched. `g_ps1CdIrqStray2` counts the drops. The filter's two drains of the response FIFO now use `throwAway()`:
`(void)Response.access()` compiled to no read at all.

**Check.** `menu_tour` with the menu music on PCSX-Redux: before the fix every run (four) stopped on the stray INT2;
with it the trace, sound log and menu log equal the oracle. All 21 logs equal the oracle on DuckStation again.

## Choices

- **D38 (2026-11-21): the disc's file table.** Mastering writes `FILES.TBL` (hash, LBA, size per file) and the boot
  reads it instead of walking the directories. Same lookups as the walk (FNV-1a over the normalised path), same
  `MUSIC.SZ` size-only entries; the table carries its own entry, so a table from another image is refused.
- Bench steps out of the game kinds; the effects bank through the empty course arena; the effects' lengths from the
  converter (numbers only in `gen/srsound.h`, as the slot table already was); the front end's pages read whole
  through the arena past its code.
- The emerald unlock screen stays unpictured: every course's emerald is 970–2400 units off the racing line, so no
  recorded race reaches one. A route belongs to a later phase's logs (P12/P13 test routes).

## Open

- The P10 listening answer (the user).
- The emerald unlock screen's picture.
