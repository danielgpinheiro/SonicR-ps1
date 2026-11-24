# P09 report — the look: time of day, weather, water, effects

Status: done 2026-11-20 (WP0–WP6; port `ccb4b3a` … this report's commit). The frame's 30 fps is not a P09 gate:
every effect's cost is recorded for P16 (plan D33).
Scope: brief `PS1/docs/ports/sonic-r/execution/p09-look-weather-water-effects.md`, plan
`PS1/docs/ports/sonic-r/77-sonic-r-ps1-port-plan.md` (D17, D31, D33, D34), the P09 plan of 2026-11-19. Each effect's
treatment, pictures and numbers: `docs/ps1/look.md`.

The twelve conditions of Resort Island (four times of day × clear, rain, snow) render with the right content, each
set against a textured picture of the game's own frame:
- the track tinted by time of day;
- rain and snow;
- the lightning flash;
- the water reflection, with its ripple held while paused or in snow;
- the demos' env-mapped "R";
- the racers' attached sprites (ball, held item, shields, speed-gate ribbon), which P08 had not drawn.

No effect was removed (D17). The game's logic is unchanged: every input log still gives the oracle's trace.

## Exit gate

| Check (brief / plan) | Result |
|---|---|
| All 12 conditions render with the right content | met: 3 rows each beside the reference (WP1, look.md §1), rain / snow / lightning (WP2), water (WP3) |
| Effects simplified, never removed (D17) | met: none removed; the simplifications are listed below |
| Each effect's cost, per condition | met: the table below and look.md §2–§5; the frame stays over two vertical blanks (D32, D33: P16) |
| Env-mapped models | the "R": met (WP4). The balloon: drawn with its mode in P13 (D34, below) |
| Blend order, overlaps, fades, mask bits | met (WP5, look.md §5) |
| Trace parity | met: 14 logs (12 + rain and snow) on DuckStation SCPH-101 and the host twin; PCSX-Redux on race_course1, rain and snow |
| Oracle unchanged | met: REFPIC traces = the oracle's (`oracle_gate.sh`), cached traces unchanged (WP0) |
| Memory against D31 | met: 9.6 % (courses 1–3) / 7.5 % (4–5), P08 9.7 / 7.5 |
| VRAM | met: `srconv vram` clean on every course and variant; the env map took room in the HUD atlas |
| Retail BIOS | met: the game kind races the attract demos on SCPH-101 (`ds_boot.sh --kind game --frames 24000`: 3,713 race frames drawn, the third demo on Regal Ruin at the end; its frame verdict is the late frame of D32 / D33) |
| Release inert | met: no test symbol in the release or game kinds; `make dist` passes |

## Cost per condition

`ps1_perf.sh NAME@W-T` (DuckStation SCPH-101, paced, lines of 64 µs, median / 95th; budget 526 a frame). The four
times of day of a weather give the same numbers within a line (a time of day changes colours only), so one row per
weather:

| Weather (log, all four times) | Logic | World | Racers | Objects | HUD | CPU | GPU |
|---|---|---|---|---|---|---|---|
| clear (`race_course1@0-T`) | 140 / 150 | 318 / 422 | 52 / 293 | 54 / 68 | 37 / 38 | 627–628 / 784 | 209 / 259 |
| rain (`race_course1_rain@1-T`) | 151 / 160 | 324 / 421 | 106 / 290 | 79 / 96 | 37 / 38 | 701 / 838 | 227 / 280 |
| snow (`race_course1_snow@2-T`) | 153 / 163 | 320 / 413 | 52 / 296 | 77 / 91 | 36 / 38 | 657 / 829–830 | 211 / 269 |

- **Per effect** (look.md): precipitation +25 (rain) / +23 (snow) objects lines; the water's additive bands +14 GPU
  at the median; the attached sprites +1 objects line; the tint pass 1,139 lines once per course load; the flash one
  rectangle for 5 ticks a strike; the demo "R" 69 lines in the frames that draw it (demos and replays).
- **Against P08** (clear: CPU 625 / 782, GPU 195 / 246): +3 / +2 CPU and +14 / +13 GPU, the water's bands.
- **Racers.** The rain log's column is higher because that log keeps more racers on screen (median 106 against 52),
  not because of the weather.
- Every condition is over 526 at the median (CPU). That is P16's work (D33).

## Simplifications (D17: simplified, never removed)

- **ADD_SIGNED as modulation** (texel + c − ½ → texel × c / 128): exact for a mid-grey texel. The track, decorations
  and racers (WP1). The water and the "R" use the precise split: modulation by min(c, 128), then an additive pass of
  max(c − 128, 0) (WP3, WP4).
- **Precipitation's depth fade** becomes its 0.9-far cut (the console's far distance is already 60 %).
- **The lightning flash** is one additive rectangle limited to the world and racers by the mask bit, instead of a
  per-vertex add: the same where the world is lit, the full flash on half-blended things where the PC adds half (5
  ticks a strike).
- **The water's reflection rows**: 8, as P05 (6 measured, kept as a P16 option).
- **The "R"'s env map** at half size (64 × 64, 16 colours) in the HUD atlas; the depth buffer becomes 128 depth
  buckets; its square roots are integer ones (drawing only, within a texel).
- **The gate ribbon** (ADD_SIGNED at alpha 0x80): half blend with the texel × 2, darker for dark texels. (P12d: the ribbon's texels were key green on the console, so it drew nothing; now Gouraud quads in the strips' colours, `p12d-report.md`.)
- **The ball sprite** sorted 16 units further back so the model's near parts show through as with the PC's depth
  buffer.
- **Sprite fog**: the PC fades the attached sprites between 0.7 and 0.9 of far; the console cuts them at 0.9.

## Choices on the way

- **D34 (balloon in P13).** The plan expected the balloon to be env-mapped like the "R". It is not:
  `RenderBalloonModelForRace` draws a lit model whose 34 quads all sample one 8 × 8 texel patch of page 4, and only
  in Balloon submode (`AnimateBalloons`). No input log reaches that mode before P13, whose brief already covers the
  mode and its compiled-in model, so it is drawn there, with a Balloon log to check it. The "R" is the only
  env-mapped model of a race.
- **The racers' attached sprites** were found missing in WP5 (the bubble shield in the reference, absent on the
  console) and added: an effect of the original is never left out (D17).
- **The lightning reference.** REFPIC's flash does not follow the game's values; the console follows the game's
  (look.md §2).
- **Console ADX buffer 512 B** (WP2): a music open needed 16.5 KiB of heap and Radiant Emerald lost its music once
  `.bss` grew by 4 KiB. Found by the sound log alone.

## Work packages

### WP0 — reference pictures and conditions (`ccb4b3a`)

- `make -C source/sdl ORACLE=1 REFPIC=1`: the oracle with a textured raster for the `dump=` frames
  (`source/sdl/oracle/refpic.c`), traces identical to the oracle's.
- `NAME@W-T` forces a condition in the oracle and gametest alike (`tools/ps1/logkeys.sh`); `record_race.sh`
  recorded `race_course1_rain` and `race_course1_snow`; `ps1_shots.sh --ref` puts the console beside the reference.

### WP1 — time of day on the track (`a3f9c69`)

- The game's `TintTrackGourauds` rule on the course pack's vertex and flat colours at course load (1,139–1,404 lines
  once per load). The road at day went from 0.44 / 0.40 / 0.32 of the reference's mean to 0.99 / 0.98 / 0.82.

### WP2 — weather (`1eaa5ca`)

- Precipitation: the game's visible particles as additive billboards; lightning: the additive flash rectangle;
  the backdrop in its own bucket (with `1848933`, the lean loops' depth cap). Costs in look.md §2.

### WP3 — water (`73be640`)

- The ripple held while paused or in snow; the PC's ADD_SIGNED water (modulated rows + three additive Gouraud bands,
  the fill as texel + gradient − ½). 8 rows: world 318 / 423, GPU 209 / 260; 6 rows saves 3–4 lines.

### WP4 — the demos' env-mapped "R" (`14adf52`)

- Model 0 from the decompilation's data (`srconv header` → `gen/srenvmap.h`), drawn with the game's integer maths;
  69 / 75 lines mean / worst in the frames that draw it (demos and replays only); 8.9 KiB of image.

### WP5 — the racers' attached sprites, blend list, mask bits, fades (`59ee702`)

- Ball, held item, water and gold shields, gate ribbon (`game/objects.c`): objects 54 / 68 (53 / 68 before).
- `srconv check` checks the STP rule on every CLUT upload. Fades at the race's start and end and between demos match
  the reference.

### WP6 — report, docs, gates (this commit)

- The cost table above, the VRAM and memory marks, the retail-BIOS run, release inert; harness.md "The look (P09)",
  AGENTS.md commands; the workspace plan, briefs, skill and memory.

## Memory

| Image | End | Heap room at 2 MiB |
|---|---|---|
| game kind, P08 | `0x801acf54` | 332.2 KiB |
| game kind, P09 | `0x801b106c` | 315.9 KiB |

- P09 adds 16.3 KiB of image: the "R" (8.9 KiB), the billboard list's 128 more quads (4 KiB), the tint and weather
  code, the attached sprites. The ADX buffer gives 16 KiB of heap back at every music open.
- Heap peaks of the 14 logs (gametest): courses 1–3 at most 211.2 KiB, courses 4–5 255.1. Counted as D31 counts it
  (the front end an overlay): courses 1–3 9.6 %, courses 4–5 7.5 %. Stacks: game 3,328 B free, main at least 3,840.

## Open for later phases

- **Speed** (P16, D33): the frame is over two vertical blanks in every condition (table above).
- **The balloon** (P13, D34); **course-page particles** (Reactive Factory's smoke, with its course: P12).
- **Split screen** (P15): the attract demos are two-player in the reference; the console draws viewport 0.
- **Impostors** (P05d, off): render again at the new brightness before turning them on.
- **The water's fill red** stays about +20 above the reference's (look.md §3), unexplained by the rule.
