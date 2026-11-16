# P06 report — host twin

Status: done 2026-11-16 (WP0–WP5). Scope: brief `PS1/docs/ports/sonic-r/execution/p06-host-twin.md`, plan
`PS1/docs/ports/sonic-r/77-sonic-r-ps1-port-plan.md` decisions D24–D26. The twin is
`make -C source/sdl PS1SIM=1` → `build/twin/sonicr_twin`.

P06 makes every change the PS1 forces on the game's logic and checks it on the host first:

- the data comes from the packs;
- the memory model is the compact one;
- the clock is the tick;
- the maths uses no floating point.

The twin is built from the same shared sources and packs as the console, on the oracle's null platform, and its
state trace and sound log must equal the oracle's on every input log.

## Exit gate

| Check | Result | Evidence |
|---|---|---|
| Twin = oracle on every input log | **PASS, exact** on all 11 logs: the five Resort Island scripts, five full races (one per course), and the attract demos (five demo races). No tolerance used; `tools/ps1/trace_tol.txt` is empty | `tools/ps1/twin_suite.sh`, normal and SAN twin, after every commit |
| Race-result fields | exact (no tolerance anywhere) | same |
| Small static arrays ≤ 200 KiB (hard, G1) | **198.5 KiB** of the original set (214.5 with the ring store now under 64 KiB); 137.2 KiB resident in a race once the front end is an overlay | `docs/ps1/memory-model.md` |
| Memory fits the plan with its reserve | race total **1,912 KiB, reserve 136 KiB = 6.6 %**: under the 10 % rule by 69 KiB; measured levers listed for P07 (below) | `docs/ps1/memory-model.md` §"Main RAM in a race" |
| Pools: peak, capacity, no overflow | every store sized by `SR_*` from the measured peaks; `SR_POOL_CHECK` stops the twin (exit 3) and the console (`sr::stop`) on overflow; no overflow in any log | `tools/ps1/twin/peaks.sh`, `memory-model.md` |
| Float-site list complete | P02's 127 logic sites and about 86 camera sites all converted or (draw-only) compiled out; **114 call sites left in 11 functions**, all front end, fade drawing or the desktop ADX decoder (`tools/ps1/twin/float_allow.txt`); **no float in any logic or camera function** | `tools/ps1/check_link.sh --twin` (fails outside the list), `docs/ps1/float-sites.md` |
| Integer maths = oracle | `mathcheck`: 241,921,334 cases, 0 differ; in the twin, every call (about 644 k atan2, 431 k `sqrtD`, 171 k `sqrtF` over the suite) checked on the spot: 0 differ | `tools/ps1/twin/mathcheck.sh`, `source/sdl/twin/imath_twin.c` |
| Oracle unchanged | `oracle_gate.sh`: SAME on every log; reference traces byte-identical across every oracle rebuild | `tools/ps1/oracle_gate.sh`, `build/twin/ref` |
| Console not broken | `make -C source/ps1 test` PASS (boot tests, pad, stop path, and now the twin suite and mathcheck); `make dist` (image `900b64b9…`); SCPH-101 boot in PCSX-Redux (`run.sh --bios`) and in the DuckStation host (`ds_boot.sh`) PASS | this phase's last run |

## Work packages

| WP | What | Commits |
|---|---|---|
| WP0 | Twin skeleton: the desktop renderer, HUD and network out (`TWIN_DROP`, null stand-ins in `source/sdl/twin/`). RenderHUD's game-state changes moved to `frame_logic.c` (SrFrameLogic). `twin_suite.sh`, with oracle traces cached by the oracle binary's hash | `dffee7a` |
| WP1 | Tick clock only: `WaitForFrameCap` → `platform_frame()` under `SONICR_PS1`; the twin imports no host time function | `601a76c` |
| WP2 | Pack checks in `source/ps1/pack_core.c` (C, shared). D26: track-face animation skipped under PS1. `LoadTrack3`, terrain, AI and tile map read in place from the course pack; ground key mask (`KEYM`). Format 8 | `7c16d42`, `6b7eb0d`, `c9cb916`, `bf4eda8`, `5a2d600` |
| WP3 | Memory: `check_link.sh --twin`, `meminv.py`, `peaks.sh`, SAN twin; small arrays 414 → 198.5 KiB; large stores 6.3 → 3.1 MiB; host / MIPS width checks | `04b6f67` … `6e07f1c` |
| WP4 | Integer maths `source/ps1/sr_imath`; every logic and camera float site converted or (draw-only) compiled out; dependency tracking in `source/sdl/Makefile` | `97ea4bd` … `ea7faa7` |
| WP5 | `floatcheck.py` + allowed list; `make -C source/ps1 twin` / `test`; docs | `9ee1e13`, `e14a271`, this report |

## Decisions (logged in plan 77 §4)

- **D24:** racer models, animations and lighting tables keep their file loaders in the twin. Their pack form and the
  15-bit lighting come with P08. Their bytes are counted in the memory report.
- **D25:** an integer site must give exactly the oracle's integer. A tolerance would go in `trace_tol.txt`, never on
  a race result. Setup-only sites may stay float. In the end no tolerance and no setup exception were needed in the
  logic.
- **D26:** the texture animation that rewrites track faces (`SR_TRACK_FACES`) is skipped under PS1; the console
  renderer animates from the pack (P09).

Choices made on the way, without stopping:
- **Draw-only float code is compiled out under `SONICR_PS1`** rather than converted:
  - the float camera fields;
  - `BuildD3DViewMatrix`;
  - the float far clip and fog reciprocals;
  - `sky_render.c` (dropped from the twin);
  - the weather particles' drawing tails.

  Only the desktop renderer reads them. The PS1 renderer works from the integer camera and the same particle
  arrays, so no effect is removed (D17).
- **libm's last bit.** Near an integer ratio within about 2e-13 steps of a boundary, the oracle's `atan2` result
  follows macOS libm's rounding; the integer form gives the true angle. Ratios that close exist (mathcheck builds
  them) but never occurred in the suite's 644 k calls. This is documented (`float-sites.md`), not tolerated: the
  traces are exact. It does not meet the stop condition, because no race-result field changes.
- **The shadow and sound-pan angles** are not in the trace. Rather than add trace fields, the twin cross-checks
  every integer-maths call against the oracle's expression at run time (exit 4 on a difference).

## Findings worth keeping

- **Seven spellings of "radians to steps".** They differ only near step boundaries:
  - C (`0.15915494327375637`, the float `1/(2π)`) and C15 (the same printed to 15 digits) are 1.14e-9 too large;
  - L (`651.8986469`) is 6.75e-12 too small, and its exact diagonals and axes come out one step low;
  - K, DIV, INV and the `lrint` ROUND form are exact to the last bit.

  An integer `atan2` must know which spelling a site uses.
- **The twin's Makefile had no header dependencies.** A stale object once linked against an old header. The oracle
  and twin builds now use `-MMD -MP`.
- **`InitFarClipAndFog`'s reciprocal table is written and never read.** `g_camYawRad` / `g_camPitchRad` are
  write-only copies.

## Open items handed on

| Item | To |
|---|---|
| Reserve 6.6 % vs the 10 % rule. Measured levers: object structs sized for the race (−17 KiB, after the P11 overlay); primitive buffers at the measured worst (about −40 KiB); ghost recording at the race's real length (up to −48 KiB, changes the game's own limit, so it is a user choice) | P07, when the console links this code and measures its own budget |
| Tangent table 8.2 KiB: a Q31 table with an exact recheck at the boundary would halve it | P07 if RAM is short |
| Allowed float list: front end (P11), fade drawing (P09), ADX (P10) | those phases |
| `TrackBackfaceCross` must stay unsigned (desktop renderer, not in the twin) | P09 renderer |
| Racer packs (D24) and the 15-bit lighting (D19) | P08 |

## Commands

```bash
make -C source/sdl PS1SIM=1 -j8 CC=/usr/bin/clang        # the twin: build/twin/sonicr_twin (SAN=1: build/twin-san)
tools/ps1/twin_suite.sh [--build] [--only NAME] [--keep]  # twin vs oracle on every log (3 s); TWIN_BIN= for the SAN twin
make -C source/ps1 twin                                   # twin suite + mathcheck, host only (5 s); `test` runs it too
tools/ps1/twin/mathcheck.sh [MILLIONS]                    # integer maths vs the oracle's expressions
tools/ps1/check_link.sh --twin [--keep]                   # MIPS sizes of the shared set; fails on float outside the list
python3 -I tools/ps1/twin/meminv.py [--md|--small]        # arrays, sizes, readers, class (needs --keep above)
tools/ps1/twin/peaks.sh                                   # pool peaks over every log (SR_TWIN_PEAKS=1)
python3 -I tools/ps1/twin/gen_atantab.py                  # regenerate source/ps1/gen/sr_atantab.h
```
