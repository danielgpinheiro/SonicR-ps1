# P10 report — audio: SPU effects, CD audio music, the replay commentary

Status: engineering done 2026-11-20 (WP0–WP4; port `e480bbf` … this report's commit). The listening was answered
2026-11-23 (plan D40): the CD music is fine; the effects sound muffled and are reworked in P12b WP4
(`PS1/docs/ports/sonic-r/execution/p12b-play-test-fixes.md`). The reserve of courses 4–5 is P11's 7.2 % (D37).
Scope: brief `PS1/docs/ports/sonic-r/execution/p10-audio.md`, plan `PS1/docs/ports/sonic-r/77-sonic-r-ps1-port-plan.md`
(D11, D12, D31, D35, D36), the P10 plan of 2026-11-20. Tables: `docs/ps1/sfx-banks.md` (effects, SPU RAM),
`docs/ps1/music-map.md` (tracks).

The console is no longer silent:
- every effect the game starts plays on the SPU, from one resident bank, at the time the game starts it;
- the soundtrack plays as CD audio from the disc, following the game's own music logic;
- the replay commentary the decompilation drops is heard again (D35).

The game's logic is untouched by any of it. All 15 logs equal the oracle (trace and sound log) on DuckStation and the
twin, with the sound running.

## Exit gate

| Check | Result |
|---|---|
| Logic unchanged | met: 15 logs (P09's 14 + `replay_course1`) = oracle on DuckStation SCPH-101 and the host twin; PCSX-Redux on race_course1; the oracle's 30 trace and sound files byte-identical to P09's after every rebuild |
| SPU RAM | met: bank 0x01000–0x71C40 (451.1 KiB), largest replay clip 45.6 KiB after it, 11.3 KiB spare; the bank read back from SPU RAM = srconv's CRC (`e1d479f7`) |
| Voices | met: at most 6 busy at once over every log, no voice taken, no play dropped, no loop taken |
| Effects right | met: key-ons per slot = the sound log's on every log; the capture against the expected track: 0.94 at +9 ms (race_course1, no music), 0.91 at +9 ms with the music (`sndcheck.py`); the replay clip 0.72 at +19 ms. Listening: **the user's** |
| Music | met: on all 15 logs the drive plays the game's tracks in order, and no read cuts music the game still wants (`cdacheck.py`), on DuckStation and PCSX-Redux; the 10 s test tracks loop at their end (5 to 44 loops a log) |
| Retail BIOS | met: the `game` disc (full soundtrack, 683.8 MB) runs the attract demos on SCPH-101; its capture holds the title music (match 0.99 at 61 s) and the demos' course tracks (track 6 0.98 at 120 s, 7 0.93 at 233 s, 9 0.83 at 371 s); the frame verdict is D32 / D33's late frame, as in P09 |
| Memory | **at the line**: the release image +11.0 KiB over P09; courses 4–5 6.96 % as D31 counts it (P08's projection, with 16 KiB of audio buffers, was 6.7 %); courses 1–3 9.1 %. The user's answer |
| Release | met: `make dist` (no test symbols) `3fadab53…`; `make test` PASS |

## How it works

**Effects** (`source/ps1/audio/sound.cpp`, `spu.cpp`; WP1 `tools/ps1/srconv/sound.py`):
- `srconv sound` encodes the 39 race-time WAVs with psxavenc into `SFX.BNK`: loops with a looping encode, the six
  longest effects at 11.025 kHz (proposed, `sfx-banks.md`), the rest at their own rate. The six replay clips go
  into `RPL1–6.BNK` at 11.025 kHz.
- The bank is uploaded once, from the game's own InitDirectSound (its `Mix_AllocateChannels` call), streamed from
  the CD through a heap buffer that shrinks when the heap is short.
- The game's 64 DirectSound slots play on SPU voices 0–22; voice 23 is the commentary's.
  - A slot played again re-keys its own voice. Otherwise it takes a free voice (no owner, or a one-shot whose
    envelope ended), or else the oldest one-shot. A loop is never taken.
- Pitch, volume and pan are the PC port's values as they reach its mixer (`Mix_Volume` 0..128, a pitched voice's
  gain 0..256 and its rate against 22,050 Hz), linear like the SPU's.
- Key offs wait for the frame: the game halts a slot and plays it again at once.
- Hooks, all under `SONICR_PS1_CONSOLE`:
  - the mixer stand-in (`oracle/sdl_fake.c`);
  - `sound/sfx_sdl.c`: a pitched voice's start, pitch and gain, which only the PC's audio thread reads;
  - `sound/replay_voice.c`: load, play and stop the whole clip.

**Music** (`source/ps1/audio/cdda.cpp`; disc `tools/ps1/cdda_toc.py`, `mkdisc.sh`):
- The disc carries tracks 2–21 after the data track: the install's `.son` files linked as raw PCM (`MUSIC=full`,
  the game kind), or their first 10 s (`MUSIC=short`, the test discs).
- `CDDA.TOC` gives each track's exact start and length. mkdisc writes it from the cue sheet in a second mastering
  pass; the data track keeps its size and layout, and mkdisc checks that.
- The music's logic stays the stand-in's (its clock answers "playing"); the drive only follows it:
  - `Mix_PlayMusic` plays track N;
  - `Mix_HaltMusic` stops it;
  - a looping track starts again when the drive's AutoPause ends the play;
  - `Mix_VolumeMusic` is the SPU's CD input volume.
- A data read stops the music first and remembers where it was: the play's start sector plus the vertical blanks
  since, at 75 sectors a second.
  - The music comes back there 4 frames after the last read, or at the end of a load hold.
  - A position past the end means the track ended meanwhile: a loop starts again, a once-only track stays finished
    (the DC port's semantics).
- Load holds:
  - the DC port's `PauseCD` / `ResumeCD` brackets (30 sites in shared code, now compiled for the console too);
  - the console's own racer-pack load (`game/racers.c`), which comes after them.

## Choices on the way (plan D36)

1. **The music resumes where it stopped, not at the logical clock's position.** This is the DC port's behaviour.
   The game's logic never reads the physical position. The logical clock runs at the console's pace and through
   loads, so following it would skip music after every load.
2. **Audio speed while waiting.** After 8 idle frames outside a hold, the drive is set to normal speed (Setmode
   0x02). A play then needs only its seek: from double speed, the speed change took about 45 of the 67 vertical
   blanks the start-line intro needed after the course load. With the change, the intro starts in 24 vertical blanks.
   It costs no load time: the next read sets double speed anyway (READY at the same vertical blank with and without
   arming).
3. **An exact TOC on the disc.** psyqo's TOC (GetTD) has whole seconds only: up to 1 s late for the countdown's
   intro.
4. **Two CD commands of the console's own.** At this nugget pin, psyqo's `unmute` waits for an INT2 that Demute
   never sends (psx-spx: INT3 only) and aborts. A `CDRomDevice::Action` subclass ends Demute and Setmode on their
   INT3 (`sound.cpp`, `cdda.cpp`). nugget stays plain upstream.
5. **The test kind's room.** The audio's test counters and its key-on ring pushed courses 4–5 out of the test
   kind's heap. On the console only, the oracle layer's run-file paths are now 128 bytes and its trace header buffer
   is borrowed from the heap, which gives 17 KiB back. A value longer than 128 bytes stops the run.

## Measured

**Start of a play** (vertical blanks from the play command to the drive playing):

| Emulator | After data reads | Loop restart | After another track |
|---|---:|---:|---:|
| DuckStation SCPH-101 | 48–69 (intro after the course load: 24) | 6–9 | 20 |
| PCSX-Redux | 3–5 | 0–5 | 4 |

DuckStation models the seek and the speed change; PCSX-Redux hardly does. Real hardware should be close to
DuckStation.

**Load time.** CD audio and data share one drive. From boot to the race's READY (race_course1, DuckStation), the
console takes 182 vertical blanks (3.0 s) longer with music than without (`MUSIC=none`): each load after music pays
the stop, the change back to double speed and the seek. Inherent to CD-DA (D12). XA was not needed: no stop.

**Effects at once**: 6 at most (every log). **SPU RAM**: `sfx-banks.md`.

## Work packages

### WP0 — census and maps (`e480bbf`)
`tools/ps1/sndcensus.py`: the slot table, clip sizes, effects at once, music events → `docs/ps1/sfx-banks.md`,
`docs/ps1/music-map.md`.

### WP1 — converter (`290d8be`, `dc5dc86`)
`srconv sound` (`--twice`: deterministic; `--preview-dir`: the listening set), `gen/srsound.h`. The listening set
(13 WAVs) went to the user; the 11.025 kHz list is one table (`RATES`).

### WP2 — SPU effects (`53f618e`, `90512a8`)
The driver (RSDKv4-ps1's, with a playing voice's pitch), the slots and voices, the hooks, `SND/` on the discs,
`tools/ps1/sndcheck.py`. `replay_course1`, a 15th input log: race_course1's race, then Replay on the results screen,
then the replay's first 20 s.

### WP3 — CD audio music (`05483dc`)
The tracks, `CDDA.TOC`, `audio/cdda.cpp`, the brackets, `tools/ps1/cdacheck.py`, `tools/ps1/isofiles.py`.

### WP4 — game disc, report, docs (this commit)
The SCPH-101 run with capture, memory, release, this report, `harness.md`, AGENTS.md, the workspace docs.

## Memory

| Image | Heap start | Heap room at 2 MiB |
|---|---|---|
| game kind, P09 | `0x801b106c` | 315.9 KiB |
| game kind, P10 | `0x801b3c90` | 304.9 KiB |

- P10 adds 11.0 KiB to the image: the audio code (about 7 KiB: slots, voices, CD audio state machine, SPU driver),
  psyqo's CD audio action, the slot table and the hooks. The bank upload and the clip loads borrow up to 16 KiB of
  heap for the call only; with less free, the piece shrinks to 2 KiB.
- As D31 counts it (P09's figures, the front end an overlay): courses 1–3 9.1 %, courses 4–5 **6.96 %**. P08 had
  expected 6.7 % once the audio buffers were real; the ghost cap (up to −48 KiB) is the lever D31 left to the user.
- Test kind: courses 4–5 peak 255.1 KiB of 256.4 KiB.
- Stacks: game 3,328 B free, main at least 3,440 B.

## For the user

- The listening set of WP1 (the six effects at 11.025 kHz beside their 22.05 kHz originals) is in the session's
  scratchpad.
- Captures (scratchpad only, deleted after listening):
  - `game_attract.wav`: the game disc through SCPH-101, attract demos, music and effects;
  - `cap_rp.wav`: replay_course1, the race and the replay's commentary (test tracks of 10 s).
- The reserve: accept 6.96 % for courses 4–5 now, or take a lever (the ghost cap, D31).

## Open for later phases

- 30 fps (P16, D33): the audio's CPU cost per frame is the key-on path and one SPU / CD service call.
- Load time with music: about 3 s over boot to race. Reading the menus' small files at normal speed (no speed
  change) is a candidate for P16.
- Saves (P14) will read and write the memory card, not the drive: no interaction with the music.
