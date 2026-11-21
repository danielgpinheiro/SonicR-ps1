# Controls — the PlayStation pad

Status: P07 proposal (2026-11-18), easy to change: one table in `source/ps1/game/game_glue.cpp` (`sr_consolePadBits`).
Scope: pad 1 as player 1; the second player and analog sticks come with 2P (late phase).

The game reads ten actions through its key-mapping table (`g_keyMappingData`, the PC's configurable keys). The
console turns pad 1's buttons into those actions, then into the keys the table names (`fill_keys` in
`source/ps1/game/platform_ps1.c`, the oracle's `fill_keys` with the pad in place of the input script). The game's own
key-remapping screen therefore changes nothing on the console: button *a* sets the key of action *a* and the game
reads action *a* through the same entry, so a remap only renames both sides. P11 WP5 therefore draws Set Keys 1 / 2
and Set Joystick empty and makes them inert (`screen_misc.c`, `SONICR_PS1_CONSOLE`, as the Dreamcast port does with
"Exit to Windows"). View Keys shows the pad (`docs/ps1/ui-layout.md` "Pad glyphs"). On the PC, those pages are left
only with ESC, which a pad does not have; on the console Circle is ESC (`platform_ps1.c` `fill_keys`). No input log
enters them, because the oracle cannot leave them either.

| Button | Action (`PAD_*`) | In a race | In menus |
|---|---|---|---|
| D-pad | `UP` `DOWN` `LEFT` `RIGHT` | steer | move the cursor |
| Cross | `JUMP` | jump | — |
| Square | `ACCEL` | accelerate | back (the PC's accelerate key also backs out) |
| L1 / R1 | `DRIFTL` / `DRIFTR` | drift left / right | — |
| Triangle | `CAMERA` | next camera | — |
| Start | `START` | pause | confirm / start |
| Circle | the PC's ESC key (P11 WP5), no action | — | leaves the Controls page's View Keys |

Notes:
- No pad, or a disconnected one, gives no buttons (bit 31 of `g_srPad`).
- The test kind (`GAME=1 TEST=1`) ignores the pad: pads come from the input log on the disc (`docs/ps1/harness.md`
  §P07).
- Circle is the PC's ESC (P11 WP5), which only the remap pages and the network screens read. Still open for the user:
  Circle = back, Cross = confirm in menus (the game confirms with Jump and the PC's Enter key, `START` here).
