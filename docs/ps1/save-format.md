# Sonic R memory card

Status: P14 done 2026-11-27; WP0 measured on PCSX-Redux and DuckStation SCPH-101 (2026-11-26), the
implemented scheme below is what shipped.

The Dreamcast device in `source/dc/src/save_vmu.c` collects the game's file writes on close. The PS1 names below come from the P14 brief. Each file has its own BIOS title and uses the Sonic R icon.

| Game path | Card file | BIOS title | Contents and access |
|---|---|---|---|
| `SAVE/R01.SAV` through `SAVE/R10.SAV` | `BAHBRW-00009SAVE` | Sonic R Save Data | Manual save and load. Ten occupancy bytes followed by ten 2,216-byte slots in slot order, 22,170 bytes before compression. One slot is the 554-word game save block, including progress and records. Writing a slot preserves the other nine. |
| `SONICR.INF` | `BAHBRW-00009OPT` | Sonic R Options | 160 bytes. Read by `LoadGameSettings`, written by `SaveGameSettings` from the menu and shutdown paths. |
| `JOYSTICK.INF` | `BAHBRW-00009PAD` | Sonic R Pad Config | Four 282-byte pad records, 1,128 bytes total on Dreamcast. Each has 260 name bytes and eleven 16-bit configuration values. Read by `LoadJoystickConfig` and written by `SavePadTypesImpl`. The shared writer guards the desktop extension with `#ifndef SONICR_DC`, so the console build needs an explicit choice here to match the VMU bytes. |
| `GHOST/G<NN>.GHO` | `BAHBRW-00009GHO` | Sonic R Ghosts | Time Attack reads times and loads the selected ghost for playback. A new record writes total time, best lap and frame count (three little-endian 32-bit words), followed by one 16-bit input per frame. Slot index is direction × 5 + course. |

The VMU payload begins with two little-endian 32-bit words, the original byte count and storage mode. The writer keeps the LZFX body only when compression reduces its size. The ghost bundle starts with the four bytes `1GHO`, a 32-bit next sequence number and ten pairs of 32-bit length and sequence. Bodies follow in slot order. The P14 budget is 20,480 bytes and eviction uses the oldest sequence. The PS1 design calls for independently compressed ghost bodies to bound race-time decompression memory.

## Replacement and interruption

At the workspace SDK pin, `psyqo/src/memory-card-filesystem.cpp` (`Op::WriteFile`) makes the old file's blocks available for the new chain. Under space pressure its data writes can overwrite the live payload. Even when the two chains are disjoint, the directory commit deletes the old entries before publishing the new head. Losing power in that interval can leave neither generation accessible by name. The CRC detects damaged bytes and cannot restore them.

**Implemented (D55):** each card file has two generations, its name and the same name with a trailing `2`, and a
20-byte `SRMC` header (magic, version, kind, generation, length, CRC-32). The writer fills the generation that is
not the newest, reads it back through the filesystem as an independent verify, then deletes the predecessor (so
one complete replacement of spare blocks is the requirement); a failed verify or a pulled card leaves the newest
generation whole. The boot reads both names, keeps the highest generation whose name, kind, length and CRC check
out, and treats a damaged one as absent. If the card has no space for the successor, nothing is written and the
old file stays.

## WP0 measurements

Ten occupied slots taken in order from the host reference outputs for race_course1 through race_course5, gp_tokens, race_ta_reverse, race_ta_balloon, race_ta_tag and ta_ghost compress to 1,802 bytes with LZFX_HLOG=10. All 22,170 original bytes compare equal after decompression. Allow three blocks for the initial SAVE, OPT and PAD files. Actual write allocation must use the actual compressed length.

| Three-lap Time Attack | Raw ghost bytes including times and count | LZFX bytes |
|---|---:|---:|
| Resort Island | 6,342 | 1,472 |
| Radical City | 9,898 | 2,112 |
| Regal Ruin | 11,276 | 1,560 |
| Reactive Factory | 7,524 | 1,406 |
| Radiant Emerald | 10,172 | 2,333 |

The oracle drove the Normal Time Attack menu script for each course with autopilot on racer 2's line, using the game's unlock switch for course 5. The encoder output for every recording decoded to the original bytes.

The gametest disc enables a write timing probe only when SRTEST/CARDTIME.TXT is present. On a freshly formatted image it wrote a single block (7,936 payload bytes plus the BIOS title and one icon frame). Both stock PCSX-Redux and DuckStation SCPH-101 reported OK and **128 NTSC vertical blanks** (about 2.14 seconds) from writeFile to its callback, including directory work. Both images contained BAHBRW-00009TEST afterwards. This excludes application-level readback and replacement costs.
