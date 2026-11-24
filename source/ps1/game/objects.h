/* P08 WP4: race objects on the console (game/objects.c, render/objects.cpp). */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { SR_PAGE_MISC00 = 0, SR_PAGE_MISC01, SR_PAGE_HUD, SR_PAGE_COUNT }; /* HUD: the HUD atlas (4-bit, clut) */
enum { SR_BLEND_NONE = 0, SR_BLEND_HALF = 1, SR_BLEND_ADD = 2, SR_BLEND_HALF2X = 3, SR_BLEND_GRAD = 4 };
/* HALF2X: half, texel x 2. GRAD (P12d, plan D45): the speed-pad ribbon, an untextured half-blended Gouraud quad from
 * the strips' corner colours (sky_gradient.c g_srTrailGrad); u0 = the strip (0-7), the other UV fields unused */

/* A textured quad in screen space (320 x 240): corners in the GPU's order (top left, top right, bottom left,
 * bottom right of the texel rectangle u0..u1 x v0..v1, inclusive) of a shared page */
struct SrQuad {
    int16_t x[4], y[4];
    int32_t depth; /* camera depth, world units (the ordering bucket) */
    uint8_t u0, v0, u1, v1;
    uint8_t page, blend;
    uint16_t clut; /* SR_PAGE_HUD: its region's CLUT attribute */
};

struct SrObjStats {
    uint32_t rings, chasers, effects, effectsOtherPage, footprints, pickupShadows, racerShadows, splashes, precip;
    uint32_t charSprites, items, shields, trails; /* P09 WP5: the racers' attached sprites */
};

/* the quads to draw this frame -> count (at most max); farDepth8 = far in world units */
int sr_objectsFrame(struct SrQuad *out, int max, int farDepth8, struct SrObjStats *st);

#ifdef __cplusplus
}
#endif
