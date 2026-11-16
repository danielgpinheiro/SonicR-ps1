/*
 * Byte offsets of the world renderer's frame context (world.cpp `Ctx`) used by the assembly face loops (hot.S).
 * world.cpp checks every one with static_assert, so a change to Ctx that moves them fails the build.
 */
#pragma once

#define HOT_NEARSZ 128 /* world.cpp kNearSz */

#define CX_FAR4 0
#define CX_OT 4
#define CX_OTLAST 8
#define CX_PRIMS 12
#define CX_USED 16
#define CX_BIAS 24
#define CX_AFFINEZ 28
#define CX_FACES 32
#define CX_FLAT 36
#define CX_BACK 40
#define CX_FAR 44
#define CX_GRIDTILES 72
#define CX_VERTS 76
#define CX_FOG0 100
#define CX_FOG1 104
#define CX_FOGK 108
#define CX_FADEZ 112
#define CX_OUTZ 116
#define CX_FLATZ 120
#define CX_FOGGED 148
#define CX_XY 156
#define CX_Z 160
#define CX_TMP 164
#define CX_EASY 152
