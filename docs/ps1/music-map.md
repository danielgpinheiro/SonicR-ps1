# The music map (P10)

Status: WP0 census 2026-11-20 (the source's calls and the oracle's sound logs); since WP3 the console's drive plays
these tracks as CD audio, in the game's order on all 15 logs (`tools/ps1/cdacheck.py`, `docs/ps1/p10-report.md`).

## The disc's audio tracks

The PC CD carries the data on track 1 and the soundtrack as Red Book tracks 2–21; the game asks for them by CD
track number (`PlayCD(n)`, `UpdateCDPlayback(n)`), and the decompilation reads `MUSIC/track<n>.son` (raw 44.1 kHz
16-bit stereo, the user's rip). The PS1 disc keeps the numbers: track 1 data, tracks 2–21 the `.son` files in order,
so `PlayCD(n)` = CD track n.

| Track | Length | Plays | Kind | Source of the call |
|---|---|---|---|---|
| 2 | 43.2 s | title screen and the attract loop's title | once | `TitleScreen` (screens.c) |
| 3 | 8.9 s | start-line intro, before GO | once | `UpdateGameLogic` (game_loop.c) |
| 4 | 12.1 s | race finish | once | `AdvanceGrandPrixTrack` (race_setup.c) |
| 5 | 57.1 s | the menus | loop | screen_menu, screen_course, screen_charsel, screen_timeattack, screen_multimode, screen_misc (options, load / save, network) |
| 6–10 | 307.4, 286.0, 272.5, 279.5, 297.1 s | the five courses (`g_cdTrackTable[g_trackId]` = 6, 7, 8, 9, 10), vocals on | loop | `SelectCDTrack` → `g_cdPlaybackTarget`, started by `UpdateGameLogic` / `DrawTimerAndStatus` at GO |
| 11 | 244.0 s | Radiant Emerald with a Super Sonic racer (`g_cdTrackEmerald`), vocals on | loop | `SelectCDTrack` |
| 12–17 | 243.0, 166.4, 210.9, 212.5, 204.1, 212.0 s | tracks 6–11 with vocals off (`SelectCDTrack`: set offset +6); replay demos take the other set | loop | `SelectCDTrack` |
| 18 | 240.0 s | credits | loop | `CreditsScreen`, `ShowCreditsSlide`, `RunCreditsStep` |
| 19, 20 | 5.9, 8.5 s | emerald / character unlock jingles | once | `ShowEmeraldUnlockScreen` (race_setup.c) |
| 21 | 5.1 s | results | once | `ResultsScreen` |

- **Once / loop.** Tracks 2, 3, 4, 19, 20, 21 play once (`music_sdl.c`: `loops = 0`); every other track loops.
- **The game's clock.** `GetLogicalCDTrack` advances a once-track by the duration table `s_trackDurationMs` (the
  original's Red Book lengths) and the clock; the stand-in mixer answers "still playing" from the clock and the
  `.son` sizes (`MUSIC.SZ` on the console). The console's CD audio follows those calls; it never feeds them back, so
  the game's logic is the oracle's.
- **Total.** 584.9 MB, 55.3 minutes of audio: with the data track it fits a 74-minute disc.

## Music in the logs (oracle, row = 30 Hz tick)

| Log | Events |
|---|---|
| basic_*, race_course1 (rain, snow) | 265 track 2; 432 stop, track 5; 752 stop; 805 track 3; 1017 stop, track 6; race end: stop, track 4; +256 rows: stop, track 21 |
| race_course2 | as above with track 7 at 1037 |
| race_course3 | track 8 at 1057 |
| race_course4 | track 9 at 1077 |
| race_course5 | track 11 at 1097 |
| attract | 265 track 2; then for each demo: stop, a course track (6, 7, 8, 9, 10), stop, track 2 again |

- **Radiant Emerald.** `race_course5` (Radiant Emerald, recorded with `--unlock`) plays track 11
  (`g_cdTrackEmerald`), not the table's 10: `SelectCDTrack`'s Super Sonic branch. The cause is not yet traced; it is
  the oracle's behaviour, so the console follows it either way. WP3 checks every event against the console's CD
  position.
- **Data reads while music plays.** The menus load pictures while track 5 plays, and the start line loads nothing
  while track 3 plays (the course is in RAM first, plan D11). The DC port's `PauseCD` / `ResumeCD` brackets mark
  every load that may collide with the music; the console uses the same sites (WP3).
