/* P08 WP4: race objects on the console (game/objects.c, render/objects.cpp). */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { SR_PAGE_MISC00 = 0, SR_PAGE_MISC01, SR_PAGE_COUNT };
enum { SR_BLEND_NONE = 0, SR_BLEND_HALF = 1, SR_BLEND_ADD = 2 };

/* A billboard in screen space (320 x 240): rectangle, depth, texels u0..u1 x v0..v1 (inclusive) of a shared page */
struct SrBill {
    int16_t x0, y0, x1, y1;
    int32_t depth; /* camera depth, world units (the ordering bucket) */
    uint8_t u0, v0, u1, v1;
    uint8_t page, blend, pad[2];
};

struct SrObjStats {
    uint32_t rings, chasers, effects, effectsOtherPage;
};

/* the billboards to draw this frame -> count (at most max); farDepth8 = far in world units */
int sr_objectsFrame(struct SrBill *out, int max, int farDepth8, struct SrObjStats *st);

#ifdef __cplusplus
}
#endif
