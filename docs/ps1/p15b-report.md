# Sonic R PS1 — P15b report: two-player split screen (re-opened)

Status: **done 2026-11-30** (WP0–WP7 complete; real-console hardware checklist NOT RUN, pending user test)
Scope: `ports/SonicR-ps1`, plan `docs/ports/sonic-r/77-sonic-r-ps1-port-plan.md` (D65–D68), brief
`docs/ports/sonic-r/execution/p15b-split-screen.md`.

## WP0 — reference, census, and VS logs

### 1. PC two-player geometry (`init.c`, `hud_full.c`, `render_helpers.c`)

- **`SetupViewportConfig` (`init.c:646-815`):**
  - `g_splitScreenMode` (`SONICR.INF` int 6, default `1` in `init.c:149`) selects vertical side-by-side (`1`,
    `g_viewportIndex = 1`) or horizontal top/bottom (`0`, `g_viewportIndex = 0`, toggled in Options › Game item 14).
  - At 640×480 (PS1 320×240, halved):
    - Vertical (`1`, default): VP0 `[0, 0, 159, 239]` center `(80, 120)`, VP1 `[160, 0, 319, 239]` center `(240, 120)`.
    - Horizontal (`0`): VP0 `[0, 0, 319, 119]` center `(160, 60)`, VP1 `[0, 120, 319, 239]` center `(160, 180)`.
  - **Projection scale (`vp[4..6]`):** for `g_numHumans == 2`, `projScaleX = g_dispProjScaleX = 512` (PS1 `256`) and
    `projScaleY = g_dispProjScaleY = 512` (PS1 `256`) — **identical to single player**. The PC already **crops** the
    field of view (half width in vertical split, half height in horizontal split); it does **not** squash.
    Consequently, WP4 ladder step 7 (vertical crop) is already the PC's native projection rather than an extra lever.
  - Our console renderer reads `g_viewportArray + vp * 21` generically, so both vertical and horizontal split modes
    work identically to the PC.
- **2P HUD (`RenderHUD`, `hud_full.c:535-663`, `DrawTimerAndStatus`):** loops `vp = 0..g_numHumans-1`, sets
  `SetViewportFromConfig(g_viewportArray + vp * 21)` and `SetViewportClipRect(g_viewportConfigArray + vp * 0xC8)`, and
  calls `DrawTimerAndStatus(vp)`. `DrawTimerAndStatus` already branches on `g_numHumans == 2 && g_viewportIndex` for
  both orientations. After the loop, slot 4 (`g_viewportArray + 4 * 21`, full screen) draws `DrawSplitBorder` (2 px
  black divider at `x = 159..160` or `y = 119..120`), `DrawPauseOverlay`, and `RenderFadeOverlay`.
- **Far distance:** PC keeps full far (`g_farClipFullScreenF` captured for DC grid LOD); Dreamcast (`SONICR_DC`)
  scales `g_farClipDepth`/`Float`/`Times8` by `0.7×` per viewport. On PS1, per-view far is applied in the renderer
  only so logic stays byte-exact against the oracle.
- **VS modes (`screen_multimode.c`, `main.c:1120-1130`):** Sonic R's VS mode menu has **two** kinds: Normal Race
  (`SUBMODE_NORMAL`, 2 players) and Balloon (`SUBMODE_BALLOON`, 2 players). There is no 2-player Tag mode in the game
  (Tag exists only in 1P Time Attack).

### 2. Two-player oracle autopilot and VS logs

- Added second autopilot instance (`autopilot2=1`, `path2=`) to `source/sdl/oracle/bot.c`, `oracle.h`, `oracle.c`,
  `tools/ps1/oracle.sh`, `tools/ps1/menu_script.py` (`vs` subcommand with `--sub 0|1` and `--horiz`),
  `tools/ps1/record_race.sh` (`VS=1`), and `tools/ps1/logkeys.sh`.
- Raised `oracle.c`'s `SONICR_PS1_CONSOLE` `s_rest` table from 16 to 64 entries (+288 B in `gametest` only) so active
  pad 2 inputs in VS logs fit comfortably.
- Recorded 8 VS input logs under `tests/ps1/inputs/`, each replayed with bots off to an identical oracle trace and
  passing `tools/ps1/twin_suite.sh` (all 45/45 logs PASS, 0 differences in trace, sound log, menu log, save block,
  and integer maths):
  - `vs_course1` (3,368 rows), `vs_course2` (4,963), `vs_course3` (4,522), `vs_course4` (4,993), `vs_course5` (5,327,
    `--unlock`), `vs_course3_rain` (4,135, `weather=1`), `vs_balloon` (3,385, VS Balloon), `vs_horiz` (3,368, course 1
    horizontal top/bottom split via Options › Game).

### 3. Two-player draw census (`VS=1 tools/ps1/census_sweep.sh 60 50 42 40 30 25`)

Totals across both views combined (`views = 2`), median / 95th percentile per tick (in VS, `g_numPlayers = 2`):

| Log | Far 60 % (world / grid / scene) | Far 50 % | Far 42 % (DC 0.7×) | Far 40 % | Far 30 % | Far 25 % |
|---|---|---|---|---|---|---|
| `vs_c1` (vert) | 433/737 · 187/312 · 1065/1601 | 343/556 · 121/228 · 917/1318 | 270/446 · 85/167 · 805/1149 | 252/419 · 78/154 · 779/1113 | 178/295 · 44/90 · 659/910 | 147/236 · 30/64 · 613/794 |
| `vs_c1h` (horiz) | 667/1088 · 309/556 · 1543/2235 | 514/801 · 203/389 · 1281/1793 | 395/612 · 137/276 · 1069/1501 | 369/569 · 121/252 · 1021/1430 | 241/379 · 58/137 · 816/1110 | 191/297 · 34/92 · 740/978 |
| `vs_c2` (vert) | 330/856 · 283/330 · 1086/1626 | 279/681 · 193/238 · 941/1388 | 238/554 · 136/178 · 835/1231 | 224/526 · 122/162 · 808/1191 | 158/355 · 61/100 · 679/982 | 126/272 · 38/73 · 620/897 |
| `vs_c3` (vert) | 425/773 · 202/533 · 1142/1726 | 315/581 · 150/417 · 967/1390 | 256/463 · 116/332 · 848/1186 | 238/432 · 110/310 · 817/1145 | 146/310 · 75/205 · 677/927 | 102/245 · 59/155 · 602/840 |
| `vs_c4` (vert) | 451/1162 · 228/419 · 1264/1973 | 350/865 · 168/316 · 1070/1642 | 282/674 · 126/241 · 940/1397 | 268/640 · 117/224 · 914/1351 | 184/432 · 74/139 · 769/1111 | 146/341 · 52/102 · 694/998 |
| `vs_c5` (vert) | 344/545 · 0/0 · 690/1007 | 266/415 · 0/0 · 605/890 | 210/323 · 0/0 · 544/776 | 197/301 · 0/0 · 530/755 | 138/203 · 0/0 · 469/654 | 112/158 · 0/0 · 444/584 |

Temporary `build/census/vs_*` CSVs were deleted after summarising.

## WP1 — second controller and VS lobby

- **Port 2 polling (`platform/pad.hh`, `platform/pad.cpp`, `main.cpp`, `demo.cpp`):** extended `PS1Pad` to 8 slots
  (`Pad1a..1d`, `Pad2a..2d`). Port 2 is polled every frame when connected or in the VS lobby (`sr_frontVs`), and
  probed every 32 frames (~0.5 s) otherwise so an empty port 2 adds ~0.05 lines amortised in single player.
  `g_srPad2` exports port 2 in the same word format as `g_srPad`.
- **Player 2 input (`game/sr_console.h`, `game/game_glue.cpp`, `game/platform_ps1.c`):** `sr_consolePadBits(port)`
  and `sr_consolePadConnected(port)` feed `fill_keys()` for both players (`p = 0, 1`) through the game's key map,
  matching `oracle/platform_oracle.c` with one physical device per seat (no double-seating).
- **VS lobby notice (`ui/card.cpp`, `demo.cpp`):** updated the five-language notice to say two controllers are needed,
  and show it only while port 2 is disconnected (`sr_frontVs && !(g_srPad2 & 0x80000000u)`).
- **Checks (DuckStation SCPH-101):**
  - `menu_vs`: PASS (908 rows, sound 82 lines, menu 7);
  - `vs_course1`: PASS (3,368 rows, sound 1,598 lines, menu 9; logic median 57 / 95th 74 lines; heap peak 124.1 KiB);
  - `menu_tour`: PASS (888 rows, sound 116 lines, menu 14);
  - `ovlgraph`: PASS (overlay 97.1 KiB);
  - Visual check (`ps1_shots.sh --ref vs_course1 f900,f1960,f2160`): VS lobby (1P/2P joined + disconnected-port-2
    notice), 2P character select (Sonic + Tails), and course select all match REFPIC; temporary PNGs deleted.

## WP2 — The renderer per view

- **Architecture:**
  - `source/ps1/render/view.hh` (`ViewCfg`) and `game/draw_frame.cpp` (`gameView`) read each viewport's clip
    rectangle (`g_viewportArray + vp * 21`) and camera (`g_viewportConfigArray + vp * 0xC8`) generically, supporting
    both vertical (side-by-side) and horizontal (top/bottom) split modes without hardcoding layout.
  - **Zero-change hot assembly loops:** GTE `OFX = 160 << 16`, `OFY = 120 << 16`, `H = 256` stay unchanged. Each
    view emits GP0 `E3h`/`E4h` to clip to `[vx0..vx1, fbY+vy0..fbY+vy1]` (where `fbY = parity ? 0 : 256`) and `E5h`
    to shift centered-at-`(160,120)` 3D geometry by `(dx, dy)` (`±80` X for vertical, `±60` Y for horizontal), then
    resets `E5h` to `(0, fbY)` before that view's HUD (`sr_hudView`) and restores full-screen `E3h`/`E4h`/`E5h` before
    the 2px black split border, pause overlay, and fade iris (`sr_hudOverlay`).
  - **Zero extra OT / primitive RAM (D67):** in 2P, `m_ot[parity]` (`2048` buckets) splits into two consecutive
    ranges (VP0 `m_table[1026..2048]` + front `m_table[1025]`, VP1 `m_table[3..1024]` + front `m_table[2]`, full-screen
    overlays `m_table[1]`); `s_prims[parity]` (`23,424` words) gives VP0 half the 3D pool and VP1 the remainder.
  - Per-view CPU frustum culling (`halfW`, `halfH`) in `render/world.cpp`, `game/racers.c`, and `game/objects.c`;
    per-view `m_impOn[2][...]`; `m_waterScroll` advances once per frame (`viewIdx == 0`); precipitation uses
    `g_precipVpRange[vp] .. g_precipVpRange[vp + 1]`; `drawWorldFlash` covers the view rectangle.
  - Single-player (`g_numHumans <= 1`) runs the untouched P16 path.
- **Verification:**
  - `make -C source/ps1 GAME=1` and `GAME=1 TEST=1` clean (`ovlgraph: PASS`, overlay 97.1 KiB).
  - DuckStation SCPH-101 traces: `vs_course1` PASS (3,368 rows, 1,598 sound, 9 menu), `vs_horiz` PASS (3,368 rows,
    1,622 sound, 9 menu), `vs_balloon` PASS (3,385 rows, 951 sound, 9 menu), `vs_course3_rain` PASS (4,135 rows,
    2,141 sound, 11 menu), `attract` PASS (7,872 rows, 1,981 sound, 12 menu).
  - Single-player bit-exactness: `tools/ps1/world_ab.sh` `20 poses, IDENTICAL`; `tools/ps1/racers_ab.sh race_course1`
    `IDENTICAL`.
  - Visual inspection (`ps1_shots.sh --ref`): `vs_course1` (rows 100/450/900), `vs_horiz` (100/450), `vs_balloon`
    (100/450), `vs_course3_rain` (400/1200 — rain in both views, water shield, shadows), and `attract` (4800/5200 —
    Factory 2P demo with spinning env-mapped "R" on VP0 and "PRESS START BUTTON" centered over the split border) all
    match REFPIC with no bleed between views; temporary PNGs deleted.

## WP3 — Pacing and real-time measurement (D66)

- **Forced 2P frameskip (D66):**
  - `source/ps1/demo.cpp` forces D64 frameskip on whenever `g_numHumans > 1` in release and `SR_REALTIME=1`
    (`g_srPaced == 3`), regardless of Options › Graphics › Frameskip (`g_srFrameskip`). Single-player keeps D64 as
    the user set it; paced cost-of-record runs (`g_srPaced == 1, 2`) keep frameskip off so every race tick is drawn
    and timed.
  - `m_lag` only accumulates `vsyncs - 2` after a drawn race frame (`m_raceFrame`), preventing spurious skips right
    after course loads; capped at 1 skipped tick per drawn frame.
- **Real-time measurement mode (`SR_REALTIME=1`):**
  - `testmode.c`, `ps1_trace.sh`, `ps1_perf.sh`, and `ps1_perf.py` add `g_srPaced == 3` (`SR_REALTIME=1`), which runs
    with overlapped CPU + GPU (matching release, no GPU wait stall), forced 2P frameskip, DuckStation SCPH-101
    recompiler I-cache on, and full oracle trace/sound/menu parity checks.
  - `ps1_perf.py` computes per-frame `ticks` (1 or 2), actual overlapped `vblanks` (2 = 30 fps, 3 = 20 fps, 4+ ≤ 15 fps),
    mean drawn fps, mean logic Hz, sliding 1-second (60-vblank) window min/median drawn fps, and the WP3 gate verdict
    (**1 s min ≥ 20 fps AND ≤ 3 vblanks ≥ 99 %**).
  - Also extended `SR_LOOK` fields 8..10 (`precipStep`, `nearShadows`, `skySimple`) in `testmode.c` and `demo.cpp`
    so WP4 can sweep the full look ladder without recompiling.
- **Baseline verification (`vs_course1` at 42 % far, D61 defaults, SCPH-101 I-cache on):**
  - Trace/sound/menu: PASS (3,368 rows, 1,598 sound, 9 menu).
  - Real-time (`SR_REALTIME=1`): 2,449 drawn racing frames / 2,903 ticks (504 skipped), **logic rate 30.00 Hz exact**,
    mean drawn **25.31 fps**, 63.4 % at 30 fps (≤ 2 vblanks), 36.1 % at 20 fps (3 vblanks), 0.5 % at 4 vblanks
    (≤ 3 vblanks = 99.51 %), 1 s min 17 fps (one clustered spike peaking at 867 CPU lines; GPU worst 258 lines < 1
    vblank in serial paced run). 0 racer drops, 0 world drops, peak 15,760 / 23,424 prim words.
  - Note: `SR_REALTIME=1` still pays ~18 lines/tick (~36 lines on 2-tick frames) for `testmode.c` trace CRCs that the
    release build does not pay, so passing `SR_REALTIME=1` carries built-in headroom for release.

## WP4 — Measure, then choose look per course (D68)

- **Methodology:**
  - Added `VS=1` real-time sweep mode to `tools/ps1/full_sweep.sh` (5 courses × clear/rain/snow = 15 rows, DuckStation
    SCPH-101 with I-cache on, `SR_REALTIME=1` overlapped CPU+GPU + forced 2P frameskip).
  - Recorded 7 genuine 3-lap rain and snow 2P input logs (`vs_course{1,2,4}_rain.txt`, `vs_course{1,2,3,4}_snow.txt`,
    in addition to `vs_course3_rain.txt`) so weather-driven grip changes never send pre-recorded clear inputs off-track;
    all 7 pass `twin_suite.sh` with 0 differences.
  - Added a bit-exact 2P water-ripple cache in `render/world.cpp` (view 1 reuses view 0's `nx/ny` sine table for the
    same `m_waterScroll` counters; single player untouched) and `nearShadows == 2` in `game/objects.c` (skips far
    pickup shadows and 80-slot footprint loop in 2P only).
- **Chosen per-course 2P table (`kSplitLook` in `source/ps1/render/view.hh`, plan D68; single player untouched):**

| Course | Far % | Flat % | Ground LOD % | Impostor % | Water rows | Racer mid / cut | Precip step | Shadows |
|---|---:|---:|---:|---:|---:|---|---:|---|
| 1 Resort Island | 36 | 45 | 15 | 25 | 4 | 32 / 16 | /2 | near, no footprints |
| 2 Radical City | 28 | 25 | 10 | 20 | 2 | 32 / 16 | /2 | near, no footprints |
| 3 Regal Ruin | 30 | 25 | 10 | — | 2 | 24 / 16 | /2 | near, no footprints |
| 4 Reactive Factory | 30 | 25 | 10 | 20 | 2 | 32 / 16 | /2 | near, no footprints |
| 5 Radiant Emerald | 45 | 45 | — | — | — | 32 / 16 | — | full |

  - Horizontal split (`g_viewportIndex == 0`, courses 1–4): trims far by 8 % when > 30 % (4 % when 25–30 %) and uses
    the tighter `flat 25 / lod 10 / imp 20 / water 2 / nearShadows 2` tier to compensate for the wider 320px FOV
    (~50 lines heavier than vertical split) without penalizing vertical split.
- **Full 15-row 2P real-time sweep (shipping D68 defaults, SCPH-101 I-cache on, `SR_REALTIME=1`):**

| Course | Weather | logic | world | racers | objects | HUD | CPU | words (95th / worst) | 30fps% | <=3vbl% | mean fps | 1s min | logic Hz | drops | Gate |
|---:|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|
| 1 | clear | 53 (110) | 316 (420) | 61 (90) | 51 (66) | 42 (44) | 528 (658) | 7984 (10832 / 12288) | 79.6% | 100.00% | 27.22 | 20 | 30.00 | 0+0 | PASS |
| 1 | rain | 65 (135) | 340 (432) | 61 (65) | 61 (74) | 41 (45) | 579 (700) | 8384 (10032 / 11696) | 65.4% | 100.00% | 25.58 | 20 | 30.01 | 0+0 | PASS |
| 1 | snow | 67 (139) | 307 (409) | 61 (66) | 60 (78) | 41 (45) | 544 (674) | 7952 (10048 / 11568) | 75.0% | 100.00% | 26.67 | 21 | 30.01 | 0+0 | PASS |
| 2 | clear | 45 (58) | 263 (379) | 61 (119) | 46 (55) | 42 (44) | 461 (613) | 6336 (9552 / 11888) | 92.3% | 100.00% | 28.89 | 21 | 30.00 | 0+0 | PASS |
| 2 | rain | 57 (105) | 262 (373) | 61 (119) | 56 (67) | 41 (43) | 481 (635) | 6512 (9264 / 10832) | 89.8% | 100.00% | 28.55 | 20 | 30.00 | 0+0 | PASS |
| 2 | snow | 60 (121) | 262 (375) | 61 (120) | 56 (64) | 41 (43) | 486 (667) | 6544 (9872 / 11632) | 87.5% | 99.97% | 28.24 | 20 | 30.00 | 0+0 | PASS |
| 3 | clear | 45 (90) | 299 (365) | 61 (118) | 79 (93) | 41 (44) | 530 (633) | 6528 (8896 / 12752) | 81.8% | 99.97% | 27.49 | 20 | 30.00 | 0+0 | PASS |
| 3 | rain | 59 (122) | 300 (370) | 61 (119) | 89 (105) | 41 (45) | 563 (672) | 7248 (9216 / 13040) | 70.9% | 100.00% | 26.19 | 21 | 30.00 | 0+0 | PASS |
| 3 | snow | 64 (127) | 271 (346) | 43 (59) | 91 (103) | 44 (48) | 516 (615) | 5248 (7792 / 11184) | 86.7% | 100.00% | 28.13 | 22 | 30.00 | 0+0 | PASS |
| 4 | clear | 50 (102) | 279 (383) | 62 (121) | 67 (84) | 41 (44) | 513 (680) | 7648 (11504 / 15536) | 80.9% | 100.00% | 27.38 | 20 | 30.00 | 0+0 | PASS |
| 4 | rain | 63 (128) | 281 (371) | 61 (120) | 77 (89) | 41 (45) | 530 (665) | 7472 (10944 / 15648) | 79.4% | 99.98% | 27.19 | 20 | 30.00 | 0+0 | PASS |
| 4 | snow | 64 (130) | 296 (379) | 61 (118) | 82 (96) | 42 (45) | 555 (672) | 8640 (11152 / 14304) | 72.9% | 100.00% | 26.42 | 20 | 30.00 | 0+0 | PASS |
| 5 | clear | 39 (79) | 358 (445) | 59 (75) | 88 (102) | 42 (45) | 592 (694) | 7136 (9344 / 11264) | 61.2% | 100.00% | 25.13 | 20 | 29.99 | 0+0 | PASS |
| 5 | rain | 39 (80) | 358 (445) | 59 (75) | 88 (102) | 42 (45) | 592 (694) | 7136 (9360 / 11264) | 61.2% | 100.00% | 25.13 | 20 | 29.99 | 0+0 | PASS |
| 5 | snow | 39 (80) | 358 (445) | 59 (75) | 88 (102) | 42 (45) | 592 (694) | 7136 (9360 / 11264) | 61.2% | 100.00% | 25.13 | 20 | 29.99 | 0+0 | PASS |
| 1 (horiz) | clear | 52 (108) | 315 (421) | 61 (88) | 48 (62) | 41 (44) | 524 (654) | 7088 (9280 / 10736) | 80.9% | 100.00% | 27.38 | 20 | 30.01 | 0+0 | PASS |

- **Visual check (`ps1_shots.sh --ref` on shipping D68 defaults):** inspected side-by-side REFPIC vs PS1 frames for
  `vs_course1` (row 450, 36 %), `vs_course2` (row 600, 28 %), `vs_course3` (row 600, 30 %), `vs_course4` (row 600,
  30 %), and `vs_course5` (row 600, 45 %); all 5 courses render cleanly with zero drops, intact HUDs, and crisp
  split borders; temporary PNGs deleted.

## WP5 — Memory (D67)

- **Shared primitive buffer (`s_prims[2][23424]`, 183.0 KiB, 0 B added):**
  - VP0 is capped at half of `kPrimWordsHere - 640` (11,392 words); VP1 inherits the remainder; full-screen overlays
    keep 640 words reserved.
  - Across all 15 two-player rows + `vs_horiz`, peak combined usage is **15,648 / 23,424 words** (Reactive Factory
    rain, 66.8 % of buffer), leaving **7,776 words (33.2 %) free**, with **0 racer faces dropped** and **0 world
    objects dropped** on every course and weather.
- **Shared ordering table (`m_ot[2]`, 2,048 buckets per parity, 0 B added):**
  - VP0 uses `m_table[1026..2048]` (1,023 buckets + front `1025`); VP1 uses `m_table[3..1024]` (1,022 buckets + front
    `2`); full-screen overlays use `m_table[1]`. At `kOtShift = 6`, 1,022 buckets cover up to 50 % far with full depth
    precision (longest 2P far is 45 % on Course 5).
- **2 MiB RAM map (`memmap.py` & `ovlgraph.py`):**
  - `game` (release): image end `0x8011a4f8` (1,129.2 KiB incl. 64 KiB BIOS), **368.8 KiB heap** at 2 MiB up to the
    550 KiB course arena (`0x80176800`); overlay 96.6 KiB (`ovlgraph: PASS`).
  - `gamedbg` (DEV): image end `0x8011e0b8` (1,144.2 KiB), **353.8 KiB heap**; `ovlgraph: PASS` (24 jumps, overlay
    96.6 KiB).
  - Measured 2P heap peaks (`gametest`, stock 2 MiB): Courses 1–4 peak **124.1–129.3 KiB** (~240 KiB / **11.7 %** of
    2 MiB free in release); Course 5 (unlocked roster) peaks **218.2 KiB** (~150 KiB / **7.3 %** free in release);
    heaviest 1P (`attract`) peaks **248.6 KiB** in `gametest` (~148 KiB / **7.2 %** free in release). D31's ≥ ~7 %
    reserve holds in both 1P and 2P across every course.

## WP6 — Pause, results, sound, and saves in two-player

- **Pause from either pad (`tests/ps1/inputs/vs_pause.txt`):**
  - Recorded a 2P Resort Island log exercising both Player 1 pause/unpause (frames 2580–2660) and Player 2
    pause/unpause (frames 2740–2820) during split-screen racing.
  - Host twin: PASS (`824 rows, 0 differences`).
  - DuckStation SCPH-101: PASS (`824 rows, sound 149 lines, menu 8`).
  - Visual check (`ps1_shots.sh --ref vs_pause 340,500`): PAUSE checkered overlay renders centered across both
    views and over the split border when paused by either pad, matching REFPIC pixel-for-pixel.
- **Results and standings (`tests/ps1/inputs/menu_vs_results.txt`):**
  - Recorded a full 3-lap Resort Island VS race extending past the finish line into the 2P results/standings screen
    (`frames=6100`).
  - Host twin: PASS (`3,368 rows, 0 differences`).
  - DuckStation SCPH-101: PASS (`3,368 rows, sound 1,598 lines, menu 9`).
  - Visual check (`ps1_shots.sh --ref menu_vs_results f5750,f5950`): 2P results screen (both character models, palm
    tree, lap/total times, RETRY/EXIT) matches REFPIC.
- **Two-listener sound (`sndcheck.py` on `vs_course1`):**
  - Key-ons per slot against sound log: **equal (1,587 / 1,587)**; peak voices busy **8**; voices stolen **0**;
    plays dropped **0**; key-ons during silence **0**.
  - Audio correlation against PC reference: effects-only **0.957 at +9 ms** (best beyond 100 ms: `0.907`), rising to
    **0.968 at +9 ms** with music (+0.011 rise above an already-0.957 baseline).
- **Memory card saves (1P and 2P regression):**
  - `tools/ps1/card_roundtrip.sh`: **PASS** (full save, reload, and verify round-trip through DuckStation).
  - `tools/ps1/card_cases.sh`: **PASS** (capacity modes, drop-oldest, and damaged-slot rejection).
  - Temporary audio captures and screenshots deleted.

## WP7 — Closing checks, single-player regression fix, and DEV disc

- **Host twin (`make -C source/ps1 twin`):**
  - **54 / 54 logs PASS** (0 differences in trace, sound log, menu log, save block) on both normal twin and NODRAW
    twin; `mathcheck: 119,397,430 cases, 0 differ`; `powcheck: 5,002 volume cases, integer gains differ in 0`.
- **PCSX-Redux cross-check:**
  - `tools/ps1/ps1_trace.sh menu_vs --timeout 1500`: **PASS** (908 rows, every 8-row CRC equal, sound log 82 lines,
    menu log 7, exit 0).
- **Full DuckStation SCPH-101 trace suite:**
  - **54 / 54 logs PASS** (all 36 SP/menu/character/TA/GP logs + 17 VS clear/rain/snow/horiz/balloon/pause/results
    logs + `attract`, 0 failures, every 8-row trace CRC, sound log, menu log, and save block equal to PC oracle).
- **Single-player regression check and fix:**
  - Initial 15-row SP sweep caught a +7…+11 line regression caused by replacing compile-time frustum-cull constants
    (`160/159/120/119`) with runtime multiplies in `render/world.cpp` / `game/objects.c` and moving `drawBackdrop`'s
    water-ripple `nx/ny` arrays from the scratchpad stack into main RAM.
  - Fixed by encoding `(halfW, halfH)` as 1-bit shifts (`s_xHalfShift`/`s_yHalfShift`, zero `mult`s), keeping
    `cullBitsSplit` out-of-line in `.text.unlikely.cullBitsSplit` at `-O2` (leaving 1P's hot block untouched), keeping
    `nx/ny` on the scratchpad stack (caching to main RAM only in 2P), and trimming horizontal-split far on Course 1 to
    28 %.
  - **Re-verified single-player sweep (clear, courses 1–5 vs P16 round 7 `0ad601f`):**
    - Course 1: `452 (547)` vs `447 (543)` (+5 / +4)
    - Course 2: `427 (546)` vs `423 (543)` (+4 / +3)
    - Course 3: `508 (608)` vs `503 (603)` (+5 / +5; `world` 95th `354` beats round 7's `356`)
    - Course 4: `337 (516)` vs `334 (511)` (+3 / +5)
    - Course 5: `417 (506)` vs `417 (506)` (0 / 0; `88/3390` late frames)
    - Every course within ±5 lines of P16 round 7, 0+0 drops.
  - **Re-verified 2P real-time gate on tightest rows after fix:**
    - `vs_course4_rain`: PASS (`99.98 %` ≤ 3 vblanks, mean `27.12 fps`, 1 s min `20`, `30.00 Hz`)
    - `vs_course5`: PASS (`100.00 %` ≤ 3 vblanks, mean `25.12 fps`, 1 s min `20`, `30.00 Hz`)
    - `vs_horiz` (Course 1 horizontal split, 28 % far): PASS (`99.96 %` ≤ 3 vblanks, mean `27.74 fps`, 1 s min `20`,
      `30.00 Hz`, 0+0 drops)
  - **Single-player bit-exact A/Bs:**
    - `tools/ps1/world_ab.sh`: **`20 poses, IDENTICAL`**.
    - `tools/ps1/racers_ab.sh race_course1 race_course3 race_course5`: **`IDENTICAL`** on all three.
- **Memory & overlay (`memmap.py` / `ovlgraph.py`):**
  - `game`: image end `0x8011a4f8` (1,129.2 KiB, **368.8 KiB heap**, overlay 96.6 KiB, `ovlgraph: PASS`).
  - `gamedbg`: image end `0x8011e0b8` (1,144.2 KiB, **353.8 KiB heap**, overlay 96.6 KiB, `ovlgraph: PASS`).
- **Release & hardware checklist:**
  - `make -C source/ps1 dist`: **PASS** (`SONICR release 9bfb4d65`, `build/ps1/dist/game.bin` sha256 `46d6aa1e1320809c`).
  - `tools/ps1/ds_boot.sh --kind gamedbg --no-build`: **PASS** (`SONICR gamedbg 9bfb4d65`, `pass 09 fail 00`, stack
    free `7256`, guard `0`, DuckStation frontmost in `0`).
  - **Licensed DEV disc (`gamedbg`, `MUSIC=full`, port `9bfb4d65`):**
    - Path: `~/Files/Sonic R PS1 DEV (9bfb4d65)/` (`SonicR.bin` + `SonicR.cue` + `SHA256SUMS`, `695,331,168` bytes).
    - SHA-256: `SonicR.bin` `80365134516049772878c7413a5b160ce99a7cc80ac91bc27527bb2d73d15cde`, `SonicR.cue`
      `add2df523732b3a4badbb27930c9f713868d127a25fff4f50168d82ab53c0574`.
    - License: sectors 0–11 carry `data/LICENSE.DAT` (subheaders and user data verified equal; `FILES.TBL` and
      `CDDA.TOC` unchanged).
    - Boot: SCPH-101 full BIOS intro (24,100 frames): **PASS** (`frames=22948`, `done=1`, `pass=09`, `fail=00`,
      `stack_free=7256`, `guard=0`, `frameskip=1`).
  - `docs/ps1/hardware-checklist.md` updated with item #11 for two-pad PSone split-screen verification (all real
    console items remain `NOT RUN` pending user hardware test).








