# The race's look on the console (P09)

Each PC effect of a race, the console's treatment of it, and why. Pictures are compared with the textured reference
(`make -C source/sdl ORACLE=1 REFPIC=1`, `tools/ps1/ps1_shots.sh --ref NAME[@W-T] ROWS`). The pictures stay in the
scratch directory; this file keeps the numbers.

Conditions: weather W (0 clear, 1 rain, 2 snow) and time of day T (0 sunrise, 1 day, 2 sunset, 3 night), written
`NAME@W-T` (`tools/ps1/logkeys.sh`).

## 1. Vertex colours and time of day (WP1)

**The PC.** The game tints every track and decoration vertex at course load: `TintTrackGourauds(g_weatherR, G, B)`
(model_load.c), with the condition's colour from `SetWeatherTint`. A byte b stored as b × 0x2000 + 0x1000 gains
s × 0x2000 + 0x1000, so it ends as b + s + 1, clamped to 0..255:

- s = (tint − 0x80) / 8 + 0x1D, so day (0x80) adds 30;
- Radiant Emerald passes (0, 0, 0), which also scales to 0 and adds 30.

The racers' lighting tables get the same treatment (`TintCharacterGouraudTables`: s = tint / 8 − 0x10 + 0x1D). The
track and the racers are then drawn **ADD_SIGNED**: texel + colour − ½. The ground grid is drawn **MODULATE** in 0xE0
(texel × 0.88).

**The console.**

- **Colours.** `sr_courseTint` (ps1/game/sr_course.c), called from the game's own `TintTrackGourauds` (so at the same
  points, once per course load), applies the same b + s + 1 rule to the pack's part and decoration vertex colours
  and to the strip faces' flat colours. The racers already did this in P08 (`racers.c` `tint`).
- **Drawing.** The GPU modulates (texel × colour / 128), so the console sends the tinted byte itself as the GPU
  colour. 128 means "the texel as it is" in both, and the darkening and brightening around it follow the colour.
  It is exact for a mid-grey texel. A darker texel moves less in absolute terms than under ADD_SIGNED, a lighter one
  more.
- **P12 (plan D41): colours baked for the GPU.** Mid-grey was too far from Radical City's dark pages (the lit
  track's blue 0.6–0.8 of the reference's, too grey). The converter (`tools/ps1/srconv/txm.py`) bakes every vertex's
  GPU colour for the clear-weather tint: the g (a multiple of 8) whose modulate best matches the PC's clamped add over
  the texels of that vertex's own faces. Per vertex, because a track part holds both road and rails: one value per
  part pooled them and gave the bright rails the dark road's gain (magenta rails). Each decoration and each part also
  keeps a value T per channel and texture variant (fitted so that 128 + (c − 128) · 128 / T matches the PC); a part
  keeps two, its vertices split by their own faces' T (2-means), and a vertex's bit 15 picks its part's second one. At load,
  `sr_courseTint` (`tintBaked`) moves the baked colour by the weather's shift of the add through T, and on the snow
  textures scales it by T(normal) / T(snow). The T values go into one table of at most 224 entries (TXMT,
  `courses.md`); flat strip faces take the mean of their four baked colours and their part's T. Not on Radiant
  Emerald. Numbers beside REFPIC: `p12-report.md`.
- **Storage.** The pack keeps 5 bits per channel; the world (`gpuColour`, hot.S `CONV`) and the racers expand
  them << 3, up to 248 (P08 had << 2 of the raw byte, about half the brightness).
- **The grid.** Its colour is set to 14 per channel (GPU 112 = 0xE0 / 2, texel × 0.875, as before).

**Before / after (P08 → P09 WP1).** Resort Island at day, row 700, the road: the console was 0.44 / 0.40 / 0.32 of the
reference's mean (R / G / B); now it is 0.99 / 0.98 / 0.82, and Sonic's colours match.

All 12 conditions, three rows each (400, 1,500, 2,600 of `race_course1` / `_rain` / `_snow` at `@W-T`), the mean of
the world area (x 70..300, y 40..175, without the HUD), console / reference:

| Condition | Row 400 | Row 1,500 | Row 2,600 |
|---|---|---|---|
| clear sunrise / sunset | 0.93 0.90 0.78 | 0.97 0.98 1.15 | 0.95 0.92 1.13 |
| clear day | 0.85 0.87 0.90 | 0.93 0.97 1.03 | 0.94 0.95 0.91 |
| clear night | 0.80 0.80 0.72 | 0.92 0.98 1.02 | 0.93 0.83 0.83 |
| rain sunrise / sunset | 0.89 0.89 0.80 | 1.01 1.04 0.90 | 0.99 0.93 0.92 |
| rain day | 0.89 0.89 0.88 | 1.00 0.97 0.95 | 0.96 0.94 0.91 |
| rain night | 0.77 0.79 0.75 | 0.88 0.85 0.84 | 0.96 0.93 0.90 |
| snow sunrise / sunset | 0.83 0.82 0.83 | 0.96 0.88 0.82 | 0.98 0.94 0.91 |
| snow day | 0.78 0.84 0.85 | 0.88 0.90 0.92 | 0.95 0.96 0.95 |
| snow night | 0.68 0.79 0.85 | 0.88 0.90 0.91 | 0.92 0.94 0.94 |

- **Sunrise and sunset.** They are the same picture on Resort Island in the reference too.
- **Row 400.** It looks over the lake. Most of its gap is the water reflection (WP3: the reference's reflected sky is
  lighter); the precipitation was not drawn yet when this table was made (WP2, §2).
- **Night tone.** The night fade tone matches the dark horizon by eye; no rule was needed.
- **Cost.** The pass runs once per course load: 1,139 scanlines on Resort Island, 1,404 on Regal Ruin (gametest,
  DuckStation), about 70–90 ms. Nothing changes per frame: the expansion costs the same instructions.

**Not yet following the rule.**

- **Impostors** (P05d; shipped past 40 % of the far distance, D61 2026-11-28): re-checked when they were turned on —
  `python3 -I tools/ps1/srconv/srconv.py all` rebuilds every pack **byte-identically**, so the page is drawn from the
  converted packs with the console's current texel, CLUT, key and colour rules and needs no re-render.
- **srconv's preview**: it still draws the raw colours; it is a tool, not a reference.

## 2. Weather (WP2)

### Precipitation

**The PC.** `DrawSnowParticles` (weather.c) draws the 128 `PrecipParticle`s of the viewport's range when
`DrawSnowParticlesGate` lets it: rain or snow, not Radiant Emerald, not time attack outside tag. Each particle is a
billboard of its size (rain 6 × 6 world units, snow 8 × 8), texels `uvBase` + `frame` (32 × 32) of
`g_tpageParticle1` (= `g_tpageCharBase`, MISC00 on the console). It is drawn additive (ONE, ONE) in white. Its alpha
fades with depth, and a particle past 0.9 of the far distance is not drawn. The function runs inside the frame's
logic because it writes a visibility flag (`state` 1) the game reads.

**The console.** `sr_objectsFrame` (ps1/game/objects.c) adds the particles the game marked visible to the billboard
list: the same gate, the same size and texels, additive (GPU mode 1, B + F), MISC00. The depth fade becomes the
0.9 cut alone (the console's far distance is already 60 %).
- **Billboard list.** It grew from 256 to 384 quads (+4 KiB `.bss`), so 128 particles fit with everything else.
- **Pictures.** Rain rows 700 and 1,500, snow rows 700 and 1,500: the drops and flakes stand where the
  reference's do, at the same size and brightness.

### Lightning

**The PC.** `LightningStrike` (race_timing.c; rain, 1 in 64 ticks) picks a random add k per channel (64..191).
`StepColorTintEffect` then lowers it by a fifth each tick for 5 ticks. While `g_colorTintEnable` is set:
- the track and decoration vertices get k added (`BuildModelVertex`), drawn ADD_SIGNED, i.e. texel + k on the screen;
- the grid's colour becomes 0xE0 + k with k as the specular add;
- the racers are tinted the same way;
- the sky and the backdrop stay as they are.

The rain log's first strike (frame 844) gives k = 154 / 74 / 79, then 124 / 60 / 64, 94 / 46 / 49, 64 / 32 / 34,
34 / 18 / 19 (the host twin, printed once).

**The console** (`render/weather.cpp`, `drawWorldFlash`): one additive full-screen rectangle of (k, k, k) per channel
before the HUD, limited to what the world and the racers drew, by the mask bit.
- **Mask bit.** The backdrop is drawn alone in the last ordering bucket, with "set mask" on (GP0 E6h). The world's
  buckets turn it off again, so every world pixel drawn over the sky clears the bit.
- **The rectangle.** It is drawn with "check mask" on, so it adds only where the bit is clear, and the sky and the
  backdrop stay as on the PC.
- **Racers.** Their own lightning tint (P08 `racers.c`) is off: the rectangle covers them. Radiant Emerald is left
  out, as P08's racers had it.
- **Cost.** 2 GP0 words in two buckets plus one full-screen rectangle for 5 ticks (about one strike every 2 s).
- **Pictures.** At the first strike (rows 91, 92, 93, 95), the console brightens the ground and the decorations by
  the game's k and keeps the sky, falling back over the five ticks.

**The reference differs here.** The REFPIC picture adds about +110 to +124 to every channel and stays bright through
row 95, while the game's values fall from 154 / 74 / 79 to 64 / 32 / 34. The console follows the game's values
instead (the hue of the strike, its fall), since the reference renderer is the one that departs from them here.

### The particles on course pages

The `OtherParticle`s on a course page (Reactive Factory's smoke on page 3, the title screen's set on page 0) are
still counted and not drawn: Resort Island has none in any condition (0 counted in `race_course1_rain`). They come
with the course they belong to (a texel table for the course page in its pack).

### Cost (DuckStation, paced, lines of 64 µs, median / 95th)

| Log | Logic | World | Objects | CPU | GPU |
|---|---|---|---|---|---|
| race_course1 (clear) | 140 / 150 | 317 / 422 | 53 / 68 | 626 / 782 | 195 / 246 |
| race_course1_rain | 151 / 160 | 323 / 420 | 78 / 95 | 700 / 835 | 213 / 266 |
| race_course1_snow | 153 / 163 | 319 / 412 | 76 / 90 | 656 / 828 | 197 / 254 |

- **Objects.** The precipitation sprites cost +25 lines (rain) and +23 (snow) at the median. The logic's +11 / +13 is
  the game's own particle update, which already ran in P08.
- **The other rows.** The racers' column differs because the three logs drive different lines (the rain log's racers
  are more often on screen: median 106 against 52), not because of the weather.
- **Budget.** All of this is recorded for P16 (D33).

### Found on the way: a music open needed 16.5 KiB of heap

Adding the 4 KiB to the billboard list made `race_course5` lose two music starts on the console: its trace stayed
equal and the sound log came up 7 lines short. Each music open (`MusicRW_OpenSon`, sound/music_rwops.c) allocates a
`MusicSrc`, and that holds the ADX decoder's 16 KiB input buffer even for a `.son` (the console's size-only entries
until P10). On Radiant Emerald the heap had about 19.7 KiB left at its peak and now had 15.7, so the `calloc` failed
and the game retried the track every tick.
- **Fix.** Console builds (`SONICR_PS1_CONSOLE`) give the ADX buffer 512 bytes (adx.h). The decoder reads in
  36-byte frames, so a smaller buffer only means more reads, and no ADX file is ever decoded here.
- **Memory.** Every music open now needs 16 KiB less. Net of the 4 KiB, courses 4–5 gain about 12 KiB of reserve.

## 3. Water (WP3)

**The PC** (`FUN_0045ca28`, render_track_d3d.c): eight rows of 16 lines (at 320 × 240) from the horizon down. Each
row is 32-pixel substrips of the folded panorama, mirrored: the horizon row samples the panorama's bottom, row 7 its
top. A multi-octave ripple moves the corners, and the vertex colours run the blue gradient `s_waterColors` (0x3F5F7F
to 0xBFDFFF). Below the rows, a fill of texel (0, 0) in the last gradient colour. The five ripple counters do not
advance while paused or in snow (the lake is frozen).

**What changed on the console.**

| Item | P08 | P09 WP3 | Why |
|---|---|---|---|
| Ripple counters | advanced every drawn frame | held while `g_isPaused` or snow, as the game | the game's rule (the frozen lake in snow) |
| Texture mode | modulate (texel × gradient) | the PC's ADD_SIGNED (texel + gradient − ½) | `FUN_0045ca28` sets no mode: it inherits the frame's, ADD_SIGNED after the track on the desktop reference |
| Gradient | each channel halved for the GPU | the part below ½ as modulation (`min(c, 128)`), the part above as three additive Gouraud bands | a textured GPU primitive cannot add; the gradient is linear between rows 0, 2, 4 and 8 per channel, so three bands carry the add exactly |
| Fill | texel (0, 0) × 0xBFDFFF | texel (0, 0) + 0xBFDFFF − ½ | the same mode as the rows |

- **Draw order** in the backdrop's bucket: sky, rows, the bands' draw mode (GP0 E1h, B + F), the bands down to
  the fill's top, the fill (it already holds the add, so the bands stop where it starts).
- **Same as the PC already:** the rows' height (`g_projScaleY` / 16 = 16 lines at 240) and the texture rows they
  sample. In the lake pose, the cloud bands sit at the same screen rows in both pictures.

**Pictures.**
- **The lake** (`race_course1` row 400, the water's mean over x 232..300 by screen row, reference → console):

  | Version | Rows 152–160 | Rows 200–224 |
  |---|---|---|
  | before (P08's modulation) | (34, 81, 199) → (15, 42, 162) | (36, 97, 255) → (0, 0, 239) |
  | after | (34, 81, 199) → (25, 95, 207) | (36, 97, 255) → (58, 99, 255) |

  The rows are now within about 10–20 per channel. The fill's red stays about 20 above the reference's, which this
  rule cannot explain (texel 0 + 0xBF − 128 = 63).
- **The rain race's bridge** (row 1,500) and **the snow lake** (row 400, the mirrored mountains): close to the
  reference by eye. The reference draws the reflection smoother; the console keeps the panorama's texels.

**Spray.** Running through water spawns collect effects on the particle page (race_update.c
`WriteParticleConstants`), which P08's collect-effect pass already draws; there is no separate path.

**Cost** (`race_course1`, DuckStation, paced, median / 95th lines; `SR_LOOK="0 0 0 6"` sets 6 rows in a test run):

| Water | World (CPU) | GPU | Primitive words |
|---|---|---|---|
| WP2 (8 rows, modulation) | 317 / 422 | 195 / 246 | 11,056 / 16,544 |
| 8 rows, ADD_SIGNED (the choice of record) | 318 / 423 | 209 / 260 | 11,088 / 16,576 |
| 6 rows, ADD_SIGNED | 315 / 419 | 206 / 257 | 10,800 / 16,288 |

- **The additive bands** cost the GPU 14 lines at the median (large semi-transparent areas) and the CPU almost nothing.
- **Six rows** spans the same water with the gradient and texture sampled at fewer steps. It saves 3–4 lines and
  looks almost the same at the lake. It stays a P16 option (plan §6), not the default.

## 4. Env-mapped models (WP4)

**The PC.** One env-mapped model is drawn in a race: the rotating "R" in the top-left corner of the attract demos and
replays (`hud_full.c` RenderHUD, `RenderEnvMappedModel3D(-1500, 1125, 3072, …, 0, -2816)`, model 0 of
`envmap_model_data.c`, 188 vertices and 198 triangles). Its texture is the ICON01 composite's (0, 0) 128 × 128,
which the course load overwrites with `BIN/EMAP/NO<course>.RAW`. Its colours come from `FillVertexColorsByDepth`
(init.c): red on the letter's faces, blue on its sides. It is drawn ADD_SIGNED over a cleared depth buffer.

**The balloon is not env-mapped** (`RenderBalloonModelForRace`, render_track_d3d.c): it is a lit model whose 34
quads all sample one 8 × 8 texel patch of page 4, drawn only in Balloon submode (`AnimateBalloons`, frame_logic.c).
No input log reaches that mode before P13, whose brief already covers the mode and its compiled-in model, so it is
drawn there (choice logged in plan 77 with P09).

**The console** (`render/envmap.cpp`, `game/envmap.h`, generated `gen/srenvmap.h`):
- **Call.** `sr_hudFrame` records the call's arguments as RenderHUD makes it (`g_skipThisFrame == 0`, a demo or
  replay); the scene draws it after the HUD's links, so it lands under the HUD and over the world.
- **Model.** `srconv header` writes the decompilation's vertices (position and normal as int16), triangles and the
  red/blue bit per vertex (`tools/ps1/srconv/envmap.py`; it checks that the depth table it reads is the normals'
  z). The no-draw build still leaves the other six models out (D31).
- **Texture.** The env map is the HUD atlas's last entry at half size (64 × 64, 2 × 2 averaged, 16 colours); the
  atlas had the room without moving its bottom row (243), and the CLUT rows take 63 of 64 entries.
- **Maths.** The game's integer matrix, projection (display centre and scales, halved), culls and UV rule, with the
  view vector (0, 0, −z) every vertex has here. The two square roots are integer ones (a table for the second):
  drawing only, within a texel.
- **Colour.** ADD_SIGNED split as for the water: the textured triangle modulates by min(c, 128) (red: the texel's
  red, green and blue gone), an untextured additive triangle adds max(c − 128, 0) (+127 red or blue).
- **Order.** 128 depth buckets far to near in place of the depth buffer.

**Pictures** (attract rows 1,500, 1,510, 3,000, 5,200, close-up beside the reference): the same place, size and
rotation; dark red faces with blue sides over the night course, bright red over the lit stadium, the edge-on pose at
row 3,000 blue with a red rim on both.

**Cost** (attract, DuckStation, 2,537 frames with the "R", CPU lines in the scene, test counter `g_srEnvCost`):

| Version | Mean | Worst |
|---|---:|---:|
| first build (the game's `(int)sqrtf` through `sr_sqrtF`) | 292.6 | 337 |
| integer square root | 92.1 | 117 |
| + depth buckets in place of an insertion sort (the version of record) | 68.9 | 75 |

The rest is the per-vertex maths (about 14 lines for the vertices, 38 for culls and UVs, 16 for the primitives):
the GTE's rotation and projection are a P16 lever. The "R" is drawn only in demos and replays, never in a race.

**Memory.** About 8.9 KiB of image: code 2.8, vertices 2.2, the square-root table 1.0, the per-frame vertices 1.5,
triangles 0.6, buckets 0.6. All of P09 so far: the game kind's image ends at `0x801b106c` (315.9 KiB of heap room,
P08 332.2). Heap peaks of the 14 logs (gametest): courses 1–3 at most 211.2 KiB, courses 4–5 255.1 (WP2's music
buffer gave 16 KiB back). Counted as D31 counts it: courses 1–3 **9.6 %**, courses 4–5 **7.5 %** (P08: 9.7 / 7.5).

## 5. Blend order, the racers' attached sprites, mask bits, fades (WP5)

**Found missing and added: the racers' attached sprites.** RenderAllCharacterModels draws four sprites with each
racer (render_char_sprites.c), and the console drew none of them. `game/objects.c` now builds them with the game's
camera maths, culls, depth biases and fog cut-off (none past 0.9 of the far distance plus the function's addend):

| PC function | What | Texels (MISC00 unless said) | Console |
|---|---|---|---|
| `SubmitCharacterSprite` | the curled ball (Sonic, Tails, Knuckles, Super Sonic; animId 1) | 48 × 48 by character | opaque; sorted 16 units further back (below) |
| `RenderItemSprite` | the held item above the head | 64 × 32 by item | opaque |
| `RenderPlayerItemEffect` | the water shield / the attractor's gold shield (MISC01, animated) | 64 × 64 | half (the PC's alpha 0x80), the game's flicker under 60 frames |
| `RenderAirWaterEffect` | the speed gate's ribbon, up to 15 segments from the gate history | 16 × 16 strips painted at load (not in the file) | P12d (D45): half-blended Gouraud quads in the strips' colours (below) |

- Seen in the logs (test totals `g_srAttachTotals`): balls in `basic_jump` and the attract demos; items, shields
  and ribbons in races 1–5 and the attract demos (the ribbon was built but drawn invisible until P12d).
- Pictures beside the reference: the water shield on the lake (`race_course1` row 1,864) and the item over it (row
  1,792) are the same in place, size and blend. P09 also took Tails' brown streak (attract row 5,434) for his ribbon: it was
  Tails himself, and the ribbon drew nothing (P12d).
- **The ball.** The PC's depth buffer lets the curled model's near parts (spikes, gloves, shoes) show through the
  sprite; the console sorts whole faces, which sit behind the sprite's plane. Sorted 16 units further back, the
  console shows the same parts (`basic_jump` row 340).
- **The ribbon (P12d, plan D45).** The PC samples a cell that `GenerateSkyGradientTpage` paints at every course
  load: 8 strips, each bilinear between four random corner colours. Under `SR_NODRAW` the console keeps those
  colours (`g_srTrailGrad`) and draws each segment as a half-blended Gouraud quad, corners 128 + c·127/31: the GPU
  gives B / 2 + (T + 1/2) / 2, the PC's ADD_SIGNED at alpha 0x80. A segment is drawn when two of its corners are opaque
  on the PC, and sorts at half its nearest corner's depth so the road never cuts it
  (`ports/SonicR-ps1/docs/ps1/p12d-report.md`).
- **Cost** (`race_course1`, DuckStation): objects 54 / 68 lines median / 95th (WP2: 53 / 68).

**Blend list.** Every blended thing of a race, its PC blend, its console mode and where it sits in the frame
(the ordering table is drawn far to near; "front" = the buckets before the HUD):

| Thing | PC | Console | Place |
|---|---|---|---|
| sky, track, decorations | opaque (fog alpha at the far end) | opaque; far band: one half rectangle in the horizon tone (P05) | world buckets |
| water reflection | ADD_SIGNED rows + additive teal ramp | modulated rows by min(c, 128) + three additive Gouraud bands (WP3) | backdrop bucket |
| racer, pickup and foot shadows | alpha 0x80 | half | world buckets by depth |
| ground splashes / leaves | alpha 0x80 | half (HUD atlas splash regions) | world buckets |
| collect effects, particles | alpha or additive by flag (0x10 / 0x20) | half or additive | world buckets |
| precipitation | additive | additive (WP2) | world buckets |
| ball, held item | alpha = fog | opaque, cut at 0.9 far | world buckets |
| water / gold shield | alpha 0x80 | half | world buckets, in front of the racer |
| gate ribbon | ADD_SIGNED, alpha 0x80 | half, Gouraud in the strips' colours (P12d) | world buckets, at half the nearest corner's depth |
| lightning flash | added to every track and racer vertex | one additive rectangle, mask bit 1 for the HUD (WP2) | front |
| demo "R" | ADD_SIGNED | modulated + additive triangle (WP4) | front, under the HUD |
| HUD, iris | opaque (the iris black) | opaque | HUD bucket, iris last |

- **Overlaps.** The water shield (half) over the water's additive bands, with half-blended splashes around it
  (`race_course1` row 1,864): the same as the reference. Additive over additive (precipitation and the flash)
  commutes, so its order does not matter. A half-blended thing under the flash gets the whole flash on the console
  and half of it on the PC: 5 frames a strike, kept.

**Mask bits.** The GPU blends a texel of a semi-transparent primitive only when its CLUT word has bit 15. MISC00,
MISC01 and the HUD's splash regions carry it on every non-key word; course pages and the other shared pages only on
opaque black (0x8000). No world face of the PC is blended (only fog alpha and colour-key cut-outs), so no page mixes
the two. `srconv check` now checks the rule on every pack's CLUT uploads (1,520 words of blended pages and regions,
83,856 of opaque ones; declaring PLAYER00 blended fails it with 252 words).

**Fades.** The race start and end (`race_course1` rows 0–12 and 3,340–3,355) and the hand-over between attract demos
(rows 1,086–1,100 and 3,010–3,024) beside the reference: black frames, the iris opening and closing at the same rows
and size, nothing torn or stale. The attract demos are two-player split screen in the reference; the console draws
viewport 0 only until P15, so the content inside the iris differs there, not the fade. The few squares in the top-left
corner of the console's pictures are the test build's shot tag (`ps1_shots.py`), not drawn by the game kinds.
