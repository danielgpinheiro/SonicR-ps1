# The effects in SPU RAM (P10)

Status: WP0 census 2026-11-20; the bank is on the console since WP2 (`docs/ps1/p10-report.md`); the rate list was
proposed for the user's listening (WP1); the answer (2026-11-23, plan D40): the effects sound muffled, so this list
and the bank are reworked in P12b WP4.
Made by `tools/ps1/sndcensus.py` (slot table of `sound/sfx_sdl.c`, the WAV headers, the source's calls, the oracle's
sound logs in `build/twin/ref/<hash>/*.sound`).

## What the game asks for

- **Model.** DirectSound's: 64 slots, one sample each, loaded at `InitDirectSound` (42 slots, 39 files). Playing a
  slot again restarts it. One-shots carry a volume (`Mix_Volume` 0..128 from the PC port's curve); the four aggregate
  sounds of `UpdateRaceSFX` loop with a pitch from `PlaySoundWithParams` (Hz = p · 99900 / 255 + 100) and a volume
  from the distance. Slot 0x0D (double jump) is a one-shot pitched to 22050 + 5512 Hz.
- **No pan.** The original's pan call (`FUN_00496a44`) is a `ret`; the PC port centres its voices too. The SPU plays
  every effect centred.
- **At once.** The logs never have more than 6 effects sounding together (attract; races 4–5), so 24 voices need no
  stealing in practice; the rule still exists (one-shots oldest first, never a loop).
- **Context.** Nearly every slot can sound in a race: the menu sounds (0x00–0x02) are the pause menu's too, the
  balloon / token / door / record sounds are race events. A per-screen bank would save almost nothing: **one resident
  bank**, loaded at boot.
- **Replay commentary** (plan D35): `REPLAY1–6.WAV`, one clip per replay, loaded with the replay's course; the console
  plays the whole clip on the side of the game's own `ReplayVoice_*` calls (the decompilation's pre-split pieces are
  not in the install, so the game's slots 0x38–0x3A stay empty exactly as on the oracle).

| Slot | File | Rate | Played by | Kind | Plays in the logs | ADPCM at source | at 11.025 kHz |
|---|---|---|---|---|---|---|---|
| 0x00 | PAUSE.WAV | 22050 | screen_charsel.c, screen_course.c, screen_menu.c, screen_misc.c, screen_multimode.c, screen_timeattack.c | one-shot | 1 | 15.6 | 7.8 |
| 0x01 | CHOOSE.WAV | 22050 | frame_logic.c, hud_full.c, pause_menu.c, screen_charsel.c, screen_course.c, screen_menu.c, screen_misc.c, screen_multimode.c, screen_timeattack.c | one-shot | 19 | 6.8 | 3.4 |
| 0x02 | SELECT.WAV | 22050 | pause_menu.c, screen_charsel.c, screen_course.c, screen_menu.c, screen_misc.c, screen_multimode.c, screen_timeattack.c, screens.c | one-shot | 53 | 10.2 | 5.1 |
| 0x03 | RUNLEFT.WAV | 22050 | a table or variable (doc) | one-shot | 2201 | 3.7 | 1.8 |
| 0x04 | RUNRIGHT.WAV | 22050 | a table or variable (doc) | one-shot | 2034 | 3.8 | 1.9 |
| 0x05 | AMY.WAV | 44100 | sound.c | loop: Amy's car (engine A) | 0 | 5.2 | 1.3 |
| 0x06 | JET.WAV | 22050 | sound.c | loop: engines (Eggman, Metal Sonic, Metal Knuckles, Egg Robo) | 1 | 8.2 | 4.1 |
| 0x07 | JUMP.WAV | 22050 | player_camera.c | one-shot | 39 | 6.3 | 3.2 |
| 0x08 | SPIN.WAV | 22050 | player_camera.c | one-shot | 21 | 26.6 | 13.3 |
| 0x09 | SPINGO.WAV | 22050 | player_camera.c, race.c | one-shot | 2 | 10.2 | 5.1 |
| 0x0A | SPINREV.WAV | 22050 | player_camera.c | one-shot | 0 | 25.3 | 12.7 |
| 0x0B | TAILS.WAV | 22050 | sfx_sdl.c, sound.c | loop: Tails' rotor | 28 | 61.7 | 30.9 |
| 0x0D | JUMP.WAV (shared) | 22050 | player_camera.c | double jump, pitched one-shot (22050 + 5512 Hz) | 5 | 6.3 | 3.2 |
| 0x0E | FIRE.WAV | 22050 | camera_per_track.c, screen_misc.c, vehicle_physics.c | one-shot | 3 | 11.7 | 5.9 |
| 0x0F | EXPLODE.WAV | 22050 | race_update.c | one-shot | 1 | 16.9 | 8.5 |
| 0x10 | AMYSKID.WAV | 22050 | race_update.c | one-shot | 692 | 9.9 | 5.0 |
| 0x11 | AMYWATER.WAV | 22050 | sound.c | loop: Amy's car hovering (engine B) | 0 | 4.1 | 2.1 |
| 0x12 | WATERRUN.WAV | 22050 | a table or variable (doc) | one-shot | 11 | 4.4 | 2.2 |
| 0x13 | WATERRUN.WAV (shared) | 22050 | a table or variable (doc) | one-shot | 10 | 4.4 | 2.2 |
| 0x14 | BUBBLE.WAV | 22050 | race_update.c | one-shot | 70 | 5.7 | 2.8 |
| 0x15 | SPLASH.WAV | 22050 | physics_small.c | one-shot | 83 | 21.5 | 10.7 |
| 0x16 | POP.WAV | 22050 | camera_per_track.c, track_anim.c | one-shot | 0 | 5.3 | 2.7 |
| 0x18 | HITCHAR.WAV | 22050 | camera_per_track.c, physics_main.c | one-shot | 45 | 4.3 | 2.2 |
| 0x1A | BONUS.WAV | 22050 | camera_per_track.c, screen_misc.c | one-shot | 27 | 14.7 | 7.4 |
| 0x1B | GETTOKEN.WAV | 22050 | camera_per_track.c, race.c | one-shot | 22 | 21.5 | 10.7 |
| 0x1C | GETCHAOS.WAV | 22050 | camera_per_track.c | one-shot | 0 | 29.8 | 14.9 |
| 0x1D | RING1.WAV | 22050 | race_update.c | one-shot | 741 | 7.8 | 3.9 |
| 0x1E | RING1.WAV (shared) | 22050 | a table or variable (doc) | one-shot | 0 | 7.8 | 3.9 |
| 0x1F | WARP.WAV | 22050 | camera_per_track.c | one-shot | 12 | 21.8 | 10.9 |
| 0x20 | SKID1.WAV | 22050 | race_update.c | one-shot | 1741 | 7.2 | 3.6 |
| 0x21 | DOOR.WAV | 22050 | camera_per_track.c | one-shot | 6 | 18.4 | 9.2 |
| 0x22 | RECORD.WAV | 22050 | physics_small.c | one-shot | 18 | 21.1 | 10.6 |
| 0x23 | GOTALL.WAV | 22050 | camera_per_track.c | one-shot | 0 | 25.6 | 12.8 |
| 0x24 | BONUS.WAV (shared) | 22050 | camera_per_track.c | one-shot | 0 | 14.7 | 7.4 |
| 0x27 | TAG.WAV | 22050 | physics_main.c | one-shot | 0 | 18.7 | 9.4 |
| 0x2D | THUNDER.WAV | 22050 8-bit | race_timing.c | one-shot | 67 | 37.6 | 18.8 |
| 0x32 | SPRING.WAV | 22050 | player_camera.c | one-shot | 9 | 16.0 | 8.0 |
| 0x33 | BUMPER1.WAV | 22050 | player_camera.c, player_movement.c | one-shot | 0 | 7.4 | 3.7 |
| 0x34 | BUMPER2.WAV | 22050 | player_camera.c, player_movement.c | one-shot | 0 | 8.7 | 4.4 |
| 0x35 | READY.WAV | 22050 | frame_logic.c, hud_full.c | one-shot | 13 | 9.0 | 4.5 |
| 0x36 | SET.WAV | 22050 | frame_logic.c, hud_full.c | one-shot | 13 | 8.5 | 4.3 |
| 0x37 | GO.WAV | 22050 | frame_logic.c, hud_full.c | one-shot | 13 | 11.6 | 5.8 |


| Clip | Samples | ADPCM at 22.05 kHz | at 11.025 kHz |
|---|---|---|---|
| REPLAY1.WAV | 125743 | 70.2 | 35.1 |
| REPLAY2.WAV | 74560 | 41.6 | 20.8 |
| REPLAY3.WAV | 112256 | 62.7 | 31.3 |
| REPLAY4.WAV | 163200 | 91.1 | 45.5 |
| REPLAY5.WAV | 85359 | 47.6 | 23.8 |
| REPLAY6.WAV | 83729 | 46.7 | 23.4 |

| Log | Effects started | Peak at once (row) |
|---|---|---|
| attract | 1962 | 6 (11119) |
| basic_accel | 60 | 3 (995) |
| basic_accel_left | 52 | 3 (995) |
| basic_accel_right | 106 | 3 (995) |
| basic_idle | 7 | 1 (400) |
| basic_jump | 49 | 3 (990) |
| basic_pause | 63 | 3 (995) |
| race_course1 | 834 | 5 (1557) |
| race_course1_rain | 987 | 5 (1088) |
| race_course1_snow | 922 | 4 (1420) |
| race_course2 | 1128 | 5 (1961) |
| race_course3 | 978 | 5 (1444) |
| race_course4 | 483 | 3 (1040) |
| race_course5 | 370 | 4 (1069) |

## SPU RAM

| Area | Bytes |
|---|---|
| Capture buffers (CD L/R, voices 1 and 3), the SPU writes them | 0x00000–0x00FFF |
| Effects bank | from 0x01000 |
| Replay clip (one) | after the bank |
| Silent block for parked voices | 0x7FFE0–0x7FFEF |
| Usable for samples | 0x01000–0x7FFE0 = 520,160 B = 508.0 KiB |

- All effects at their source rates: **553.2 KiB**, over by 45 KiB before the commentary.
- With the largest clip at 11.025 kHz (REPLAY4, 45.5 KiB) and a 4 KiB margin, the effects get 458.5 KiB: about
  95 KiB must go.

## Rate list (P10; reworked in P12b WP4, plan D40)

The six longest effects at 11.025 kHz, every other one at its source rate:

| Slot | File | What it is | 22.05 kHz | 11.025 kHz | Saved |
|---|---|---|---|---|---|
| 0x0B | TAILS.WAV | Tails' rotor (loop, low hum) | 61.7 | 30.9 | 30.8 |
| 0x2D | THUNDER.WAV | thunder (8-bit source) | 37.6 | 18.8 | 18.8 |
| 0x1C | GETCHAOS.WAV | Chaos Emerald collected | 29.8 | 14.9 | 14.9 |
| 0x08 | SPIN.WAV | spin dash charge | 26.6 | 13.3 | 13.3 |
| 0x23 | GOTALL.WAV | all tokens / balloons fanfare | 25.6 | 12.8 | 12.8 |
| 0x0A | SPINREV.WAV | spin dash rev | 25.3 | 12.7 | 12.7 |
| | | | | | **103.3** |

- Effects 449.9 KiB + clip 45.5 KiB = 495.4 KiB of 508.0: **12.6 KiB spare**.
- AMY.WAV is 44.1 kHz at source; it stays as it is (5.2 KiB).
- The commentary clips at 11.025 kHz (speech).
- The SPU's pitch for a stored rate r: register = Hz × (r / source rate) × 4096 / 44100, so the game's
  frequencies keep their meaning at any stored rate.
