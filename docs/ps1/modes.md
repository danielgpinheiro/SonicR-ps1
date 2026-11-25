# The single-player modes on the console (P13)

Status: P13, 2026-11-25. Brief: `PS1/docs/ports/sonic-r/execution/p13-roster-and-modes.md`. Report:
`docs/ps1/p13-report.md`. Plan decisions D50–D53 (`PS1/docs/ports/sonic-r/77-sonic-r-ps1-port-plan.md`).

Every mode is the decompilation's own logic, rules and screen flow. The console draws it and does its file and memory
work; each row below is checked by input logs that equal the oracle on DuckStation SCPH-101 (`tools/ps1/ps1_trace.sh
NAME --ds`: the trace, the sound log, the menu log, the HUD census and the save block) and on the twin.
Two-player split screen and the multiplayer modes are P15, memory-card saves P14, 30 fps P16.

## Characters

| Id | Character | Log | How it is reached |
|---|---|---|---|
| 0 | Sonic | `race_char0` | default |
| 1 | Tails | `race_char1` | default |
| 2 | Knuckles | `race_char2` | default |
| 3 | Amy (her car) | `race_char3` | default |
| 4 | Dr. Robotnik (his Eggmobile) | `race_char4` | `--unlock` (the game's switch) |
| 5 | Metal Sonic | `race_char5` | `--unlock`; in play: the Resort Island challenge race (`gp_tokens`) |
| 6 | Tails Doll | `race_char6` | `--unlock` |
| 7 | Metal Knuckles | `race_char7` | `--unlock` |
| 8 | Egg Robo | `race_char8` | `--unlock` |
| 9 | Super Sonic | `race_char9`, `race_course5` | `--unlock` (all seven emeralds in play) |

- Each log is a full Grand Prix race on Resort Island with jump held on a pattern (`jump=P:a-b,c-d`), so the
  character's ability (double jump, flight, glide, hover, Amy's and Robotnik's boosts) is used during the race.
- **In race:** the racers' packs `CHRn.PAK` (format 14). Racers 4–9 were checked in pictures beside the game's own
  frames, the vehicles and Super Sonic included.
- **On character select:** the menu packs `CHMn.PAK` (P13 WP1, format 14 INFO flags bit 1). They hold lighting row 0
  and only the frames character select shows: the ANIM_STILL and WIN_POSE streams, plus frame 0, through a frame map
  (`FMAP`). They take 10–20 KiB each, 137 KiB for all ten (the race packs: about 449 KiB). A frame the screen asks for
  and the pack lacks counts in `g_srMenuFrameMiss`, which fails the run.
  - Before P13, character select read whole race packs. With menu packs, `menu_tour` reads 81 KiB instead of 205 and
    its heap peak falls from 242.5 to 201.0 KiB (gametest). A fresh save opens character select with 46 KiB instead
    of 170.
- **Voices and effects:** key-ons equal the oracle's per SPU slot (`race_char4` 101 / 101, `race_char6` 97 / 97),
  none in silence. `sndcheck.py`'s correlation is low on Robotnik's engine (JET.WAV): its gain changes every frame
  (`SFX_SetVolume`), while the check renders at one volume. This is a limit of the check, not a fault.
- **The heaviest single-player line-up:** any unlockable player races the other unlockables (character select's scan of
  `g_aiCharAssignment`), so the five racers are {Metal Sonic, Tails Doll, Metal Knuckles, Egg Robo, Super Sonic}.
  `race_course4` and `race_course5` (Super Sonic, `--unlock`) already race that set, so P12's reserve on courses 4–5
  covers it: heap peaks 249.8 and 254.7 KiB of 364.0 (gametest).

## Grand Prix

- One race per course: `race_course1`–`race_course5` (P08–P12), each with the results and podium in `menu_results`.
- **Sonic Tokens and the challenge race:** `gp_tokens`, Resort Island with Sonic.
  - The five tokens are collected: four collect sounds (0x1B), then the fanfare (0x23). The HUD's token counter
    counts them.
  - Sonic finishes 1st, so the game goes straight to Metal Sonic's challenge: its intro (race type 3), the race
    (type 4), its replay.
  - Winning the challenge race runs `special_race_unlock` (`ShowEmeraldUnlockScreen`) and returns to the menus.
  - The save block at the end has `g_charUnlockTable[5]` = 2 (Metal Sonic unlocked). It equals the oracle's on the
    console and on the twin, all 2,216 bytes.
- **The `warp=` test aid** (plan D50). The tokens sit on ledges and side paths 970–2,400 units off the racing line.
  - The autopilot, even with `tools/ps1/route.py`'s detour search, collects 2 of Resort Island's five, and none of
    the Chaos Emeralds.
  - It also loses the challenge race by 15 race steps on every line and look-ahead tried (48 variants; the Easy
    difficulty is no better).
  - So `gp_tokens` stands player 0 on each token for two steps (rows 300–700), then puts it back. At row 6400 it
    takes Metal Sonic's place.
  - The oracle, the twin and gametest apply the key alike, so the log checks the console's unlock path exactly. It
    is not a record of play.
- **Chaos Emeralds** (type 6 / 8 pickups, with a 1st place: `ShowEmeraldUnlockScreen`) take the same unlock code
  path as the challenge race (`g_raceCheckpoint` bits). No log collects one.

## Time Attack

| Sub-mode | Log | Checked |
|---|---|---|
| Normal | `menu_ta` (P11), `ta_ghost` | the race, its HUD; `ta_ghost`: two races in a row ("race again" on the results), the second against the first's ghost |
| Reverse | `race_ta_reverse` | the line driven backwards (`REVERSE=1`); HUD census with no miss; the renderer needs no change (the impostors are off by default) |
| Balloon | `race_ta_balloon` | five balloons found (`balloons=1`); the balloons drawn (below); the balloon counter |
| Tag | `race_ta_tag` | the computer racers chased and tagged (`chase=1`); HUD census with no miss |

**The ghost** (`ta_ghost`, WP3):
- The ghost is player slot 1 of the second race (`g_numPlayers` = 2), as on the PC. It is a replay of the first race's
  inputs, and the trace shows its path equal to the first race's.
- It is drawn on alternate race ticks, when `g_raceOrder[2]` is 0, as the game draws it, and only with the Ghost
  option on (`g_ghostToggle`).
- Recording: one input short per race tick (`input.c`). The `.gho` file is a 12-byte header (total, best, count) plus
  2 bytes a tick, capped at `GHOST_BUFFER_FRAMES` (5,632 ticks = 11,276 bytes).
- Measured on Resort Island: a lap takes 982–1,041 ticks, about 2.0 KiB; a three-lap race (3,184 ticks with the
  countdown) about 6.2 KiB. This is the figure P14's card format starts from.

**The balloons** (WP4, plan D34):
- `AnimateBalloons` and `RenderBalloonModelForRace` run in the game's integer maths on the console (`game/objects.c`
  `balloons`):
  - each balloon still up bobs and turns with the frame counter;
  - its 52-vertex model is lit from its normals with the balloon's colour and the course tint;
  - it is drawn as 34 opaque textured Gouraud quads of PLAYER00's patch (128..135, 192..199; `RemapBalloonTpages`).
    The ADD_SIGNED colour becomes the GPU's texel × colour / 128, as for the racers;
  - the game's culls are kept: centre radius 0x5F, corner depth with bias 0x20, far + 32, back faces, all corners off
    one edge;
  - each balloon has its ground shadow (`SubmitGroundShadow`: the pickup shadows' disc).
- `race_ta_balloon`: 113 balloons drawn, 2,565 faces, at most 55 in a frame, none dropped, 111 shadows. Pictures beside
  the game's frames match: shape, shading, colour, the collect sparkles, the counter going from 2/5 to 3/5.
- Memory: the colour table `g_srLitRgb` (96 faces, 1.5 KiB), the model's positions (312 B; the desktop vertex table
  stays compiled out) and the per-vertex work arrays (624 B).

## Attract demos

`attract` (P07–P12) runs the five demo races idle from the title. The two-player demos draw viewport 0 until P15.
