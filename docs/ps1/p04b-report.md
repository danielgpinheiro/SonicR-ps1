# P04-B report — converter `srconv`: racers, sound, the front end, the whole game in one command

Date: 2026-11-22. Brief: `PS1/docs/ports/sonic-r/execution/p04-converter.md` (work packages 3.4, 4, 5, 6 and 7.4;
the approved plan split P04 into A before gate G2 and B after it). Result: **done.**

P04-B never ran as a phase of its own: each later phase converted what it needed, against formats its console code
had measured. This report closes P04 against its exit gate and points to where each part was done.

## Where each work package was done

| Work package | Done in | What `srconv` writes | Evidence |
|---|---|---|---|
| 3.4 shared sets (racers, items, HUD, font) | P08 WP2–WP5 | `SHR.PAK` (PLAYER00 / 01, 8-bit, VRAM row 1), the HUD atlas (`hud.py`, `gen/srhud.h`) | `docs/ps1/p08-report.md`, `docs/ps1/hud-layout.md` |
| 4 characters | P08 WP2 / WP3; P11 WP6 | `CHR0–9.PAK` (16-bit vertices, the game's face order, 15-bit lighting, 12-bit animation fields; five racers 198.5 KiB); `ICN1–4.PAK` (the race's ICON00 per language) | `docs/ps1/p08-report.md`, `docs/ps1/p11-report.md` |
| 5 screens and fonts | P11 WP1–WP6 | `UI.PAK`, `UI_<LANG>.PAK`, `FRONT.PAK` + `FRTEX.PAK`, `TITLE.PAK`, `RES<n>.PAK`, `RTX<n><v>.PAK`, `gen/srui.h`; the env-map logo (`envmap.py`), pad glyphs, language labels | `docs/ps1/p11-report.md`, `docs/ps1/ui-layout.md` |
| 6 sound | P10 WP1 | `SFX.BNK` (451 KiB of SPU ADPCM), `RPL1–6.BNK`, `gen/srsound.h` (slots, clips, and since P11 the effects' lengths) | `docs/ps1/p10-report.md`, `docs/ps1/sfx-banks.md` |
| 7.4 the disc list | P03, P10, P11 in `tools/ps1/mkdisc.sh` | — (see the choice below) | `docs/ps1/harness.md` |

## What this step changed

`srconv.py all` converted only the courses; the racers, sound and front end were three more commands, and course 1's
impostor page needed `campath.py`'s `CAM1.BIN` already in the output folder. Now `all` converts the whole game:
- it writes any camera path an impostor course lacks (`IMPOSTOR_COURSES`, course 1 today; `campath.py` runs the
  oracle), then every course, then `chars`, `sound` and `ui`;
- `hashes.txt` lists every `.PAK` and `.BNK`;
- `--twice` builds the sound bank, the pages and the scenes twice and compares;
- the exit status fails if any step's check fails. The single commands stay.

## Exit gate

| Check | Result |
|---|---|
| `srconv all` converts the whole game deterministically | met: from an empty folder, 96 packs and banks plus `CAM1.BIN` in 66 s; `--twice` identical for sound, pages and scenes; every file byte for byte equal to `build/ps1data`, the set the 21 logs and the release disc were checked with |
| `check` passes | met: `srconv check` PASS (container, logic data byte for byte, geometry, textures, mask bits, limits); `chars`, `sound` and `ui` checks PASS |
| VRAM plan without overlap, packs within the RAM budget | met: `srconv vram` no overlap inside 1024 × 512; course packs as P04-A; racer, front-end and sound sizes as P08 / P11 / P10 measured on the console |
| previews match the oracle | met for courses in P04-A (25 views); racers, screens and HUD beside the game's own frames in P08, P09 and P11 |
| format document | met: `docs/ps1/asset-format.md` |

## Choices

- **The disc's file list stays in `tools/ps1/mkdisc.sh`**, not a `srconv disc` step. The list depends on the build
  kind (test files, music mode, `FILES.TBL`'s second mastering pass) and on the program, not on the game data;
  `mkdisc.sh` already checks that every pack it needs exists and reads the VRAM CRCs through `srconv vramcrc`.
- Courses 2–5 have no impostor page until P12 records their camera paths (impostors are off by default, D23).
