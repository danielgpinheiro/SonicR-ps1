# Float sites (P06 WP4)

Status: done 2026-11-16. Scope: every soft-float or libm call of the shared code the console links (the host twin's
file set compiled for MIPS with `SONICR_PS1`): what became integer maths, what left the PS1 build because it only
draws, and what is still float (the allowed list), with the evidence.

Rule (plan 77 D25): the integer form of a site must give the integer the oracle's double / float expression stores,
for every input the game can give it. A tolerance would go in `tools/ps1/trace_tol.txt` with its reason, never on a
race-result field; none was needed (the file is empty).

## Result

| | Before WP4 | Now |
|---|---:|---:|
| Logic and camera float sites (P02 census) | 127 in 11 logic functions, about 86 in the camera | **0** |
| Soft-float / libm call sites in the twin's file set (MIPS, `check_link.sh --twin`) | 316 in 25 functions once the logic files were done | **114 in 11 functions**, all on the allowed list |
| Twin suite (11 logs) | | exact: traces, sound logs, every integer-maths call checked against the oracle |

`tools/ps1/check_link.sh --twin` fails when a function outside `tools/ps1/twin/float_allow.txt` calls soft float
(`tools/ps1/twin/floatcheck.py`; removing a line of the list makes it fail).

## The integer routines (`source/ps1/sr_imath.{h,c}`)

Plain C, shared by the console and the twin (`source/sdl/twin/imath_twin.c` includes the file as it is). No float:
32×32→64 multiplies and libgcc's 64-bit helpers (`__udivdi3`, `__umoddi3`, shifts). MIPS size 12.8 KB, 8.2 KB of it
the tangent table.

| Routine | Replaces | How |
|---|---|---|
| `sr_atan2Steps(y, x, spelling)` | `(int)(atan2(y, x) * <constant>)` and `lrint(...)` | the half step `H = floor(angle * 4096 / pi)` from the ratio and `gen/sr_atantab.h` (tan of the 1,025 half-step boundaries of the first octant, Q63, made by `tools/ps1/twin/gen_atantab.py` with Python's decimal module), compared exactly in 96 bits; truncation `H >> 1`, rounding `(H + 1) >> 1` |
| `sr_sqrtD(n)` | `(int)sqrt((double)n)` | floor of the integer square root; 0 for n < 0 (the oracle's conversion of NaN) |
| `sr_sqrtF(n)` | `(int)sqrtf((float)n)` | n rounded to 24 bits as the conversion does, then the correctly rounded float square root, truncated; saturates at `INT_MAX` as the oracle (arm64) does |
| `sr_f24` kit | the float grid transform of `IsOnTrackSurface` | exact binary32 multiply, subtract, divide, scale and truncate on integers (round to nearest even, normals only) |

`sonicr_math.h` maps `SR_ISQRT_D(n)` / `SR_ISQRT_F(n)` to `sr_sqrtD` / `sr_sqrtF` under `SONICR_PS1` and to the
original expressions elsewhere, so the desktop build and the oracle are unchanged.

### The angle spellings

The decompilation keeps the PC's constants, and they are not all the same number. Each is `2048 / pi` times
`(1 + delta)`:

| Spelling | Expression | delta | Sites |
|---|---|---:|---|
| `SR_ANG_C` | `* 4096.0 * 0.15915494327375637` | +1.14266659e-9 | player_movement (5), ground_collision, vehicle_physics, sound |
| `SR_ANG_C15` | `* 4096.0 * 0.159154943273756` | +1.14266432e-9 | foot shadows |
| `SR_ANG_K` | `* (4096.0 / (2.0 * PI))` | < 1e-16 | player_movement PositionUpdate (3) |
| `SR_ANG_DIV` | `* 4096.0 / (2.0 * PI)`, and `* 2048.0 / M_PI` | < 1e-16 | physics_main, ground shadows (2) |
| `SR_ANG_INV` | `* 4096.0 * (1.0 / (2.0 * PI))` (computes as K) | < 1e-16 | flyover camera (2) |
| `SR_ANG_L` | `* 651.8986469` | −6.75454431e-12 | chase camera ComputeLookAtAngles (2) |
| `SR_ANG_ROUND` | `lrint(* (4096.0 / (2.0 * M_PI)))` | < 1e-16 | race camera BuildCameraView (2) |

- **C and C15:** `0.15915494327375637` is `1 / (2 pi)` rounded to float, then printed to 17 (C) or 15 (C15) digits.
  The product is `S + 1` when the angle lies less than `S * delta` steps below boundary `S + 1`.
- **L:** `651.8986469` is `2048 / pi` cut to 7 decimals. The product is `S − 1` when the angle lies less than
  `S * |delta|` steps above boundary `S`. On the exact angles (the diagonals and the axes: 512, 1024, 1536, 2048) it
  is one less than the true step.
- **The test.** Both directions use the same test: the boundary's tangent `T` is shifted by `eps (1 + T²)`, with
  `eps = K * delta' * pi / 2048` radians and `delta' = |delta| / (1 + delta)`. This is first order; the second-order
  term is below 1e-17.
- **The constants.** The shifts are kept as Q63 / Q70 integers: C 16,166,990, C15 16,166,958 and L 12,232,513
  (Q70). They are computed from the exact decimal values of the doubles at 50 digits.

**libm's last bit.** When an integer ratio lies within about 2e-13 steps of a boundary, the oracle's integer
follows the rounding of macOS's `atan2` in its last bit, not the true angle. `sr_atan2Steps` returns the true one.
For example, `atan2(74393, -48496658)` is 2046.99999999999981 steps; the oracle stores 2047 and the integer form
2046. Python's decimal module at 60 digits confirms 2046.

Such ratios exist (`mathcheck` builds them from the continued fractions of every boundary tangent) but have not
occurred in play: 1.2 million calls over the suite (atan2 and square roots), 0 at an edge. The PC original (x87 `fpatan`) would differ from
the oracle in those cases too. No tolerance is set: the traces are exact.

## Evidence

- **`tools/ps1/twin/mathcheck.c`** compares each routine with the oracle's expression on the oracle's compiler
  settings (clang, `-ffp-contract=off`). Build and run:
  `/usr/bin/clang -O2 -ffp-contract=off -Isource/ps1 tools/ps1/twin/mathcheck.c source/ps1/sr_imath.c -lm -o build/mathcheck`
  then `build/mathcheck 4`.
  - **atan2:** every pair in [−256, 256]², the edges of the int range, 4 M random magnitudes plus near-diagonals,
    and the integer ratios closest to each of the 1,023 half-step boundaries (continued-fraction convergents up
    to 2^31, multiples, ±1 neighbours, all eight octants). Every spelling is tested on each case.
  - **Square roots:** every n below 2^22, the squares to 2^20 and their neighbours, and random 32- and 63-bit
    values.
  - **f24:** random operands, and the grid transform with the four courses' bounds.
  - **Last result:** 241,921,334 cases, 0 differ. Libm edge cases (within 1e-11 steps of a boundary), counted
    apart: K 23,870, DIV 22,806, ROUND 21,188; C, C15 and L none.
- **Runtime cross-check in the twin** (`source/sdl/twin/imath_twin.c`). The twin builds `sr_imath.c` with
  `SR_IMATH_HOOK`, and every call of `sr_atan2Steps`, `sr_sqrtD` and `sr_sqrtF` is compared with the oracle's
  expression on the spot. A difference stops the run (exit 4). This covers sites whose result the trace does not
  record (shadow quads, sound distance and pan). `twin_suite.sh` prints the counts per log. A race log has about
  65–100 k atan2 calls and 40–70 k square roots. The suite total is about 644 k atan2, 431 k `sqrtD` and 171 k
  `sqrtF`: 0 differ and 0 at an edge.
- **Twin suite:** `tools/ps1/twin_suite.sh` passes 11 of 11, exact (traces and sound logs), on the normal and the
  SAN twin after every step.
- **Oracle refs:** `oracle_gate.sh` reports SAME. Each time the oracle was rebuilt, its reference traces stayed
  byte-identical to the previous hash.

## Converted sites (integer, exact)

| File | Function | Sites |
|---|---|---|
| `player_movement.c` | WallHeightGate, WallBounce, SurfaceNormalPhysics, UpdateLoopOrientation (2), PositionUpdate (3, K) | atan2 |
| `player_movement.c` | (P06 first pass) | 4 square roots |
| `ground_collision.c` | ComputeDirectionalDistance | atan2 C |
| `ground_collision.c` | LoopSurfaceCalc | 2 `sqrtF` |
| `ground_collision.c` | IsOnTrackSurface → `IsOnTrackSurfaceI(vx, vz, shift)` | the float grid transform in `sr_f24`; its callers (physics_small, camera_per_track, weather) pass the integers |
| `physics_main.c` | PlayerPhysicsMain | atan2 DIV |
| `physics_main.c` | CollisionResponse (2), SweepPlayerCollision | `sqrtD` |
| `physics_small.c` | ResolvePlayerCollision | 3 `sqrtF` |
| `track_surface_ai.c` | compute_segment_distance, TrackSurfaceAI | `sqrtF` |
| `vehicle_physics.c` | VehiclePhysicsPreUpdate | atan2 C |
| `player_camera.c` | CalcJumpVelocity | 2 `sqrtD` |
| `camera.c` | ComputeLookAtAngles (L), UpdateFlyoverCamera (INV) | 2 atan2 each |
| `render_scene.c` | BuildCameraView | 2 atan2 ROUND |
| `sound/sound.c` | UpdatePlayerSound3D | `sqrtF` (distance), atan2 C (pan) |
| `model_load.c` | BuildFootShadowQuad | 2 atan2 C15 |
| `track_anim_init.c` | BuildGroundShadowQuad | 2 atan2 DIV |

## Left the PS1 build: drawing only

These compute values that only the desktop renderer reads. Under `SONICR_PS1` they are compiled out, and the PS1
renderer works from the integer camera, positions and particle arrays.

| What | Where | Why it is draw-only |
|---|---|---|
| Float camera fields (`camFloatX/Y/Z`, `yawFloat`, `pitchFloat`) | `camera.c`, `render_scene.c` | read by `render_grid_d3d.c`, `BuildD3DViewMatrix` and the sky code only |
| `BuildD3DViewMatrix` | `view_matrix.c` | the float view matrix of the D3D path (`g_viewMtxF`, `g_floatMtxDest`); the integer matrix `g_viewMtx` is shared and traced |
| `g_farClipFloat`, the fog reciprocal table | `track_init.c` InitFarClipAndFog | desktop depth and fog; the integer far clip and fog distances stay |
| `sky_render.c` (whole file) | dropped from the twin (`TWIN_DROP`), null stand-in `twin/null_sky_render.c` | sky parallax state and playfield quad, read by `render_track_d3d.c`, `render_grid_d3d.c`, `hud_full.c` only |
| Precipitation particle drawing | `weather.c` DrawSnowParticles (its tail) | the visibility mark (`p->state`) is set before it, in integers, and stays shared |
| Other-particle drawing | `weather.c` DrawOtherParticles | changes no state |

No effect is removed by this (plan D17): the renderer phases draw the sky, particles, fog and shadows from the same
data.

## Allowed list (still float, not in a race)

`tools/ps1/twin/float_allow.txt`. These are front-end drawing, the fade's drawing and the desktop ADX decoder. None
runs in a race tick's logic. Each is replaced by the phase named.

| File | Function | Replaced by |
|---|---|---|
| `title_render.c` | InitUVLUT (boot setup of a float UV table), EnvMapComputeVertexUV, BuildEnvMapRenderVertex, RenderEnvMappedModel3D, RenderTitleLogo | P09/P11 renderers |
| `logo_render.c` | RenderLogoQuads | P11 front end |
| `screen_misc.c` | DrawPixText; NetworkScreen (no network on the PS1, unreachable there) | P11 front end |
| `fade_overlay.c` | RenderFadeOverlay, RenderIrisQuad (the fade state, UpdateFade, has no float) | P09 renderer |
| `sound/adx.c` | Adx_Open (desktop music header parse) | P10 audio |

`sfx_sdl.c`, `music_sdl.c` and `music_rwops.c` (SDL sound back ends) do not compile for MIPS and are not measured.
P10 replaces them.
