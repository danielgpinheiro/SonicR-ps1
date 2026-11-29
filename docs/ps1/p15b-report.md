# Sonic R PS1 — P15b report: two-player split screen (re-opened)

Status: in progress (WP0 done 2026-11-29)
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



