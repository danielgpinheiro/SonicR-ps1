# Sonic R on a stock PS1: the frame's cost, and the sweep

Status: P16 WP1, started 2026-11-27. The measured table is [p16-report.md](p16-report.md) § Sweep; this file is the
method and the budget, so a later session need not rediscover them.
Scope: `tools/ps1/ps1_perf.sh` (one log's record), `tools/ps1/full_sweep.sh` (every course × weather × time of day),
`source/ps1/platform/perf.cpp` (the counters), the plan's D32/D33 and `docs/ports/sonic-r/77-sonic-r-ps1-port-plan.md` §6.

## The budget

The game runs its logic at 30 Hz (its own step, D2); the console flips at 60 Hz, so a frame has **two vertical
blanks**. The record's unit is a line of 64 µs (one scanline at 15.7 kHz is 63.6 µs), and 2 × 262.5 lines = **526
lines a frame** at NTSC. A frame is late when its **CPU work alone** or its **GPU tail alone** passes 526: the game
overlaps the two (the GPU draws frame N while the CPU builds N + 1), so the sum is not the test — except in a paced
measurement run, which waits the GPU out each frame to attribute the cost (its "frames over two vertical blanks in
series" line is a diagnostic, not the verdict).

## The record (`ps1_perf.sh NAME [CSV]`)

A trace run with `SR_PACED=1` on the windowless DuckStation host (the workspace's `duckstation-regtest` core on
`data/bios/SCPH101.BIN` — the timing of record, as P05–P12 used), one game tick a frame with each frame's GPU tail
waited out. Per race frame, from `g_srPerfRec` (`platform/perf.cpp`, the counters read from the GUEST's cycle
counters and the GPU's hblank count, so the host's speed does not change them):

| Field | What |
|---|---|
| `logic` | the game's own tick: physics, collisions, objects, the render lists |
| `world` | the world renderer: near faces in assembly, the clip path, the GPU packets |
| `racers` | the racer packs on the GTE: culls, matrices, RTPT per limb, lighting, packets |
| `objects` | rings, particles, shadows, item effects |
| `hud` | the game's 2D HUD and the fade iris |
| `cpu` | the five sections' sum (the frame's CPU work) |
| `gpu` | the tail: the ordering table's words and their GPU time, read from the GPU's timers by the next frame |
| `words` | the primitive words the frame built (the buffer's peak matters for RAM, D31) |
| `racer_drops`, `world_drops` | faces/objects left undrawn for want of buffer room — must stay 0 |

`ps1_perf.py` writes the CSV and prints median / 95th / worst per field, the late-frame count (CPU or GPU over 526,
overlapped — the verdict) and the drops. The trace is still checked against the oracle's in the same run: a faster
frame that changes the game's state fails the run.

## The sweep (`full_sweep.sh`)

Every course × weather (clear / rain / snow) × time of day (0–3), a lap by the course's input log, `NAME@W-T` forcing
the weather and the time of day. P09 measured that a time of day changes colours only (the same numbers within a
line), so `SR_SWEEP_TIMES=0` runs one time of day per weather — the full gate runs all four once. The shared
DuckStation is one host app: the script waits for it (`SR_SWEEP_WAIT`, 900 s a run by default; the GH3 port's
regtests use the same binary) and retries once. Output: `build/ps1/sweep/course<N>_<W>-<T>.{csv,log}`, `fail.txt`,
`TABLE.md` (the script writes the markdown table from the summaries).

## The baseline before P16 (P08/P09, for comparison)

Clear / rain / snow on Resort Island at 60 % far (P09 report; the table's own rows are the sweep's):

| Weather | logic | world | racers | objects | HUD | CPU | GPU |
|---|---|---|---|---|---|---|---|
| clear | 140 / 150 | 318 / 422 | 52 / 293 | 54 / 68 | 37 / 38 | 627–628 / 784 | 209 / 259 |
| rain | 151 / 160 | 324 / 421 | 106 / 290 | 79 / 96 | 37 / 38 | 701 / 838 | 227 / 280 |
| snow | 153 / 163 | 320 / 413 | 52 / 296 | 77 / 91 | 36 / 38 | 657 / 829–830 | 211 / 269 |

(median / 95th, lines of 64 µs, budget 526.) The rain row's racers are higher because that log keeps more racers on
screen, not because of the weather. D32/D33: the frame is over the budget at every condition; P16 owns the work.

## Where the cost goes, and the levers (P05–P05c, still the map)

- P05c: "no combination at 60 % far reaches 320 at the 95th" — the far distance, flat far faces and impostors are the
  look ladder (D17/D18, the user's decisions), each measured: impostors past 40 % −8/−10, flat past 70 % −8/−12,
  far 50 % −40/−48, far 50 % + flat −48/−61; the clip path in assembly ≈ −10/−15 at the 95th (the one exact option
  below, costed, not done).
- Exact (behaviour-free) options are the order of P16 WP0: the logic's hot functions (the PC sampler,
  `ps1_trace.sh --prof`: `UpdateRaceObjects` 14.7 % of the race logic, `roundPack` 12.9 %, `sr_isqrt64` 7.8 %,
  `FindNearestWaypoint` 4.4 % on Resort Island's lap), the world's fixed passes, the racers' heavy frames, the HUD.
  Each is measured on this record, one change at a time, with the trace suite after it.
