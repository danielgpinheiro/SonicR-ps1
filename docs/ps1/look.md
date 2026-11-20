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
  lighter) and the precipitation the console does not draw yet (WP2).
- **Night tone.** The night fade tone matches the dark horizon by eye; no rule was needed.
- **Cost.** The pass runs once per course load: 1,139 scanlines on Resort Island, 1,404 on Regal Ruin (gametest,
  DuckStation), about 70–90 ms. Nothing changes per frame: the expansion costs the same instructions.

**Not yet following the rule.**

- **Impostors** (P05d, off by default): their pictures were rendered at the old brightness and would need rendering
  again before they are turned on.
- **srconv's preview**: it still draws the raw colours; it is a tool, not a reference.
