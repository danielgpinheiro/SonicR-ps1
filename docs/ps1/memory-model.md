# Memory model (P06 WP3)

Status: measured 2026-11-16 on the host twin and the shared code compiled for MIPS. Scope: the game's static
arrays and stores as the PlayStation build compiles them (`SONICR_PS1`), their capacities, the pools' peaks, and
the main-RAM budget of a race against plan 77 §6.

The numbers come from three tools:

- `tools/ps1/check_link.sh --twin --keep`: the twin's file set (`make -s -C source/sdl PS1SIM=1 twin-files`, 61
  files) compiled for the R3000 with `-DSONICR_PS1` into `build/sizecheck_twin`. It reports sizes only; nothing is
  linked. The three SDL sound back ends (`sfx_sdl`, `music_sdl`, `music_rwops`) do not compile for MIPS: P10
  replaces them.
- `python3 -I tools/ps1/twin/meminv.py [--md|--small]`: every data object of those files with its MIPS size, the
  functions that reference it (relocations of `.text.<function>`; a pointer in data stands for its own readers) and
  a class:
  - **logic**: read by game logic;
  - **loader**: read only by model, track, texture or save loaders;
  - **draw**: read only by drawing;
  - **front**: read only by the front end;
  - **sound**: read only by the sound files;
  - **none**: no reader.
- `tools/ps1/twin/peaks.sh`: the twin suite with `SR_TWIN_PEAKS=1`. At exit the twin prints, per store, the extent
  written (the offset past the last non-zero byte, since BSS starts zeroed) and the running counters. The script
  keeps each store's maximum over the 11 input logs.

## Rules

- Each store's capacity is a named constant in `source/sdl/src/sonicr_types.h` (`SR_*`). It is used both where
  the store is defined and where it is cleared.
- Every loader that fills a store checks its capacity first with `SR_POOL_CHECK`:
  - the PS1 builds stop before the store would overflow (the twin exits with 3 and names the pool; the console
    will stop through `sr::stop` when it links the shared code);
  - the desktop build keeps upstream's unchecked loops.
- A capacity is the measured peak plus about 10 %, or the game's own limit where the game has one (ring
  sub-entries: 1,024).
- `make -C source/sdl PS1SIM=1 SAN=1` builds the twin with the address and undefined-behaviour sanitizers
  (`build/twin-san`). `TWIN_BIN=build/twin-san/sonicr_twin tools/ps1/twin_suite.sh` passes 11/11, so no store is
  read or written past its new end on any log.
- Every change was checked by the twin suite (11/11, exact). The oracle traces are byte-identical before and after
  (the reference cache was regenerated from a rebuilt oracle and compared).

## Small arrays (under 64 KiB each): 414 → 198.5 KiB

The G1 exit condition is at most 200 KiB. P02 measured 391 KiB over all files; the twin's file set measured
414 KiB before the cuts.

| Cut | KiB | How |
|---|---:|---|
| `g_splineWaypointStorage` | 48.0 | Placeholder that `g_splineWaypoints` points at until a course is loaded; the waypoints live in the pack. Peak 0 → `SR_SPLINE_STORAGE_WORDS` 3 |
| `s_grdStorage` | 43.8 | Racer `.GRD` read staging: now staged in the last quarter of the model's own slice of `g_charLightingTable` (the forward widening never overtakes the bytes it still has to read) |
| `g_animRegTable` | 40.0 | Track-face texture-animation records: none without `SR_TRACK_FACES` (D26; the console renderer animates from the pack, P09). Peak 0 → `SR_ANIM_REG_ENTRIES` 1 |
| `g_rgb555Remap`, `g_paletteRGB` | 33.0 | Desktop 8-bit display palette; the 8-bit branch of `GenerateSkyGradientTpage` is compiled out |
| `g_randomRingBuffer` | 29.8 | `InitRandomTables` fills 0x800 + 0x100 bytes, and the ring of 513 shorts reads the first 1,026 of them. Peak 2,304 B → `SR_RANDOM_TABLE_SHORTS` 0x480 |
| `g_lightingDepthTable` | 11.8 | Read only by `render_helpers.c` (the desktop renderer) |
| `s_balloonModelVtx` | 3.3 | Read only by the desktop renderer; the console draws the balloon from its pack (P09) |
| `g_lightingRamp8bit`, `g_animOffsetTableX/Y`, `g_fogPerspTable`, `g_itemBoxArray` | 5.2 | No reader in the console's file set |

What is left: **198.5 KiB** of the original small arrays.
- `g_ringSpawnStorage` (16 KiB at its new size, down from 64 KiB) now counts as small, which brings the total to
  214.5 KiB.
- Of that, the front end holds 77.3 KiB: `g_configSlotStorage` 34.7, title `s_vtxWork` 16, credits glyphs 12.5,
  network and results buffers. These go to the P07/P11 overlay.
- What is resident in a race is **137.2 KiB**.

## Large stores: 6.3 → 3.1 MiB on MIPS

| Store | Before | Now | Peak over the logs | In a race | Owner of the rest |
|---|---:|---:|---|---|---|
| `s_parallaxSrc32`, `s_parallaxSrcStorage` (sky source, 32-bit copy) | 1,248 KiB | 0 | — | — | Sky pack (P04) to VRAM, rain rainbow included (P09). `S3D_LoadAndScaleParallax` keeps only the texture-page bookkeeping |
| `g_ghostSpriteData` | 64 KiB | 0 | no reader | — | — |
| `g_vertexArrayStorage` (64 B a vertex) | 2,048 KiB | 768 KiB (12,288) | 11,203 (title scene) | 3,349: the ten racers | Racer packs (P08, D24); front-end scenes (P11) |
| `g_polygonStorage` (48 B a face) | 768 KiB | 336 KiB (7,168) | 6,628 (title scene) | 0: the track faces are in the pack | Front-end scenes (P11) |
| `g_objectStructStorage` (68 B) | 272 KiB | 76.5 KiB (1,152) | 1,016 (title scene) | 390 / 692 / 660 / 635 / 811 by course | — |
| `g_ringSpawnStorage` (16 B) | 64 KiB | 16 KiB (1,024) | 435 | ≤ 435 | The game's own write limit is 1,024 |
| `g_charFaceStorage` (48 B) | 96 KiB | 96 KiB (2,048) | 1,917 | 1,917 | Racer packs (P08) |
| `g_charLightingTable` | 1,258 KiB | 1,258 KiB | 99.9 % | All ten racers, 13-bit ints | Racer packs at 15 bits for the five racing (P08, D19, D24) |
| `g_animFrameData` | 384 KiB | 384 KiB | 97.5 % | All ten racers | Racer packs (P08) |
| `s_posDataBuf` | 128 KiB | 128 KiB | front end only | — | `LoadTrack3File` for the title / options scenes (P11) |
| `g_taGhostSource` | 64 KiB | 24 KiB since P12b (D43: `SR_GHOST_SHORTS` 12,288) | 5,210 of 32,768 shorts | Recording in every race (`UpdatePerPlayerInput`) | The game's own size (0x8000 / viewports a player) |

Other measured pools:
- `g_limbMetaTable`: 115 of 128 limbs.
- `g_polyTypeTable`: 1,911 of 4,096.
- `g_collectEffectBuf`: 64 of 64, the game's fixed ring.
- `g_gateHistoryBuf`: 1,952 of 2,048 bytes a player.

`g_taGhostBuffer` (the time-attack ghost, 11 KiB) is not exercised by the logs: none is a time-attack run.

## Main RAM in a race against plan 77 §6

The race on the console once P08 (racer packs) and P11 (front-end overlay) are done. Measured where it says so;
the rest is the plan's figure.

| Main RAM | KiB | Basis |
|---|---:|---|
| BIOS area | 64 | fixed |
| Shared game code, twin file set: `.text` 234.5 + `.rodata` 114.4 + `.data` 33.9, + `source/ps1/sr_imath.c` 12.5 (WP4: 8.2 of it the tangent table) | 395 | MEASURED after WP4 (`check_link.sh --twin`; WP3 measured 390; the plan counted 495 − 96 = 399) |
| − front end (overlay, P07/P11) | −82 | MEASURED (`screen_*`, `title*`, `logo*`, `credits*`) |
| + PS1 renderer, platform, psyqo | 80 | plan, INFERRED |
| Small arrays resident in a race | 137 | MEASURED (plan 200) |
| Course arena (largest pack, CRS3 557,056 B) | 544 | MEASURED |
| Ground key mask (`KEYM`, the course's texture pack) | 15 | MEASURED, new (WP2) |
| Five racers: models and animations 218, lighting at 15 bits 102 | 320 | plan (P08, D24) |
| Object structs, `SR_OBJECT_ENTRIES` | 77 | MEASURED, new: not in the plan's table |
| Ghost recording `g_taGhostSource` | 64 | MEASURED, new: not in the plan's table |
| Primitive buffers ×2, ordering tables | 250 | plan (P05 worst tick) |
| Stack, CD and SPU transfer buffers | 48 | P03 |
| **Total** | **1,912** | **reserve 136 KiB = 6.6 %** |

Plan §6 had 1,823 KiB and a reserve of 225 KiB (11.0 %). The changes:
- −63 KiB small arrays;
- −4 KiB code;
- +15 KiB key mask;
- +141 KiB for two stores the plan's table did not list: the object structs and the ghost recording, both read by
  the logic in every race.

The reserve is **under the 10 % rule** by 69 KiB. These levers are measured and kept for P07, when the console
links this code:

| Lever | KiB | Cost |
|---|---:|---|
| Object structs sized for the race (811 on Emerald + 10 % = 896) once the title scene is an overlay (P11) | −17 | None in a race |
| Racers: only the five racing models resident (D24, P08 brings it in the racer packs; counted already in the 320) | — | — |
| Front-end overlay also takes `s_posDataBuf`, the scene stores and the front end's 77 KiB of small arrays | — | Counted already |
| Ghost recording at the race's real length: 5,210 shorts on the longest log against 32,768 | up to −48 | Changes the game's limit on very long races: a user choice |
| Primitive buffers sized at the 60 % draw distance's measured worst instead of + 25 % | about −40 | Less margin for P09 effects |

Nothing here stops P06: the brief's hard exit is the small arrays (≤ 200 KiB, met), and the race budget is set in
P07 with the console's own measurement.

## Per course

| Course | Pack | Arena slack | Objects | Rings | KEYM |
|---|---:|---:|---:|---:|---:|
| 1 Resort Island | 499,712 | 57,344 | 390 | measured ≤ 435 | 15,360 |
| 2 Radical City | 555,008 | 2,048 | 692 | | 15,360 |
| 3 Regal Ruin | 557,056 | 0 | 660 | | 15,360 |
| 4 Reactive Factory | 544,768 | 12,288 | 635 | | 15,360 |
| 5 Radiant Emerald | 409,600 | 147,456 | 811 | | — (no tile map) |

P12c (plan D44, ring doors): the packs are now CRS1 501,760, CRS2 557,056, CRS3 559,104, CRS4 546,816, CRS5
409,600, and the arena grew to 546 KiB (559,104 B, Regal Ruin exactly; `ports/SonicR-ps1/docs/ps1/p12c-report.md`).
The table above is P06's.

Arena = `SR_ARENA_COURSE_BYTES` (`source/ps1/memplan.h`; 557,056 at P06): the twin reads each pack into a buffer of exactly
that size, so an oversize pack fails in the twin as it would on the console.

## Inventory (MIPS, `meminv.py --md`)

### Large writable arrays (64 KiB or more each)

| Bytes | Array | File | Class | Read by |
|---:|---|---|---|---|
| 1,288,000 | `g_charLightingTable` | globals_extra.c | loader | LoadCharacterModels, LoadLightingTable, TintCharacterGouraudTables, UpdateVertexLighting |
| 786,432 | `g_vertexArrayStorage` | globals_extra.c | logic | LoadGameState |
| 393,216 | `g_animFrameData` | model_load.c | loader | GetAnimFrameDataBase, LoadAnimationData |
| 344,064 | `g_polygonStorage` | globals_extra.c | logic | LoadGameState |
| 131,072 | `s_posDataBuf.4` | track_geometry.c | loader | LoadTrack3 |
| 98,304 | `g_charFaceStorage` | globals_extra.c | logic | AnimateVehicleGlow, LoadCharacterModels, LoadModelData, RemapCharacterTpages (+2) |
| 78,336 | `g_objectStructStorage` | globals_extra.c | logic | LoadGameState, SetupSpecialRace |
| 65,536 | `g_taGhostSource` | globals_extra.c | logic | LoadReplayLog, SaveReplayLog, UpdatePerPlayerInput, startup.main |

(The stores reached through a pointer, such as `g_vertexArrayBase` and `g_objectStructArray`, list as readers only
the function that sets the pointer.)

### Small writable arrays of 1 KiB or more

| Bytes | Array | File | Class | Read by |
|---:|---|---|---|---|
| 35,520 | `g_configSlotStorage` | screen_misc.c | front | LoadSaveScreen, SaveConfigSlot |
| 20,480 | `g_sinTable` | globals.c | logic | AISteeringAndDrag, AdvanceGrandPrixTrack, AnimateBalloons, AnimateTrackObjects_City (+33) |
| 18,200 | `s_playerData` | globals.c | logic | AdjustRubberBandAI, AdvanceGrandPrixTrack, AdvancePlayerAnimation, AdvanceTrackSegment (+53) |
| 16,384 | `g_ringSpawnStorage` | globals_extra.c | logic | LoadGameState |
| 16,384 | `s_vtxWork.0` | title_render.c | front | RenderEnvMappedModel3D |
| 11,264 | `g_taGhostBuffer` | globals_extra.c | logic | LoadGhostData, SaveGhostData, UpdatePerPlayerInput, startup.main |
| 10,240 | `g_gateHistoryBuf` | globals_extra.c | logic | ProcessTrackTriggerResponse |
| 8,192 | `s_glyphBuf` | screen_misc.c | front | CreditsScreen |
| 7,168 | `g_precipParticles` | race_timing.c | logic | DrawSnowParticles, InitRainParticleSystem, InitSnowParticleSystem, UpdateWeatherEffects |
| 4,608 | `g_creditsFontGlyphs` | globals_extra.c | front | CreditsScreen |
| 4,352 | `g_particleArray` | weather.c | loader | DrawOtherParticles, InitOtherParticles, InitParticleDisplayParams, InitWeatherProps_Emerald (+6) |
| 4,096 | `g_polyTypeTable` | globals_extra.c | loader | LoadCharacterModels, LoadModelData, RemapCharacterTpages |
| 3,840 | `g_collectEffectBuf` | globals_extra.c | logic | ClearRaceStateArrays, SpawnOneParticle, SpawnPlayerParticleEffects, SpawnTAParticles (+4) |
| 3,072 | `g_limbMetaTable` | globals_extra.c | loader | LoadModelData |
| 2,600 | `g_resultsPlayerData` | globals_extra.c | front | CopyResultsToDst, NetworkScreen, NetworkScreenReentry, PrependToResultsBuffer (+2) |
| 2,304 | `g_randomRingBuffer` | globals_extra.c | logic | AdvanceTrackSegment, CheckRaceCompletion, InitRandomTables, InitTrackCommon (+5) |
| 2,256 | `g_lightingRamp13bit` | globals_extra.c | front | BuildEnvMapRenderVertex |
| 2,216 | `g_saveBlock` | save.c | logic | AdvanceGrandPrixTrack, CalculateChampionshipPoints, CharacterSelectScreen, CourseSelectScreen (+19) |
| 2,080 | `g_modelMeta` | globals_extra.c | logic | AnimateVehicleGlow, LoadAnimationData, LoadCharAnims, LoadCharacterGouraudTables (+8) |
| 1,820 | `g_menuPlayer` | globals_extra.c | front | NetworkScreen, NetworkScreenReentry |
| 1,632 | `g_sceneryTpageA` | globals_extra.c | loader | InitSceneryTpageA |
| 1,632 | `s_balloonModelPoly` | balloon_model_data.c | loader | RemapBalloonTpages |
| 1,148 | `g_netSoundIndexBuf` | globals_extra.c | front | BuildSoundIndexList, NetworkScreen, NetworkScreenReentry |
| 1,128 | `g_joystickSlots` | globals_extra.c | logic | InitJoystickConfig, LoadJoystickConfig, OptionsMenuScreen, SavePadTypesImpl (+1) |
| 1,040 | `g_joystickDeviceNames` | globals_extra.c | logic | SyncJoystickSlots |
| 1,024 | `g_ringChaseArray` | globals_extra.c | logic | ClearRaceStateArrays, UpdateRaceObjects, UpdateRaceRings, UpdateTrackWorld_Factory |
| 1,024 | `g_uvLUT256` | title_render.c | draw | BuildEnvMapRenderVertex, DrawOtherParticles, DrawSnowParticles, InitUVLUT |

Read-only tables: 133.2 KiB, of which 91.8 KiB are the front end's environment-mapped title models
(`envmap_model_data.c`).

Totals:
- large writable: 3,110.3 KiB (logic 1,340.5, loader 1,769.8);
- small writable: 214.5 KiB (logic 115.4, loader 17.1, draw 2.0, front 77.3, sound 0.1, none 2.6);
- read-only: 133.2 KiB.

## Host and MIPS differences

- `g_animRegTable` holds `intptr_t`: 40 B a record on MIPS, 80 B on the host. Its MIPS size is what counts, and
  the peaks tool reports records, not bytes.
- The twin is built with `-Werror=pointer-to-int-cast -Werror=int-to-pointer-cast`, so a pointer stored in an
  `int` does not compile.
- `-Wshorten-64-to-32` over the 61 files of the twin set gives no warning.
- A plain `long` appears only for file offsets (`fTell` in `track_load.c` and `texture.c`, the sound files), all of
  which the console replaces.
- `long long` is 64 bits on both. It appears at 85 sites: physics, collision, `player_movement`, the camera. The
  products compile to MIPS `mult`/`multu` sequences, and a 64-bit division calls libgcc `__divdi3`. Their cost is
  for WP4 and P07, not a correctness question.
