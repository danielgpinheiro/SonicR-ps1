# P02 report — census and feasibility

Date: 2026-11-15. Brief: `PS1/docs/ports/sonic-r/execution/p02-census-and-feasibility.md`.
Result: **done; stopped at gate G1** (the user's decision). The measurements and the recommendation are in
`docs/ps1/p02-feasibility.md`; this file is the exit gate and the record of the phase.

## Pins

As `docs/ps1/pins.md`; `mipsel-none-elf-gcc` 16.2.0 for the size measurement. Commits on `ps1`: static census,
oracle draw census (`census=`, `far_pct=`), sweep and pose lists, texture census and VRAM plan, MIPS size check,
and the commit that carries this report.

## Commands that ran

```bash
python3 -I tools/ps1/census.py table && python3 -I tools/ps1/census.py detail
make -C source/sdl ORACLE=1 -j8 CC=/usr/bin/clang
tools/ps1/oracle_gate.sh                       # with the counters compiled in
tools/ps1/census_sweep.sh                      # 5 courses x 4 far distances
python3 tools/ps1/make_poses.py
python3 tools/ps1/census_cost.py
python3 -I tools/ps1/texcensus.py report; python3 -I tools/ps1/texcensus.py json build/texcensus.json
python3 -I tools/ps1/texcensus.py sheet <scratch>/worst_cells.png     # looked at, deleted
python3 tools/ps1/vramplan.py --check build/texcensus.json
python3 tools/ps1/vramplan.py --check --scenario lean build/texcensus.json
tools/ps1/check_link.sh
make -C source/sdl release -j8 CC=/usr/bin/clang   # section hash, then release-clean
```

## Exit gate

| Line | Result | Evidence |
|---|---|---|
| Census reproduces the plan's table | PASS | `census.py table`: the five rows equal the plan's §2.4 table, number for number |
| Counters do not change behaviour | PASS | `oracle_gate.sh` with the counters in: 11 of 11 SAME, the hashes of P01 (`ea433245`, `b8436394`, `402c1077`, `74fd6788`, `9987b412`, attract `5bf2102c`); release desktop build: code and data sections still hash to `69a417986b9d…` |
| Far sweep is picture-only | PASS | `census_sweep.sh`: the state trace hash is the same at 100 / 75 / 60 / 50 % on all five courses (exit 0, no "TRACE DIFFERS") |
| Pose lists | PASS | `tests/ps1/poses/course1..5.csv`, 20 poses each (12 by primitives, 8 by covered pixels, 30 ticks apart, countdown excluded), each with tick, frame, source log and its trace hash |
| VRAM plan has no overlap | PASS | `vramplan.py --check`, both scenarios: "no overlap, everything inside 1024x512"; 9 course variants |
| Code size | PASS | `check_link.sh`: 67 objects, 0 not compiled; table in the feasibility report §6–§7 |
| Every number tagged | PASS | feasibility report: MEASURED (host) or INFERRED per section, commands in its §9 |
| Master plan's budgets replaced | PASS | plan §6, §9, §11 updated in the workspace repository |

Peak RAM / VRAM / SPU RAM, frame time on the console: not applicable (no console code). No emulator ran.

## Decisions taken

1. **Per-frame counts come from one place**: the backend's draw entry counts primitives, vertices and covered
   pixels per class; the class is set by one-line tags at the call sites of the view's draw sequence
   (`hud_full.c`) and inside the course loop (`render_track_sdl.c`), all behind `SONICR_ORACLE`.
2. **Covered pixels** are the area of each submitted polygon clipped to the view, at 320×240: overdraw is
   counted, order is not known.
3. **The far sweep scales the game's own value** in `InitFarClipAndFog` (`far_pct=`). It turned out that the
   race value is the game's draw-distance setting (`255 + 192 × level`, level 4 by default), so 60 % is close to
   the game's own level 2.
4. **Texture unit = the 32×32 cell** (86 % of faces map exactly one). The 4-bit threshold is deliberately
   cautious and was checked by eye on the 40 worst cells.
5. **`check_link.sh` does not link**: the bare-metal compiler has no C library, so the files are compiled against
   declaration-only headers (`tools/ps1/sizecheck/include`) and the object sizes are summed. That is an upper
   bound (a link drops unused functions). The brief's name is kept.
6. Character geometry was not parsed file by file (the brief's item 1.4): the racers are counted as drawn (five
   racers: up to 844 primitives) and sized from their files; the per-limb table belongs to P04's converter.

## Not run / left out

- Faces near-clipped per tick are not a separate column (the clipped polygon is what is counted).
- Sky treatments were sized, not rendered; the choice is P05 / P09.
- Two-player views were not priced (the Factory attract demo is the reference when P15 needs it).

## Things noticed, not changed

- Each course file ends 6 bytes before the end of its last section; the game reads to the end of file.
- A few part vertices carry colour values above 255.
- Radical City, Regal Ruin and Reactive Factory load pages of Resort Island and of each other (shared scenery
  textures): the converter must pack by use, not by course folder.
- The small static arrays of the shared code add up to 391 KiB, more than twice what the plan assumed for game
  state: a P06 item.

## Cleanup

Deleted: `build/census/` (20 CSV files and pose traces), `build/census_sweep.txt`, `build/census_cost.txt`,
`build/texcensus.txt`, `build/texcensus.json`, `build/sizecheck.txt`, the release desktop build, the oracle run
folders, and the contact sheet in the scratch directory. Kept: `build/oracle` (the oracle binary). Nothing was
written into the data folder.

## Next step

Gate G1 was answered on 2026-11-15: go, with the draw distance cut and every effect kept (simplified where
heavy) — feasibility report §8 and §10. Next P03 (psyqo skeleton, disc,
harness) and P04 (converter), each with its plan first.
