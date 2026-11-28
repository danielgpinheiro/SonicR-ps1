# P15 two-player split screen: the cut

Status: done 2026-11-27 (fully autonomous; the cut is the brief's second exit; brief
`docs/ports/sonic-r/execution/p15-split-screen.md`, study [split-screen.md](split-screen.md), decision D58 in
`docs/ports/sonic-r/77-sonic-r-ps1-port-plan.md`).

## Why the phase closes on its second exit

WP1's measurement (from P05c's far ladder and P12's course frames; the full table in
[split-screen.md](split-screen.md)):

| Part, Resort Island (the lightest course) | Median / 95th lines |
|---|---|
| one view at the Dreamcast's split far (0.7 × the single-player 60 % = 42 %) | ~240 / ~330 |
| two views | ~480 / ~660 |
| the frame's non-world work, once (logic 144, sound, HUD, racers; P12's 630 − the 308-line world) | ~322 |
| **the split frame** | **~950 / ~1,130** against the **526**-line 30 fps budget |

The nearest lower bound without any logic (`2 × 240 + 322`) is 802 — still 1.5× the frame. The far distance that
would fit, 10–15 %, is a sixth of D18's level 2 and below the 50 % the user reserved as the *last* step: it would
not be Sonic R's look. The ladder's measured steps (flat textures nearer, no weather in split screen) are worth
6–70 lines (P05 report), not 300–400.

RAM is a second, independent stop: the second view needs its own ordering table and its own primitives in flight (a
submitted chain is read by the GPU while the next frame is built), about **86 KiB** of the 143.6 KiB P14 left
(7.0 % → ~2.8 %, under D31's ~7 % floor).

The Dreamcast port is the reference for the reverse: at 0.7× far it needed a 200 MHz SH4 with a PowerVR to hold
30 fps, and its author's note says 1/2 far "was locked at 30 fps but unplayable".

## What ships

| Change | Where | Evidence |
|---|---|---|
| The VS lobby says the mode is not in this build, in the game's five languages, on the card font | `ui/overlay.c` raises `sr_frontVs` for `MultiPlayerScreen`'s whole call; `demo.cpp` draws `ui/card.cpp`'s `sr_cardVsDraw` over the (frozen or live) menu frame | pictures: English and Spanish (the accents path) in `build/p15-verify/evidence/` |
| The attract's Factory demo (the dataset's only 2P demo: `num_humans` 2 at frames 11,032–14,092) draws its **first** player's view | `gameCamera` re-selects viewport 0 (`SetViewportClipRect(g_viewportConfigArray)`) when `g_numHumans > 1` | picture `attract-factory-p1.png`; the trace is unchanged (draw only) |
| The release keeps pad 1 only — the PC's behaviour with one controller: the lobby counts, the second human cannot join, it returns | unchanged (`sr_consolePadBits`, `platform_poll_gamepads`) | `menu_vs` = the oracle on the test build (scripted pads join; the mode's screens are the original's), `menu_tour` = the oracle (it enters the lobby and backs) |
| No split rendering in any kind | — | no code draws two views |

The game's 2P screens, their menu logic and the `menu_vs` log stay: they are the original's, the oracle and the twin
run them, and removing them would re-bless two reference logs for nothing. The cut is visible where it matters (the
lobby says so) and cannot half-work (no 2P race can start on hardware).

## The bug found on the way

The notice is primitives in the frame's ordering table. Two details that cost a hang each when wrong:
`demo.cpp` did not advance the primitive count past the notice, so the loading icon's tail wrote over the notice's
packets and the GPU's chain stalled (`menu_tour`/`menu_vs` stopped with 0 trace rows and the last frame on the VS
item); and the black bar must be appended **after** the glyphs, because the chain draws the newest primitive first.
Both fixed; the notice's picture above is the proof, and the two logs pass.

## Verification

| Check | Result |
|---|---|
| WP1's measurement | the table above; [split-screen.md](split-screen.md) |
| The notice | English and Spanish pictures (`build/p15-verify/evidence/vs-notice-en.png`, `vs-notice-es.png`), the lobby with `KEYS 1` / `KEYS 2` |
| The demo | `attract-factory-p1.png` at trace row 4,600 (frames ~11,900) |
| No regressions | all 37 logs PASS on DuckStation with the new build (`build/p15-verify/reg`), `menu_tour` (888 rows, 116 sound lines, menu 14) and `menu_vs` (908 rows, 82, menu 7) included |
| Memory | game kind: room **398.3 KiB** unchanged (the notice lives in `FRONT.OVL`: 97.6 → **98.1 KiB**, +0.5); reserve 7.0 % / 9.2 % |
| Release build | `make dist` = `329479591e53b75d…`; gametest/gamedbg build and pass the overlay boundary check (`ovlgraph`: 25 jumps, all from stubs) |
| The DEV disc | `gamedbg` image `6a1a005382bca808…` at `~/Files/Sonic R PS1 DEV (6a1a0053)/`; SCPH-101 at 23,910 vertical blanks: 19/19 boot checks, 0 fail, no CRC/stack/guard fault, the attract race (the no-card warning's 1-vblank last-frame sample is the known flake, the P14 report's rule) |

## What P15 leaves

- **The user wants the split screen back later (2026-11-27)**: the cut holds until then; the three decisions it needs
  (the per-view far, the ~86 KiB of RAM above D31's floor, the frame's growth) are written in
  [split-screen.md](split-screen.md) § To re-open, with the reusable pieces listed.
- The 30 fps speed work is P16's (D33); the split screen's numbers are here if the look decisions (D17/D18) and the
  RAM floor (D31) are ever re-opened: the mode needs a 10–15 % far and ~86 KiB of RAM before it can be built, i.e.
  three user decisions, not a port task.
- Nothing in single player moved: same room, same frames, same logs.
