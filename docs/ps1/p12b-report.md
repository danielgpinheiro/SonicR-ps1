# P12b report: play-test fixes

Status: in progress (2026-11-23, fully autonomous): WP0 and WP1 done; WP2–WP5 next.
Brief: `PS1/docs/ports/sonic-r/execution/p12b-play-test-fixes.md`. Plan decisions: D39, D40, D42.

The user played the progress disc (port `8496f159`) and found five things: the start-line flag's green background,
the title's missing glitter, a CD read at every move in character select, no loading icon, and muffled sound
effects. Each work package below was verified, committed and pushed.

## WP0: the start-line flag (port `1bafedc`, plan D42)

**Cause.** Not a keying fault. The flag's faces sample page 5's rectangle (64, 32) 64 × 32, which the game never
draws as it is: `RegisterAnimPolygons` (track_anim_init.c) moves every face inside an animation rectangle to the
descriptor's page, and each tick `ApplyAnimationOffsets` sets its UVs to the step's keyframe. D26 keeps the face
lists out on the console, so before P12b every animated face drew its static source cell. The flag's cell has a
background of (10, 254, 11), which becomes 5-bit (1, 31, 1): close to the key colour, but not equal to it
(`IS_COLOR_KEY_RGB5` is exact). A REFPIC run with those texels turned magenta showed none of them on the PC's frame.

**Every course had it.** These are the faces the game animates:

| Course | Faces | What |
|---|---:|---|
| 1 Resort Island | 77 | the shared extra page, the flags, the water |
| 2 Radical City | 426 | the extra page, four groups on pages 8 and 3 |
| 3 Regal Ruin | 92 | the extra page, one group on page 4 |
| 4 Reactive Factory | 521 | the extra page, four groups on page 2 |
| 5 Radiant Emerald | 24 | the extra page |

**Fix: frames copied in VRAM instead of UVs moved.**

- **Converter** (`tools/ps1/srconv/texanim.py`, `tex.py`):
  - reads the groups and keyframes from the game's own tables;
  - cuts each group into pieces, one per texture block;
  - quantises each piece's frames with the CLUT of its block and stores them in free atlas cells;
  - uploads each block's cell holding step 0's frame;
  - writes TANM (one piece: its descriptor, step count, first step, and cell) and TANS (each step's frame) into the
    texture pack, format 10.
- **Console** (`game/sr_course.c` `sr_courseTexAnim`, `demo.cpp`): when a descriptor's step changes
  (`g_animDescTable` a[0], advanced by the game's `TickAnimation`), the race frame copies that step's frame over the
  cell. It emits mask bits off, GP0(80h) copies, then a texture-cache flush, linked last into the farthest bucket so
  the GPU runs them first. The front end's uploads switch the copies off until the next course load (`front.c`).
  This is drawing only.
- **VRAM budget.** The atlas has no room for every frame. The converter halves the costliest group until the slots
  fit (D17, "fewer steps"). A group kept at one frame stores nothing and is never copied.

| Course | Frames kept / the game's, per group |
|---|---|
| Island | extra 4/4, flag 4/8, water 4/8 |
| City | extra 4/4, 3/6, 2/4, 1/4, 6/6 |
| Ruin | extra 2/4, 1/8 |
| Factory | extra 4/4, 1/16, 1/2, 1/4, 1/8 |
| Emerald | extra 4/4 |

Restoring more frames (a better packer, half-width 8-bit pages) is for P16.

**Guard.** `srconv check` now does two more things:
- It checks every animated face's corners at every step, through the copies of TANM / TANS, against the frame kept
  for that step: transparency mismatches 0 on every course and variant.
- It reports the error against the game's own frame of the step: mean 0.6–2.3, transparency equal.

It fails when a face the game animates draws a static cell. Proven: with the converter's animation turned off, all
five courses fail (77 / 426 / 92 / 521 / 24 faces).

**Evidence.**
- Pictures of `race_course1` rows 140–160, in clear weather and in snow (@2-0), beside REFPIC: the console's flags
  show the game's flag frame with no green.
- `race_course4` rows 140 and 400 match the game's frame.
- Every log is equal to the oracle on DuckStation SCPH-101 (20 PASS), and the twin passes.

## WP1: the title's glitter

The PC draws `g_particleArray` on the title (`TitleScreen` → `DrawOtherParticles` after the logo). On the console,
`DrawOtherParticles` was compiled out (drawing only), so the sparkles were missing.

`sr_frontParticles` (`game/front.c`) now draws the particles on the console:
- it uses the PC's integer view transform and projection, at 320 × 240;
- each sparkle is a 16 × 16 texel quad from the title's page 0, additive for flag 0x20 (B + F);
- the quads are sorted by the particle's camera depth among the front end's primitives.

`TitleScreen` calls it under `SONICR_PS1_CONSOLE` only, so the oracle and the twin never see it.

**Evidence.** `menu_tour` frames f240–f360 beside REFPIC: the sparkles land where the game's do, at the same size
and blend (frames 300 and 330 match sparkle for sparkle). The trace is unchanged: `menu_tour` PASS, every log PASS,
and the twin passes.
