# The front end's screens (P11)

Status: WP0 inventory 2026-11-20 (the source, the oracle's `stdout.txt` / `sound.log` / `menu.log` on the menu input
logs, `tools/ps1/ovlgraph.py`). Later work packages add each screen's console drawing and pictures.
Scope: every screen around the race. The plan is P11 (`PS1/docs/ports/sonic-r/execution/p11-front-end.md`); the music
per screen is in `docs/ps1/music-map.md`.

## Flow

`main()` (`source/sdl/src/main.c`, `sr_game_main`) is the screen flow and the race loop in one function. It calls
each screen, which runs its own loop of frames on the game's fiber (D10) and returns a code (`SCREEN_OK`, `BACK`,
`TITLE`, `TA`, `MP`, `OPTIONS`, `LOADSAVE`, `TIMES`, …).

```
Sega logo → TT logo → title ──(45 s idle)──→ attract demos → title
                        │ Start
                        ▼
                  mode select ── Options ── Times (ranking) / Load-Save / pages: Game, Sound, Graphics, Controls
                    │  │  │  └── Multiplayer (network: out of scope)
                    │  │  └── VS: players join (12 s count) → character select → course select → race
                    │  └── Time Attack menu → character select → course select → race
                    └── Grand Prix → character select → course select → race → results → next race / podium
```

## Screens

Read from the source; the rows the menu logs below pass through are confirmed by the oracle (the screens' DebugLog
lines and their sounds). The music tracks are those of `docs/ps1/music-map.md`. Pages are 256 × 256 24-bit `.RAW` texture pages (the menus'
come from `BIN/OPTION`, the installer copies the chosen language's `LOCALISE/<LANG>/_X.RAW` over them).

| Screen | Source | Pages | 3D | Inputs | Music | Leads to |
|---|---|---|---|---|---|---|
| Sega logo | `SegaLogoScreen` (screens.c) | TITLES00 | `RenderLogoQuads` | ends after 3 s; Jump + Accelerate together skip | — | TT logo |
| Traveller's Tales logo | `TravellersTalesLogoScreen` | TITLES00 | `RenderLogoQuads` | as the Sega logo | — | title |
| Title | `TitleScreen` (scene: `InitTitleScreen`, game_loop.c: `TITLES3.BIN`, pages TITLES00, ICON01, PLAYER00 / 01) | 4 | the env-mapped "SONIC R" logo (`RenderEnvMappedModel3D`), the five racers (`Draw3DModelD3D`), `RenderTitleLogo` | Start | 2 (once) | mode select; 45 s idle: attract |
| Mode select | `MainMenuScreen` (screen_menu.c) | SONICR, SMODE00 | the racer of the item (`Draw3DModelD3D`), waving background | Left / Right, Jump, Accelerate = back | 5 | Grand Prix, Time Attack, VS, Multiplayer, Options; 30 s idle: title |
| Character select | `CharacterSelectScreen` (screen_charsel.c) | SONICR, SCHAR00 | the racer on its turntable (`RenderCharacterOnPodium`), waving background | Left / Right, Jump, back | 5 | course select |
| Course select | `CourseSelectScreen` (screen_course.c) | SONICR, SCRSE00, SCRSE01 | the course model (`Draw3DModelD3D`), waving background | Left / Right, Jump, back | 5 | the race (loading) |
| VS: players join | `MultiPlayerScreen` (screen_course.c) | SONICR, MP00 | waving background | Start on pads 2–4 joins; a 12 s count with a beep a second | 5 | character select (≥ 2 players) or back |
| Time Attack menu | `TimeAttackModeSelect` (screen_timeattack.c) | SONICR, STAMOD00 | racer model, waving background | Left / Right, Jump, back | 5 | normal, reverse, balloon, tag → character select |
| VS mode menu | `MultiPlayerModeSelect` (screen_multimode.c) | SONICR, SMPMOD00 | racer model, waving background | as above | 5 | VS race kinds |
| Options | `OptionsMenuScreen` (screen_misc.c) | SONICR, OPT00, OPT01, CTRL00 | waving background | Up / Down, Left / Right (values), Jump, back | 5; silent on the Sound page except the music test | Times, Load/Save, pages, back |
| Times (ranking) | `TimeRankingScreen` | SONICR, RANK00 | racers on podiums, models | Left / Right (course), back | 5 | Options |
| Load / Save | `LoadSaveScreen` (+ `LoadSaveScreenInit`, `RenderSlotD3D`) | SONICR, LOAD00 | waving background | slots | 5 | Options (P14 brings the memory card) |
| Loading | none: the iris closes to black and the screen stays black while the course loads (WP3: the oracle's frames, the console the same; LOAD00 is the Load / Save screen's page only). P12b WP3 (plan D39): after 15 vertical blanks of any load, the console draws the spinning Sonic R emblem (fan art by chrispypixels) in the bottom-right corner of black and frozen frames (`ui/loading.cpp`); menu frames that redraw get none | — | — | — | (the hold, P10) | the race |
| Results | `ResultsScreen` (screen_misc.c) + `RenderResultsScreen`, `RenderPortraitStandings_D3D` (screen_results.c) | SONICR | the racers on the podium (`RenderCharacterOnPodium`, `Draw3DModelD3D`), balloons, the env-mapped trophy | Jump | 21 (once) | next race / ranking / menu |
| Emerald / character unlock | `ShowEmeraldUnlockScreen` (race_setup.c) | SONICR, `BIN/RESULT/EM00`, `EM01` | waving background | Jump | 19 / 20 (once) | results |
| Credits | `CreditsScreen` (+ `render_character_credits.c`) | GENERAL pages, the font | the racers (`RenderCharacterCredits`) | any button | 18 | title |
| Ending | the `BIN/END` images (12) | full images | — | — | 18 | credits |
| Pause (in the race) | `pause_menu.c` (resident, P08) | ICON00 | — | Up / Down, Start | (the race's) | race / retry / quit to mode select |

**Out of scope** (plan: no network, no keyboard): `NetworkScreen`, `NetworkScreenReentry` (the lobby, matchmaker, QR
code), the keyboard remap of the Controls page (`DrawControlsRemapLabels`, `DrawJoystickRemapProgress`), "Exit to
Windows" (Options, item 6: on the console it is the language item, WP6, `docs/ps1/ui-layout.md` "Languages"). The mode select's Multiplayer item leads to
the network screen; on the console it does what the oracle does without a network (back to mode select).

## Inputs

The menus read `g_inputBits` = the pad word >> 8 (`input.c` `ReadInput`), so the same button has a different bit on
different screens:

| Pad (`pad_bits.h`) | Mode select, character, course | Options, pause | All |
|---|---|---|---|
| Left `4000` / Right `8000` | move | values (Options), — | |
| Up `1000` / Down `2000` | — | move | |
| Jump `0400` | | | confirm |
| Accelerate `0100` | | | back |
| Start `0800` | | confirm (pause) | title, pause |

One bug found on the way: the VS screen's join poll read the keys only under `SONICR_SDL`, which the console does
not define, so it never saw the back button there (`menu_tour` failed at frame 3,328). The keys now come from
`platform_poll_events` on the console too (screen_course.c, `SONICR_PS1_CONSOLE`).

## Menu input logs

| Log | What | Frames |
|---|---|---|
| `menu_tour` (`menu_script.py tour`) | title → mode select → Options: Times, Load/Save, the Graphics, Sound, Controls and Game pages → back → Time Attack menu → back → VS → back → Grand Prix: character select (Right, Right, Left, Left) → course select → 500 frames of the race | 5,300 |
| `menu_roundtrip` (`menu_script.py roundtrip 10`) | ten times: Grand Prix on Resort Island with Sonic → 120 frames of accelerating → pause → Quit → mode select | 10,700 |
| `menu_results` (WP3; `race_course1`'s recorded drive with a `frames=4500` header) | the Grand Prix on Resort Island to the finish → the results with the podium and the trophy | 4,500 |
| `menu_credits` (WP5; `record_race.sh 5` with `RACER=2 lookahead=3 deadband=24`, the first drive that wins; `--unlock`) | the Grand Prix won on Radiant Emerald (Super Sonic) → results → Right, Right, Jump (Exit) → the ending slide, the 37 credit steps with the flying racers, THE END, the TT logo → the title | 13,600 |
| `menu_vs` (WP5) | title → VS; pads 1 and 2 join with Jump (Start does not join) → after the 12 s count the VS mode menu (`MultiPlayerModeSelect`) → Right (balloons) → back; then a short Grand Prix race (the oracle traces runs that reach a race) | 3,500 |
| `menu_ta` (WP5; `TA=1 record_race.sh 1`: `menu_script.py ta`, the autopilot on the Grand Prix racer 2's line) | Time Attack (normal) on Resort Island, three laps → its results (lap times, records, Retry / Exit) | 5,200 |

Both equal the oracle on the twin and on DuckStation: trace, sound log and, since P11, the **menu log** (`menu.log`:
one line whenever the screen, track, mode, weather, time of day, character or player count changes). gametest's
sink checks it like the sound log (`g_srMenuCk`, `g_srMenuLog`; `trace.py ck TRACE SOUND MENU`), and the twin suite
compares the file.

## The overlay boundary (`tools/ps1/ovlgraph.py`)

The front end's ten files (`screens`, `screen_*`, `logo_render`, `title_render`) are **129.1 KiB** on the console:
text 74.0, rodata 9.5, data 1.0, bss 44.5. Resident code refers to them in 25 places:

| Reference | From | In the overlay? |
|---|---|---|
| the 17 screens (`SegaLogoScreen` … `ResultsScreen`, the two network screens) | `main()` | yes, through a stub each |
| `LoadTitleTextureD3D`, `SetTitleTextureFile` | `InitTitleScreen` (game_loop.c) | yes: `InitTitleScreen` and `InitOptionStuff` move into the overlay too (menu-only) |
| `SetupD3DTexturesBegin`, `FinalizeD3DTextures` | the course loads (track_per_level.c) | no: they stay resident |
| `g_nextLoadFilename` | the loaders (track_geometry.c, track_per_level.c) | no |
| `WaitForFrameCap` | `main()` (the race), `ShowEmeraldUnlockScreen` | no |
| `InitUVLUT` | `LoadGameState` (init.c, boot) | no (or a stub: boot only) |
| `g_optSubPageState`, `g_optSubPageCounter` | `ScanInputForAction` (input.c) | no |

The front end calls 326 resident symbols, which is allowed.

**As linked (WP4).** `ovlgraph.py --ld` derives the overlay from this graph at every build: the screen files' text and
rodata, less every section resident code reaches. Front data and bss stay resident, and so do the strings they point
at. The overlay is 78.7 KiB, with 4.0 KiB kept resident. `InitTitleScreen` and `InitOptionStuff` live in
`game_loop.c`, which is resident, so they stay resident too. The 16 stubs are `--wrap`s in `source/ps1/ui/overlay.c`
(`main()` calls `SegaLogoScreen` … `ResultsScreen` as before). `ovlgraph.py --check` on the linked ELF runs after
every game-kind build. Memory, the reserve and round trips: `docs/ps1/memory-map.md` § P11.
