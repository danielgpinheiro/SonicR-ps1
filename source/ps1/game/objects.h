/* P08 WP4: race objects on the console (game/objects.c, render/objects.cpp). */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum { SR_PAGE_MISC00 = 0, SR_PAGE_MISC01, SR_PAGE_HUD, SR_PAGE_COURSE, SR_PAGE_PLAYER00, SR_PAGE_COUNT };
/* HUD: the HUD atlas (4-bit, clut); COURSE (P12 WP2): a course page's frame in the course atlas, tpage and clut given */
enum { SR_BLEND_NONE = 0, SR_BLEND_HALF = 1, SR_BLEND_ADD = 2, SR_BLEND_HALF2X = 3, SR_BLEND_GRAD = 4, SR_BLEND_GOURAUD = 5,
       SR_BLEND_LIT = 6 };
/* HALF2X: half, texel x 2. GRAD (P12d, plan D45): the speed-pad ribbon, an untextured half-blended Gouraud quad from
 * the strips' corner colours (sky_gradient.c g_srTrailGrad); u0 = the strip (0-7), the other UV fields unused.
 * GOURAUD (P12 WP3): an opaque untextured Gouraud quad, its corners' GPU colours g_srGradRgb[u0][0..3] (GPU order) */
#define SR_GRAD_PIECES 8
extern uint32_t g_srGradRgb[SR_GRAD_PIECES][4];
/* LIT (P13 WP4, plan D34): a textured Gouraud quad, opaque, its corners' GPU colours g_srLitRgb[clut][0..3] (GPU
 * order): the Balloon mode's balloons (RenderBalloonModelForRace, lit, ADD_SIGNED on the PC) on PLAYER00 */
#define SR_LIT_QUADS 96 /* race_ta_balloon: at most 52 faces in a frame */
extern uint32_t g_srLitRgb[SR_LIT_QUADS][4];

/* A textured quad in screen space (320 x 240): corners in the GPU's order (top left, top right, bottom left,
 * bottom right of the texel rectangle u0..u1 x v0..v1, inclusive) of a shared page */
struct SrQuad {
    int16_t x[4], y[4];
    int32_t depth; /* camera depth, world units (the ordering bucket) */
    uint8_t u0, v0, u1, v1;
    uint8_t page, blend;
    uint16_t clut;  /* SR_PAGE_HUD, SR_PAGE_COURSE: the CLUT attribute */
    uint16_t tpage; /* SR_PAGE_COURSE: the texpage attribute (the frame's TexRef) */
};

struct SrObjStats {
    uint32_t rings, chasers, effects, effectsOtherPage, footprints, pickupShadows, racerShadows, splashes, precip;
    uint32_t charSprites, items, shields, trails; /* P09 WP5: the racers' attached sprites */
    uint32_t coursePage, movingShadows; /* P12 WP2: particles drawn from a course page, Factory's emerald shadows */
    uint32_t movingShadowSize;          /* P12 WP2: the widest of them this frame, pixels */
    uint32_t gradPieces;                /* P12 WP3: pieces of the gradient faces drawn (Regal Ruin's start-line flags) */
    uint32_t balloons, balloonQuads, balloonShadows, balloonDropped; /* P13 WP4: balloons and their faces drawn,
                                         * their ground shadows, faces past SR_LIT_QUADS or the buffer */
};

/* the quads to draw this frame -> count (at most max); farDepth8 = far in world units */
int sr_objectsFrame(struct SrQuad *out, int max, int farDepth8, struct SrObjStats *st);
/* P15b WP2/WP4: per-view variant with viewport index, half-screen cull bounds, precip step (1/2) and near-only shadow switch. */
int sr_objectsFrameView(struct SrQuad *out, int max, int farDepth8, struct SrObjStats *st, int vp, int halfW, int halfH,
                        int precipStep, int nearShadows);

#ifdef __cplusplus
}
#endif
