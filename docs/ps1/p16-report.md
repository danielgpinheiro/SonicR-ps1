# P16 report: performance, robustness, the suite, hardware

Status: **in progress 2026-11-27** (fully autonomous; brief `docs/ports/sonic-r/execution/p16-performance-and-hardware.md`).
What is done: WP3.5 (the stock PCSX-Redux CD stray — fixed, its gate running), WP1's tool and a partial sweep table,
WP6.2 (the console checklist), the ledger's first Sonic R rows. What is not: WP0's 30 fps work (it needs the measured
ladder and the user's look decisions), WP4's suite tiers beyond the port's own harness, WP3's soak. Every number below
is from this session's runs unless it cites another report.
Scope: the plan's §3 (budget), §6 (the ladder), D32/D33; the brief; `docs/ps1/performance.md` (the method).

## WP3.5 — the stock PCSX-Redux CD stray (fixed)

**The symptom.** `menu_tour` on the installed PCSX-Redux app (2026-09-19, before upstream's October 2026 CD rewrite)
stopped at vertical blank 3,067 — about 51 s, the same cycle every run — on psyqo's
`ReadSectorsAction got CDROM complete in wrong state` (found with a pause hook, P12b). The app posts a response that
arrives while another is queued (upstream fix `7d3bf4bd0`, "a CD response queued behind an older one is not posted"),
so the play the music's Pause leaves armed lands inside the next read's SETLOC interrupt: psyqo's `irq()` drains the
whole Cause loop in one interrupt, serves the ack, then serves the Complete to the read in **SETMODE** — a state
whose `complete()` asserts. `platform/irq_guard.cpp` (P11) sees interrupt entry only and cannot drop it.

**The fix (port-side, nugget untouched):**

- `platform/cdread.cpp` — the port's own sector read: psyqo's read action (`cdrom-device-readsectors.cpp`) copied,
  with one change: a Complete before the read's own Pause is **dropped and counted** (`g_ps1CdReadStray`) instead of
  aborting; the read's sectors, its Pause and the Pause's Complete are unchanged. `game/cdfile.cpp` calls it; every
  game kind links it (the release too; a console never sends the response).
- A **settle after the music's Pause** was tried first (`settleDrive()`: a Getstat round trip and a 1–3 vertical
  blank quiet wait, so the armed response would land while the drive was idle) and **removed**: every run with it
  froze at vertical blank 3,421 — three runs of different lengths stopped at the same vblank, the first load's
  settle — and the read action alone is what the fix needs (the bounded run without it passes 3,421 in 65 s). The
  settle shipped in no commit; the port has one mechanism, not two.

**Evidence.**

| Check | Result |
|---|---|
| DuckStation SCPH-101, every input log with the new read | 33 of 36 PASS; 3 (`race_course4`, `race_course5`, `ta_ghost`) **NOT RUN**: the shared `duckstation-regtest` host was held by the GH3 port's session (`ds_boot.sh` refuses a second instance). Not failures |
| PCSX-Redux, `menu_tour` (the gate) | **PASS** without the settle: 888 rows, every 8-row CRC equal, the sound log 116 lines and the menu log 14 equal, the load icon 1,040 frames; three runs, 2026-11-27 |
| Builds | `make dist` OK (`461d8188bc1fd31f`, the stamp carries the commit); the game kind links and its room is 405,744 B (D31's reserve unchanged) |
| Ledger | SR-001 (P11's entry-time stray, verified), SR-002 (this fix, pending its runs), SR-003 (P15's count/bar bug, verified) |

## WP1 — the sweep (tool done, table partial)

`tools/ps1/full_sweep.sh` (with `docs/ps1/performance.md`'s method): every course × weather × time of day, a lap by
the course's input log, paced on the DuckStation host, the per-section clocks, GPU tail, primitive peaks, drops and
the late-frame count into one table. P09 established that a time of day changes colours only, so `SR_SWEEP_TIMES=0`
runs one time of day per weather.

**Measured rows** (`build/ps1/sweep/TABLE.md`; median (95th), lines of 64 µs, budget 526):

| Course | Weather | logic | world | racers | objects | HUD | CPU | GPU | late |
|---|---|---|---|---|---|---|---|---|---|
| 1 Resort Island | clear | 140 (152) | 320 (424) | 52 (295) | 57 (71) | 39 (41) | 635 (794) | 210 (259) | 2,984 / 3,355 |
| 1 Resort Island | rain | 148 (159) | 271 (374) | 51 (281) | 80 (100) | 39 (41) | 575 (840) | 186 (265) | 2,201 / 3,599 |
| 2 Radical City | rain | 156 (165) | 321 (422) | 52 (306) | 91 (114) | 39 (41) | 678 (929) | 211 (289) | 3,548 / 3,599 |
| 5 Radiant Emerald | snow | 129 (135) | 322 (401) | 49 (206) | 74 (83) | 35 (37) | 621 (803) | 143 (193) | 2,969 / 3,599 |

**The other eleven rows are NOT RUN**: the shared DuckStation host (`emu/duckstation-gh3-headless/duckstation-regtest`,
one instance per host by the workspace rule) was held by the GH3 port's session throughout the sweep's window (its
regtests run back to back; `ds_boot.sh` refuses a second instance, and the sweep waits `SR_SWEEP_WAIT` = 1,800 s a
row, then records the refusal). Re-running the sweep when the host is free completes the table:
`SR_SWEEP_TIMES=0 tools/ps1/full_sweep.sh`.

**What the numbers say.** No measured row is at 30 fps: the CPUs are 575–678 at the median against 526 and 794–929 at
the 95th; the *world* is 271–322 at the median and 374–424 at the 95th (the fixed near-geometry cost, D32's "even
30 % far"), the *racers* spike to 206–306 at the 95th, the *logic* is 129–156. The GPU tail (143–211) is not the
limit. The work is CPU-bound in exactly the three places P05–P08 measured.

## WP0 — the 30 fps work (not started; the decisions it needs)

The exact options (behaviour-free) are the logic's hot functions (the PC sampler: `ps1_trace.sh --prof`), the world's
fixed passes, the racers' heavy frames and the HUD; each is measured with the record above and the trace suite after
it.

**The first profile** (`ps1_trace.sh race_course1 --prof`, PCSX-Redux, 137,677 samples = 15.7 % of the run in the race
logic; the gametest build, so `sr_crc32`/`oracle_trace_tick` carry test-only weight): `UpdateRaceObjects` 14.7 %,
`roundPack` 12.9 %, `sr_isqrt64` 7.8 %, `sr_sqrtF` 4.5 %, `FindNearestWaypoint` 4.4 %, `memcpy` 3.4 %,
`ratioAtMostShift` 3.1 %, `PointInPolygon` 3.0 %, `UpdatePlayerMovement` 2.7 %. The candidates it names: the integer
square root and the pack routine first (behaviour-free, exact-result rewrites), then the object update loop. The look steps are the user's (D17/D18): P05c measured impostors past 40 % (−8/−10 lines), flat far faces past
70 % (−8/−12), far 50 % (−40/−48), far 50 % + flat (−48/−61); at 60 % far no combination reached 320 at the 95th. The
gap at the median (≈ 50–150 lines) and at the 95th (≈ 270–400) is beyond an exact-only pass, so the phase cannot
close its 30 fps gate without a look decision; the report hands the measured table back rather than pretend.

## WP3 — long runs and robustness (queued behind the host)

Planned, not run: the attract soak (30 minutes, the strip's marks), the disc read error injection, the pad/card
cases inside the soak, the guards (every trace run already reads the stack and guard words; a guard hit fails it),
and WP3.5's three-run gate above.

## WP4 — the regression suite (the ledger's first rows; the suite tiers pending)

The port's own harness is the suite for now: the input logs (`ps1_trace.sh`, 37 including `attract`), the twin
(`make -C source/ps1 twin`), the perf record and the converter checks. The workspace suite (`tests/`) does not yet
have a Sonic R driver — the scenarios' vocabulary (boot a stage, watch symbols) does not map onto the port's log and
twin harnesses — so the registration is planned with a `tests/drivers/sonicr.py` around those commands; the ledger
(SR-001..003) is the first step. `release_inert` is the port's own `make dist` check (the debug overlay and the test
kinds): OK.

## WP5 — the second emulator and the retail BIOS (met by the harness)

Every DuckStation run above boots `data/bios/SCPH101.BIN` (the retail BIOS, `ds_boot.sh`), and the PCSX-Redux runs use
the workspace's OpenBIOS image; the differences seen are the CD model's strays (WP3.5) only.

## WP6 — the real console

- The diagnostics strip: the `gamedbg` kind's overlay (P12e, D46) — FPS, RAM, VRAM, SPU; built with
  `make -C source/ps1 GAME=1 DEBUG_OVERLAY=1`.
- The checklist: [hardware-checklist.md](hardware-checklist.md) (ten items, the photos to take, the failures to
  record).
- Results: **NOT RUN** — the phase claims nothing about the console before the user runs it.

## What P16 leaves

1. The full sweep when the shared DuckStation is free (the script and the table's format are ready).
2. WP0's exact pass on the profiler's targets, then the look ladder's decisions with the user.
3. The suite driver for `tests/`, and the soak/robustness runs.
4. The console checklist's results, recorded as they are.
