# P13 report: roster and modes

Status: done 2026-11-25 (fully autonomous; WP2's test aid chosen by the user). Brief:
`PS1/docs/ports/sonic-r/execution/p13-roster-and-modes.md`. Plan decisions D50–D53. What each mode does and which
log checks it: `docs/ps1/modes.md`.

| WP | Result | Port |
|---|---|---|
| WP0 harness | autopilot modes (objects, balloons, chase, ability presses, reverse lines, a prefix before the autopilot), `menu_script.py ta --sub`, "race again"; 14 new logs | `8aa3118`, `d57852b` |
| WP1 characters | all ten characters race with their abilities (`race_char0`–`race_char9`); character select from menu racer packs (D51); the heaviest line-up is already `race_course4/5`'s (D52) | `34eb02f` |
| WP2 Grand Prix | `gp_tokens`: the five tokens, the challenge race won, the unlock; the save block = the oracle's (D50: the `warp=` test aid) | `6d6874e` |
| WP3 Time Attack | `ta_ghost`: two races, the second against the first's ghost; about 2.0 KiB of ghost a lap | `8aa3118` |
| WP4 Reverse, Tag, Balloon | the three sub-modes race with their HUD (no miss); the balloons drawn (D34, D53) | `d8a11fb` |
| WP5 | this report, `modes.md`, plan, skill, AGENTS; licensed DEV disc | this commit |

## Verification (2026-11-25, DuckStation SCPH-101 host, gametest)

- **Logs:** all 36 equal the oracle on DuckStation SCPH-101: P12's 21 and the attract demos, plus 15 new ones. Each
  checks the trace's 8-row CRCs, the sound log, the menu log and the save block. The run also fails on any HUD miss,
  a missing menu-pack frame, or a dropped balloon face.
- **Twin:** passes on all 37 runs, the save block included.
- **Oracle unchanged:** after the oracle gained `warp=` and `save.bin`, every reference output
  (`build/twin/ref/<hash>/*.bin`, `.sound`, `.menu`) is byte-identical to the previous oracle's.
- **The save check can fail:** `gp_tokens` against a reference save block with one int changed fails with "save block
  differs from the oracle's at int 11 (console 2, oracle 0)".
- **PCSX-Redux:** not run. Another session's Mania run was using it, and the rule is never a second instance.
  DuckStation SCPH-101 is the host of record.

## WP1: characters

- **Character select ran out of room with the unlocked roster.** Its racer models were the race packs, about 449 KiB
  for all ten. P13 makes a menu pack per character, `CHMn.PAK` (pack format 14, plan D51), with only what the screen
  draws:
  - lighting row 0 and no animation table;
  - the frames of the ANIM_STILL and WIN_POSE streams plus frame 0, reached through a frame map (`FMAP`).
  - Each is 10–20 KiB, 137 KiB for all ten. `srconv` checks every kept frame against the full pack byte for byte.
- **Effect on reads and the heap:** `menu_tour` reads 81 KiB instead of 205 and its heap peak falls from 242.5 to
  201.0 KiB. A fresh save opens character select with 46 KiB instead of 170. `race_char4`–`race_char8` read nothing
  on a cursor move (the roster comes with the screen's opening read). Race heap peaks are unchanged.
- **Pictures** (scratch, deleted): racers 4–9 in race, and Tails, Amy's car, Metal Sonic, Metal Knuckles and Egg Robo on
  character select, beside the game's frames, all match.
- **Sound:** key-ons equal the oracle's per slot, none in silence. `sndcheck.py`'s correlation is low on JET.WAV,
  Robotnik's engine loop: the game changes its gain every frame and the check renders at one volume. `race_course1`'s
  baseline passes (0.869).
- **Heaviest line-up (D52):** any unlockable player races the other unlockables (`g_aiCharAssignment`), so the line-up
  is {Metal Sonic, Tails Doll, Metal Knuckles, Egg Robo, Super Sonic}. `race_course4` and `race_course5` (Super Sonic,
  `--unlock`) already race exactly that set, so P12's numbers on courses 4–5 are its numbers. The two logs planned
  with Egg Robo as the player were dropped: he falls off the same Radiant Emerald corner on every line tried, and
  they would have measured nothing new.

## WP2: Grand Prix, tokens and the unlock (D50)

The autopilot cannot collect the tokens:
- the tokens sit on ledges and side paths 970–2,400 units off the racing line;
- `tools/ps1/route.py` searches each AI racer's line for a detour that collects them (candidate points at the token's
  height, three jump patterns, up to 20 tries each). On Resort Island it collected 0x25C and 0x25D, with a real
  return to the line, but not 0x25E (680 above the line), 0x25F or 0x1F6, nor the Chaos Emerald 0x1F2;
- with all five tokens given, it then loses Metal Sonic's challenge race by 15 race steps. 48 variants (four lines ×
  four look-aheads × three deadbands) and the Easy difficulty were tried, and none wins.

The user chose the test aid (2026-11-25). `warp=T:OBJ` stands player 0 on an object for two steps, then puts it back.
`warp=T:@R` puts player 0 in racer R's place for good. The oracle, the twin and gametest apply it at the same point
(`oracle/trace.c` `oracle_warp`, before `UpdateGameLogic`), and the release kinds do not compile it.

`gp_tokens` (`# keys: frames=7800 warp=300:0x25E,…,700:0x25D,6400:@1`):
1. Grand Prix, Resort Island, Sonic. The five tokens are collected at rows 300–700: four collect sounds, then the
   fanfare. Sonic finishes 1st.
2. The game goes to the challenge: the intro (race type 3), the race against Metal Sonic (type 4, won after the warp at
   row 6400), its replay, `special_race_unlock`, back on the menus at frame 7495.
3. At the stop, `g_charUnlockTable[5]` = 2 (Metal Sonic unlocked; 0 after a plain race). Five ints of the save block
   differ from a plain race: 11, 23, 28, 143 and 148.

**The save block check.** The oracle writes `save.bin`, its `g_saveBlock` (2,216 bytes: the unlock tables, the Grand
Prix tables `g_gpChar*`, the times), when it stops. The twin suite keeps it with the references and compares the
twin's, and `ps1_trace.sh` compares the console's from the last RAM dump. P14 writes this block to the card.

## WP3: Time Attack and the ghost

`ta_ghost` races Resort Island twice: the second race is "race again" on the results, against the first race's ghost.
- **The ghost** is player slot 1 of the second race (`g_numPlayers` = 2), as on the PC. It is the first race's inputs
  replayed, so its path in the trace is the first race's.
- It is drawn on alternate race ticks, when `g_raceOrder[2]` is 0, and only with the Ghost option on.
- **For P14:** a ghost is 2 bytes a race tick plus a 12-byte header, capped at 5,632 ticks (11,276 bytes). On Resort
  Island a lap takes 982–1,041 ticks, about 2.0 KiB; a three-lap race of 3,184 ticks (with the countdown) takes about
  6.2 KiB.

## WP4: Reverse, Tag, Balloon

- **Logs:** `race_ta_reverse` drives the line backwards. `race_ta_tag` chases the computer racers not yet tagged.
  `race_ta_balloon` steers to the balloons and finds all five.
- **HUD:** `ps1_trace.sh` now fails on `g_srHudMiss`. All three sub-modes, and every other log, ask only for regions
  the ICON01 atlas holds.
- **Reverse:** needs nothing in the renderer. The impostors, the one one-direction aid, are off by default.
- **The balloon (D34, D53):** the game's own drawing in its integer maths (`game/objects.c` `balloonModel`,
  `balloons`).
  - Each balloon still up bobs and turns with the frame counter. Its 52 vertices are projected and lit from the
    normals with its colour and the course tint, and its 34 quads keep the game's culls.
  - They are drawn as opaque textured Gouraud quads of PLAYER00's 8 × 8 patch, plus each balloon's ground shadow.
  - `race_ta_balloon`: 113 balloons drawn, 2,565 faces, at most 55 in a frame, none dropped. In the pictures beside the
    game's frames, the shape, shading and colour of the pink balloon, the collect sparkles and the counter (2/5 → 3/5)
    match.

## Memory (D31's count)

P13 costs **8.2 KiB of resident image**: the release heap room goes from 415.3 KiB at P12's head (`3a4e420`) to
407.1 KiB. The split:
- the balloon's drawing code: 3.8 KiB, inlined into `sr_objectsFrame`;
- its colour table, cut from 160 to 96 faces after measuring 55: 1.5 KiB;
- the model's positions and normals: 0.5 KiB;
- the work arrays: 0.6 KiB;
- the menu-pack and pack-check code: about 0.8 KiB.

| Courses | Race heap peak (gametest) | Free (407.1 KiB room) | Reserve |
|---|---:|---:|---:|
| 1–3 | 206.0–210.9 KiB | 196.2 KiB | 9.6 % |
| 4–5 | 249.8–254.7 KiB | 152.4 KiB | **7.4 %** |

The reserve stays above D31's ~7 %. Courses 4–5 were at 8.3 % after P12c. The difference is P12's later work packages
and P12e (room 425.4 → 415.3 KiB) plus P13's 8.2 KiB. The `gametestdbg` peaks are the same.

## What P13 leaves

- **Chaos Emeralds:** no log collects one. Their unlock (an emerald and a 1st place) runs the same
  `ShowEmeraldUnlockScreen` as the challenge race; `gp_tokens` covers that code path.
- **Two-player demos and split screen:** P15. The ghost's 2-byte ticks and the save block are P14's inputs. 30 fps on
  every course: P16.

**Release image:** `make dist` builds `build/ps1/dist/game.bin` (`b2109727…`).

**The licensed disc** (the `gamedbg` kind, with the debug overlay; port `aa9da4f7`):
`~/Files/Sonic R PS1 DEV (aa9da4f7)/` (`SonicR.bin` + `.cue`, `SHA256SUMS`; image `39f5332b…`).
- Sectors 0–11 carry `data/LICENSE.DAT` (subheaders and user data equal). Beyond them, 59 sectors differ from the
  unlicensed master, each in at most 14 user-data bytes: the directories' recording times, which mkpsxiso stamps.
- It boots through SCPH-101 with the full BIOS intro to the attract race: 19 checks pass, 0 fail, no CRC, stack or
  guard fault.
- `ds_boot.sh` PASSes at 24,120 frames. At 24,000, 24,030, 24,060 and 24,210 its last-frame sample falls on one of the
  attract race's slow frames (3 vertical blanks; about 2,100 of 10,250), as in P12 and P12c. 30 fps is P16's.
