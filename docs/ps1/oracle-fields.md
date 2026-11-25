# Host oracle — run file, input scripts, traces

The oracle is the desktop game built without a window, sound device or wall clock
(`make -C source/sdl ORACLE=1 -j8 CC=/usr/bin/clang` → `build/oracle/sonicr_oracle`; `SAN=1` adds the address and
undefined-behaviour sanitizers in `build/oracle-san/`). It is the reference later phases are compared with. Run it
only through `tools/ps1/oracle.sh`, which gives it a private copy of the data.

## How it differs from the desktop build

| Piece | Oracle |
|---|---|
| Platform (`platform.h`) | `source/sdl/oracle/platform_oracle.c`: no SDL, no window, no events, no network start |
| Clock | virtual: only `platform_sleep_ms()` advances it, so `WaitForFrameCap` ends every frame at exactly +33 ms and every screen timeout runs in virtual time. 20 million clock reads without a wait stop the run (exit 3) |
| Sound | the upstream `sound/*.c` compiled unchanged against stand-in `SDL.h` / `SDL_mixer.h` (`oracle/shim/`, `oracle/sdl_fake.c`): nothing plays; "music still playing" and clip lengths come from the file sizes and the virtual clock |
| Picture | upstream's software outline backend (`SOFT=1`); its present is replaced by an optional PNG dump |
| Input | the keyboard state is filled from the input script through the game's own key map: pad 0 = player 1 keys, pad 1 = player 2 keys. No gamepad is reported. Bits `0x0200` / `0x0020` (gamepad-only ability bits) cannot be sent |
| Game code | three hooks in `main.c` (`oracle_race_setup`, `oracle_race_begin`, `oracle_trace_tick`), one accessor in `util.c` (`OracleRandomState`), the present in `r_soft_backend.c` — all behind `SONICR_ORACLE`. The release desktop build's code and data are byte-identical to before |

Frame = one presented frame since boot (menus included). Tick = one `UpdateGameLogic()` of a race loop.

## Wrapper

```
tools/ps1/oracle.sh [--tag T] [--timeout S] [--keep] [--keep-saves] [--san] [--unlock] -- key=value ...
```

Clones `../SonicR_Data` copy-on-write into `build/oracle/runs/<tag>/game`, moves `SOUND/MUSIC` to `MUSIC` in the
clone (where the source reads it), removes the files the game writes (`SONICR.INF`, `JOYSTICK.INF`, `*.GHO`), writes
the run file, runs with a wall-clock timeout, deletes the clone. `--unlock` passes the game's own switch (all courses
and characters; the character cursor then starts on Super Sonic). Output in `build/oracle/runs/<tag>/`:
`run.txt`, `oracle.log` (start / stop, one line per race begun), `menu.log`, `sound.log`, `stdout.txt` (the game's
debug log), traces and pictures. Delete the run folders when their results are read.

Files the game writes into its folder: `SONICR.INF` (settings, at exit — the oracle stops with `_Exit`, so not
written), `JOYSTICK.INF`, ghosts, and `BIN/DEMOS/<COURSE>2.DEM` when a replay is saved.

## Run file keys

| Key | Meaning |
|---|---|
| `frames=N` | stop after N frames |
| `ticks=N` | stop after N race ticks |
| `stop_at_finish=1` | stop when a race (not a demo) has finished and its loop has ended |
| `input=FILE` | input script |
| `record=NAME` | write the pad words of the run as an input script (includes the autopilot's) |
| `trace=NAME`, `poses=NAME` | state trace, camera pose trace |
| `dump=a,b,c` | write those frames as `frame<N>.png` (outline picture, 640×480) |
| `seed=N` | reseed `Random()` when a race loop begins |
| `weather=0..2`, `tod=0..3` | override weather (clear, rain, snow) and time of day after the game chose them, before the course loads |
| `autopilot=1`, `path=FILE`, `lookahead=N`, `deadband=N` | autopilot for player 1 (below) |
| `targets=I,J,…`, `detour=N`, `reach=N`, `balloons=1`, `chase=1`, `jump=P:a-b[,c-d]`, `tjump=N`, `autopilot_from=F`, `approach=I` | P13 WP0 autopilot modes (host only; `source/sdl/oracle/bot.c`'s header): objects to collect, the balloons, chasing the racers not yet tagged (Tag), ability presses, jumping near a target, a prefix that drives before frame F, the line index where the first target is driven to. A log recorded with them replays as plain pad words |
| `warp=T:OBJ[,T:OBJ…]`, `warp=T:@R` | P13 WP2 (plan D50), a **test aid**, not play: at trace row T, before the logic step, player 0 stands on object OBJ of `g_objectStructArray` (a Sonic Token, an emerald) and two steps later where it was; `@R` = racer R's place, kept. Applied alike by the oracle, the twin and gametest (`oracle/trace.c` `oracle_warp`), so a log with it stays in its `# keys:` line. Only `gp_tokens` uses it: the autopilot reaches 2 of Resort Island's 5 tokens and loses the challenge race by 15 steps |

At its stop the oracle also writes `save.bin` (P13 WP2): `g_saveBlock` (2,216 bytes: unlock tables, the Grand Prix
tables, times). The twin suite keeps it with the references (`build/twin/ref/<hash>/<log>.save`) and compares the
twin's; `ps1_trace.sh` compares the console's `g_saveBlock` in its last RAM dump.

## Input script

Text. `#` comments. One line per run of frames:

```
first-frame frame-count pad0 [pad1 pad2 pad3]      (pad words in hex, pad_bits.h)
```

Frames not covered have no buttons. Pad bits: `0008` drift left, `0040` camera, `0080` drift right, `0100`
accelerate (back in menus), `0400` jump (confirm in menus), `0800` start, `1000` up, `2000` down, `4000` left,
`8000` right.

`tools/ps1/menu_script.py gp --course N [--char-presses K]` writes the script that goes from boot to a Grand Prix
race: Start at frame 400 (title), Jump at 500 (mode select: Grand Prix), Right × K then Jump (character), Right ×
(N−1) then Jump (course). With the defaults (Sonic, Resort Island) the race loop begins at frame 752 and the
countdown (210 ticks) ends at frame 962.

`menu.log` has one line whenever the selection state changes (`screen`, `track`, `type`, `sub`, `weather`, `tod`,
`char0`, `humans`; `cursor` and `fade` are printed with it): it is how a menu script is written and checked without
a picture. `oracle.log` then confirms what started: `race 1 begins at frame 752: track 1, type 0, sub 0, players 5,
humans 1, demo 0, weather 0, tod 1, chars 0 1 2 3 4`.

The game's own demo files (`BIN/DEMOS/*.DEM`) are played by the game itself: idle from boot, the title times out
after 45 virtual seconds and the attract demos follow in order (Island, City, Ruin, Factory — a two-player
split-screen demo — and Emerald; 16,000 frames cover all five).

## Autopilot and race logs

`autopilot=1 path=FILE` makes the oracle press Accelerate / Left / Right for player 1 so that it follows a line
around the course (`FILE`: `x z` per line, world units). The line is one lap of a computer racer, taken from the
trace of an idle race by `trace.py path`. The autopilot reads game state and writes only pad words; a run recorded
with `record=` replays as a plain input script with the autopilot off. `tools/ps1/record_race.sh COURSE` does the
three runs (idle race → line, autopilot + record, replay) and requires identical traces and 3 laps.

Logs in `tests/ps1/inputs/` (pad words only, no game data):

| File | Content | Ticks |
|---|---|---|
| `race_course1..5.txt` | full 3-lap Grand Prix race per course from boot (course 5 needs `--unlock`, the header line says so) | 3,356 / 5,010 / 4,852 / 3,436 / 5,361 |
| `basic_idle`, `basic_accel`, `basic_accel_left`, `basic_accel_right`, `basic_jump` | Resort Island, Sonic, short scripted inputs; run with `frames=1700` | 948 |
| `basic_pause` | as `basic_accel`, with start at frames 1300 and 1400: paused at rows 549–648 (P08, the pause overlay) | 948 |

`tools/ps1/oracle_gate.sh [--san]` runs every log twice plus the attract demos and compares the trace hashes.

## State trace (`trace=`)

```
"SRTRACE1" | u32 header length | header text | rows
```

The header text lists every field of a row in order as `name:type` (comma separated; `i32 u32 i16 u16`, little
endian, no padding). Version 1 has 214 fields, 688 bytes per row. A row is taken right after `UpdateGameLogic()` and
written when that frame was drawn, so the camera fields belong to the same frame. Integers only.

| Fields | Meaning |
|---|---|
| `tick`, `frame`, `clock_ms`, `race` | tick since the first race of the run, frame, virtual clock, race number of the run (1, 2, …) |
| `rng` | state of `Random()` after the tick |
| `race_sec`, `intro_countdown`, `race_finished`, `race_result`, `paused` | race clock in seconds, countdown (210 → 0), end-of-race state |
| `track`, `num_players`, `num_humans`, `demo_mode` | 1–5; racers; humans; 0 race, 1 attract demo, 2 replay |
| `pad0..pad3` | `g_perPlayerInput[]` as the logic saw it |
| `cam_x/y/z`, `cam_ox/oy/oz` | camera position and orientation integers |
| `pN_…` for racers 0–4 | `posX posY posZ anglePitch angleYaw angleRoll velX velY velZ forwardSpeed lateralSpeed groundHeight trackProgress progressHighWater lap1Time lap2Time lap3Time animFrameIdx aiSegmentIdx waypointIdx lapCounter collisionLayer` (i32), `ringCount racePosition lapsCompleted groundedFlag airTimer animId loopMode itemEffectId itemEffectState abilityTimer abilityState invincTimer jumpCounter finishState charId moveMode` (i16) — the fields of `Player` (`player_struct.h`) |

Yaw is 12-bit (4096 = a full turn); heading vector = (sin, cos) of it in (x, z): 0 = +z, 1024 = +x.

Pose trace (`poses=`), same container: `tick, frame, cam_x/y/z, cam_ox/oy/oz, far_clip, clip_far, view0..view15`
(`g_viewMtx`, 4.12 fixed point).

`tools/ps1/trace.py`: `info`, `print [-f fields] [--from T] [--to T] [--every N]`, `diff A B [--tol field=N]
[--ignore a,b]` (first differing tick and field; exit 1 when different), `summary` (per race: laps, position,
progress, rings), `path` (a racer's lap line for the autopilot).

## Sound log

`sound.log`: `<frame> music track<N>.son loops=<-1|0> ms=<length>`, `<frame> music stop`,
`<frame> sfx slot=0x<NN> loops=<n> ms=<length>` — what the game started and when (the music map for P10).
