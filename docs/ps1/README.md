# docs/ps1 — notes and phase reports of the PS1 port

`pNN-report.md` is the report of phase NN (format: the workspace's shared execution contract). `pins.md` lists the
revisions every result depends on. The plan of record and the phase briefs live in the workspace:
`PS1/docs/ports/sonic-r/`.

| File | What |
|---|---|
| `p12e-report.md` | P12e (the debug overlay, Mania's): done 2026-11-25 |
| `debug-overlay.md` | the debug overlay (P12e, D46): the kinds, what each number counts, the toggle, the `[PERF]` line |
| `p04b-report.md` | P04-B (the converter's racers, sound, front end; `srconv all` = the whole game): done 2026-11-22 |
| `p09-report.md` | P09 (the look: time of day, weather, water, effects): done 2026-11-20 |
| `p10-report.md` | P10 (audio: SPU effects, CD audio music, the replay commentary): engineering done 2026-11-20; the listening and the reserve answer are the user's |
| `p11-report.md` | P11 (the front end: logos, menus, results, credits, five languages; the overlay; boot load times): done 2026-11-21 |
| `p08-report.md` | P08 (first playable race): done 2026-11-19 |
| `look.md` | the race's look on the console (P09): each PC effect, its PS1 treatment, the numbers against the reference |
| `sfx-banks.md` | the effects in SPU RAM (P10): slot census, sizes, the rate list, the SPU RAM map |
| `music-map.md` | the music map (P10): CD tracks 2–21, which screen plays which, once / loop, the logs' events |
| `screens.md` | the front end (P11): every screen, its pages, 3D, inputs, music, flow; the menu logs; the overlay boundary |
| `ui-layout.md` | the front end's pages and scenes (P11): the UI packs per language, depths, the tint page, pictures, VRAM homes, the converter's checks |
| `hud-layout.md` | the race HUD on the console: pages, the ICON01 atlas, the fade iris (P08 WP5/WP6) |
| `asset-format.md` | the packs `srconv` writes (format 9) |
| `renderer.md` | the world renderer (P05) |
