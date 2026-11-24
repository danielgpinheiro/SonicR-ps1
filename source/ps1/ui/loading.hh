/*
 * P12b WP3 (plan D39): the loading icon, the spinning Sonic R emblem (fan art by chrispypixels, credited in the
 * README), drawn in the bottom-right corner of the load frames once a load has lasted a quarter of a second. Its
 * frames are in the EXE (gen/srloadicon.h, tools/ps1/loadicon.py); it keeps no VRAM, heap or arena.
 *
 * Each frame the chain uploads that frame's texels and CLUT to a spot of the drawn buffer (its top-left 32 x 36
 * pixels), draws the sprite, and restores the spot: black on a black frame (a course load), a copy from the displayed
 * buffer on a frozen frame (render/front.cpp drawFrozen: the menu's picture while its pages change). A frozen frame
 * copies the displayed picture, which carries the last icon: the icon's rectangle is first put back from the clean
 * picture, read once (GP0 C0h) from the displayed buffer before the first icon of the frozen run and kept in the tail
 * of the scene's primitive buffer 0, which a frozen or black frame does not use.
 *
 * Menu frames that redraw (drawFront) and race frames get no icon (and forget the clean picture).
 */
#pragma once

#include <stdint.h>

#include <psyqo/fragments.hh>

namespace sr {

enum LoadFrame : int { kLoadMenu = 0, kLoadFrozen = 1, kLoadBlack = 2 };

constexpr unsigned kLoadIconStashWords = 48 / 2 * 36; /* the icon's rectangle, 16-bit pixels */
constexpr unsigned kLoadIconWords = 1720;             /* the chain at its longest (counted in loading.cpp) */
constexpr unsigned kLoadIconShowAt = 15;              /* vertical blanks: a quarter of a second */

/* One load frame: links the icon's commands at the tail of `bucket` (the table's nearest bucket, m_table[1], whose
 * list ends at `end`, m_table[0]), so after the frame's own picture, from `prims` (room words). `t` = vertical blanks
 * since the load began, 0 = no load; `frame` = the scene's frame number (a gap means a race frame came between: the
 * clean picture is forgotten); `stash` = kLoadIconStashWords words no frozen or black frame chains from. Returns the
 * words used. */
unsigned loadIconFrame(psyqo::Fragments::ChainEntry &bucket, const psyqo::Fragments::ChainEntry &end, uint32_t *prims,
                       unsigned room, unsigned parity, uint32_t t, LoadFrame kind, uint32_t frame, uint32_t *stash);

}  // namespace sr
