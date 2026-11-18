/* P08 WP4: race objects on the console (game/objects.c, render/objects.cpp). */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

struct SrRing {
    int16_t x0, y0, x1, y1; /* screen rectangle, 320 x 240 */
    int32_t depth;          /* camera depth, world units */
};

/* the rings to draw this frame -> count (at most max); farDepth8 = far in world units */
int sr_ringsFrame(struct SrRing *out, int max, int farDepth8);
int sr_ringFrame(void);

#ifdef __cplusplus
}
#endif
