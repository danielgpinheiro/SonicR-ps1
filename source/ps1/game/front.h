/* P11 WP2: the front end's 2D layer on the console (game/front.c, render/front.cpp; docs/ps1/ui-layout.md). */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* one primitive of a menu frame, at 320 x 240 */
enum { SR_FP_SPRITE, SR_FP_QUAD, SR_FP_FLAT };          /* kind */
enum { SR_FB_OPAQUE, SR_FB_HALF, SR_FB_ADD, SR_FB_QUARTER }; /* GPU blend: none, B/2 + F/2, B + F, B + F/4 */
struct SrFrontPrim {
    uint32_t colour;    /* BGR (0x808080 = the texel as it is), the kind in bits 24-25, the blend in bits 26-27 */
    uint16_t tpage;     /* GP0 page attribute (the blend mode bits are filled in by the scene) */
    uint16_t clut;
    int16_t x[4], y[4]; /* sprite: x[0], y[0] and the size in x[1], y[1]; quad / flat: corners in the GPU's order */
    uint8_t u[4], v[4]; /* sprite: u[0], v[0] */
};
#define SR_FP_WORD(bgr, kind, blend) ((uint32_t)(bgr) | (uint32_t)(kind) << 24 | (uint32_t)(blend) << 26)

#define SR_FRONT_PRIMS 256
/* the menu frame's primitives; the last present's order far to near (g_srFrontCount of them), which the scene draws
 * on every frame that is not a race frame; primitives added since the present (a frame being built: the scene shows
 * the frozen picture) */
extern struct SrFrontPrim *g_srFront;   /* in the course arena between races (game/front.c); null in a race */
extern uint8_t *g_srFrontOrder;
extern int g_srFrontCount;
extern volatile int g_srFrontBuilding;
/* set by a VRAM upload since the last present: the pages under the presented frame may have changed, so the scene
 * shows the displayed picture again (a copy) instead of drawing the list */
extern volatile uint32_t g_srFrontFrozen;
/* presents, primitives the list could not hold, quads whose page the console does not hold (cumulative) */
extern volatile uint32_t g_srFrontStats[3];
extern int g_srUiLang; /* 0..4: ENG FRE GER ITA SPA (WP6) */

/* hud.c's hooks: a page loaded (LoadTPageRGB's file); a game page's console page (0: not a front page); a quad
 * drawn outside the race HUD (console pixels, the console page, the game's depth bits and ARGB); an iris quad */
void sr_frontPageLoaded(int tpage, const char *filename);
int sr_frontMap(int tpage, uint16_t *tp, uint16_t *clut);
void sr_frontAdd(int x0, int y0, int x1, int y1, int depth, uint16_t tp, uint16_t clut, int u, int v, int w, int h,
                 unsigned int color);
void sr_frontIris(const int16_t *x, const int16_t *y);
/* game_loop.c TintBackgroundTPage under SR_NODRAW: the tint page's CLUT from the game's ramp */
void sr_frontTint(int r, int g, int b);
/* the course load starts (sr_course.c): the race's pages follow */
void sr_frontRaceLoad(void);
/* the shared game code's present (FlipD3D) */
void sr_frontPresent(void);
/* logo_render.c: the 640 x 480 picture (SetTitleTextureFile + LoadTitleTextureD3D), drawn by RenderLogoQuads */
void sr_frontPictureLoad(const char *filename, int tbase);
void sr_frontPictureDraw(void);
/* zeroed scratch in the front end's memory, valid until the next course load (screen_misc.c CreditsScreen) */
void *sr_frontScratch(unsigned int bytes);

#ifdef __cplusplus
}
#endif
