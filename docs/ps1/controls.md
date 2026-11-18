# Controls — the PlayStation pad

Status: P07 proposal (2026-11-18), easy to change: one table in `source/ps1/game/game_glue.cpp` (`sr_consolePadBits`).
Scope: pad 1 as player 1; the second player and analog sticks come with 2P (late phase).

The game reads ten actions through its key-mapping table (`g_keyMappingData`, the PC's configurable keys). The
console turns pad 1's buttons into those actions, then into the keys the table names (`fill_keys` in
`source/ps1/game/platform_ps1.c`, the oracle's `fill_keys` with the pad in place of the input script). The game's own
key-remapping screen therefore still works: it changes which key an action is, not which button.

| Button | Action (`PAD_*`) | In a race | In menus |
|---|---|---|---|
| D-pad | `UP` `DOWN` `LEFT` `RIGHT` | steer | move the cursor |
| Cross | `JUMP` | jump | — |
| Square | `ACCEL` | accelerate | back (the PC's accelerate key also backs out) |
| L1 / R1 | `DRIFTL` / `DRIFTR` | drift left / right | — |
| Triangle | `CAMERA` | next camera | — |
| Start | `START` | pause | confirm / start |

Notes:
- No pad, or a disconnected one, gives no buttons (bit 31 of `g_srPad`).
- The test kind (`GAME=1 TEST=1`) ignores the pad: pads come from the input log on the disc (`docs/ps1/harness.md`
  §P07).
- Open for the user: Circle is unused (a common choice is Circle = back, Cross = confirm in menus; the game
  confirms with the PC's Enter key, which is `START` here).
