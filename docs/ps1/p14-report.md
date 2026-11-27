# P14 memory card

Status: done 2026-11-27 (fully autonomous; brief `docs/ports/sonic-r/execution/p14-memory-card.md`, plan
`docs/ports/sonic-r/77-sonic-r-ps1-port-plan.md` §4 D54–D57).
Options, records, unlocks and ghosts survive a power cycle on a standard 15-block card; every failure the brief
lists is handled with a message, never damages another game's saves, and the card is never formatted.

| WP | What | Port |
|---|---|---|
| WP0 | Census and format: the Dreamcast's files, byte layouts, compressed sizes, block timing (1,802 B for ten slots, 1,406–2,333 B a ghost, 128 vblanks a block) | `84baa0c` |
| WP1 | The driver and the device: four card files, two verified generations each, the Dreamcast's contents and LZFX, the per-frame sector adapter, the boot read fix | `008204e` |
| WP2 | The boot warning, the saving notice and the five languages (build-time 8×16 font, no VRAM) | `008204e` |
| WP3 | `srcard.py`, `card_roundtrip.sh`, `card_cases.sh`, `card_pull_test.sh`, `card_bios.sh`, `CARD1/2` and `SR_CARD_TEST/MODE`, the `ghostslots` oracle key | this commit |
| WP4 | This report, `save-format.md`, plan/skill/AGENTS, the licensed DEV disc | this commit |

Pins: port `008204e` + this commit; oracle `7b70648b5419` (one run key, `ghostslots=1`, added for P14; its outputs
without the key are byte-identical to `7270ccae3de8`); nugget `56e2e254` (plain upstream); stock PCSX-Redux
`0.1-12490` and the windowless DuckStation host (`96a5502a…`, SCPH-101). Card images are run output.

## What is on the card

| Card file | Contents | Size before compression |
|---|---|---|
| `BAHBRW-00009SAVE` | the ten `SAVE/R01..R10.SAV` slots as one bundle: 10 used flags + 10 × 2,216 B | 22,170 B |
| `BAHBRW-00009OPT` | `SONICR.INF` (the options) | 160 B |
| `BAHBRW-00009PAD` | `JOYSTICK.INF` (four pad records) | 1,128 B |
| `BAHBRW-00009GHO` | the ghost bundle `1GHO` (ten bodies, LZFX each, oldest-sequence eviction) | ≤ 20,480 B |

Each file is stored as **two generations**: the name above and the same name with a trailing `2`. A 20-byte
`SRMC` header (magic, version, kind, generation, length, CRC-32) stands in for `vmu_pkg`'s CRC and app id. A write
goes to the *other* generation, is read back and checked, and only then is the predecessor deleted; the boot
keeps the highest generation whose length and CRC check out. A damaged or older-version generation reads as no
file. That is what makes the card's own rule ("the old copy stays readable until the new one is verified")
possible without psyqo changes (D55). Nothing is ever formatted; an unformatted card has 0 free blocks and gets
the Dreamcast's `NO_SAVE` warning.

Compression is the Dreamcast's: `LZFX_HLOG` = 10 (a 4 KiB table in the 4 KiB after `FRONT.OVL`), payload only when
smaller. Measured: ten populated slots 1,802 B; a three-lap ghost 1,406–2,333 B.

## The two problems found and fixed (D55, D56)

**The SDK's sector write has no deadline after the first ACK.** With the card pulled mid-write, psyqo's callback
never fires and the fiber waits forever. `save/sectors.cpp` wraps every `readSector`/`writeSector` as one
`…Blocking` call per scene frame: the request completes with `NoCard`, SIO0 is released and the old generation
stays whole. A full 8 KiB block costs **292 vertical blanks** against the async path's 128 (the user save is
1.5–2 KiB, about 1.2 s); the notice is on screen before the first sector. The pull test (`card_pull_test.sh`,
ejects slot 1 at the eighth sector step) returns an error, keeps the image byte-identical and leaves the ghost in
`RAM_GHOSTS`.

**Boot-time card reads silently failed.** `InitDirectSound` streams the effects bank through the course arena and
calls `sr_frontOverlayLost`; `InitPadTypes`' `JOYSTICK.INF` read and `LoadGameState`'s `LoadAllGhostTimes` then
found no overlay. The ghost's total and lap times never reached `g_cpTableA`, so the first race against a saved
ghost matched the oracle for 1,216 ticks and then diverged (save block int 194). `openCard` now reads `FRONT.OVL`
back for a card read when no course pack owns the arena (never during a race); writes keep the buffered ghost
path. Boot B became the oracle again (trace, sound, menu log, save block).

## Round trip (DuckStation SCPH-101, `card_roundtrip.sh`, card in slot 2)

| Boot | Card | Result |
|---|---|---|
| A, cold | blank | `menu_ta` = oracle (3,201 rows, every 8-row CRC equal, sound log 801 lines, menu 7); the Time Attack race then writes a ghost: the card's GHO decodes to the same bytes as the oracle's `G00.GHO` |
| B, cold | A's | `menu_ta` = oracle (sound log 798 lines) and the ghost is loaded and raced: trace, sound, menu log and save block equal the oracle (D56) |
| W, cold | B's | `gp_tokens` = oracle (6,743 rows, sound 1,664 lines); the test saves the options (Spanish, music 3), the pad types and slot 0 |
| R, cold | W's | `gp_tokens` = oracle; the test reads slot 0 and `memcmp`s it with the oracle's `gp_tokens.save`: equal, then the options load back |

The same A/B/W ran on stock PCSX-Redux (the R step was cut by the job's 1,800 s limit; the DuckStation run is
the timing of record). After all four, the pre-filled foreign files' frames and data blocks are byte-identical.
`srcard.py check` passes: the four titles, CRCs, sizes and `GHO2`'s generation 2.

## The BIOS

SCPH-101 (DuckStation, no disc): slot 1 lists the four Sonic R entries with the icon and, selected, **"Sonic R
Options"** and **"Sonic R Pad Config"**; `srcard.py check` lists all four titles (`Sonic R Save Data`, `Sonic R
Options`, `Sonic R Pad Config`, `Sonic R Ghosts`). `tools/ps1/card_bios.sh` reproduces it: the host is the GH3 regression host with the `BIOS` boot token accepted as
an empty boot path (the two-line patch beside the binary, `build/ps1/bios-host/regtest_host.patch`; `build.py` and
`RECIPE.md` there too). The host changes its data root, so the card path must be absolute (the tool resolves it; a
relative path showed an empty slot).

## The failure cases

`card_cases.sh` on a disposable image per case (`SR_CARD_MODE=` forces the mode; the notice picture is kept):

| Case | Card | Result |
|---|---|---|
| No card | slot empty | `NO_CARD`: "No memory card. Progress cannot be saved. Press START to continue."; mode 1 |
| Unformatted | `srcard.py raw` | `NO_SAVE`: "Saving requires a formatted card with 3 free blocks."; mode 2; nothing written |
| Full | 14 one-block files | `NO_SAVE`, mode 2; the card unchanged |
| RAM ghosts | 12 one-block files (3 free) | "Ghosts need 3 more free blocks. The last ghost stays in memory."; mode 3 |
| Damaged | one byte flipped in SAVE's payload | the copy reads as no file (`fopen("SAVE/R01.SAV")` = NULL, status 0); the save block stays the no-card defaults; the card's bytes unchanged |
| Dropped card | `card_pull_test.sh`, slot 1 pulled at the 8th sector | the write returns an error (`probe[2]` 2), the image stays byte-identical, and the fiber keeps running (`probe[3]` 292 vblanks, frame 502 reached) |
| Both slots | slot 2: the whole round trip above; slot 1: the slot-0 write/read-back (W/R) and `card_cases.sh`, the pull test | both ports, same results |

The script ends `PASS: capacity modes, drop-oldest and damaged slot rejection` (2026-11-27). The forced mid-write
failure (`SR_CARD_TEST=F`, fails at sector 4 with `MODE=3`) leaves the committed ghost generation whole
(`srcard.py` compares it before and after). Drop-oldest (`SR_CARD_TEST=D`, three 4,000-frame
ghosts over the budget) keeps the two newest (generation 3, slots 1 and 2), the Dreamcast's rule.

Notices are in the front end's five languages (ENG/FRE/GER/ITA/SPA), white on black, from `tools/ps1/card_font.py`
(psyqo's mig68000 8×16 font, flat rectangles at build time, no VRAM). The console drew English and Spanish (the
accent path); the other three texts are in `ui/card.cpp` and share the same font and layout. The wording is above
("VMU" became "memory card", the counts are PS1 blocks).

## Memory, time, and what changed

| Measure | P13 | P14 |
|---|---|---|
| Game-kind `.bss` free (`0x80112ef0` → `0x80176800`) | 407.1 KiB | **398.3 KiB** (−8.8: the filesystem object 2.8, the resident routing/sectors/flush code, the boot hooks) |
| Reserve, courses 4–5 / 1–3 | 7.4 % / 9.6 % | **7.0 % / 9.2 %** (143.6 / 187.4 KiB at the 254.7 / 210.9 KiB race peaks) |
| `FRONT.OVL` | 78.7 KiB | **97.6 KiB** (the card UI, font, device, filesystem); loaded in 33–48 vblanks at a menu (0.55–0.8 s) |
| The card path's heap peak | — | 120.0 KiB (the ghost flush), 211.8 KiB (options + pad + slot with the test's 2.2 KiB expect); below the race's 249.8 |

The ghost flush at the race end waits for the front end (P13's no-write gate): its overlay load is 359 vblanks on
PCSX-Redux, 421 on DuckStation, the 33–48-vblank read included. No per-frame cost; the card owns SIO0 only for
the bounded sectors, and the pad stands down.

## No regressions

All 37 logs (the 36 inputs and `attract`) PASS on DuckStation with no card after the fix
(`build/p14-verify/reg`), the twin unchanged, and the oracle's reference outputs are byte-identical to the
previous oracle's. `make dist` builds (`8611ad17…`). The licensed DEV disc (`gamedbg`, debug overlay) boots through
SCPH-101: with a card, 19/19 boot checks pass at 24,030 vertical blanks and the attract races (2,014 slow frames
of 10,295, the known attract cost); with no card it shows the `NO_CARD` screen, START continues.

## What P14 leaves

- The in-game Load/Save screen's own navigation with a card was not pictured; its two calls
  (`readConfigSlots`/`LoadConfigSlot` and `SaveConfigSlot`) are what the R and W boots exercise.
- The two-player modes' saves: P15.
- 30 fps on every course: P16.
