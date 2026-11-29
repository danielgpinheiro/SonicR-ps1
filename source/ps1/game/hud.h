/* P08 WP5: the race HUD on the console (game/hud.c, render/hud.cpp; docs/ps1/hud-layout.md). */
#pragma once
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* one DrawTexturedQuad call, mapped: screen rectangle at 320 x 240, GP0 page / CLUT attributes, texels in that page */
struct SrHudQuad {
    int16_t x0, y0, x1, y1;   /* x1 / y1 exclusive */
    uint16_t tpage, clut;
    uint8_t u, v;
    uint16_t w, h;            /* texels (256 fits) */
    uint32_t colour;          /* BGR, 0x808080 = the texel as it is */
    int32_t depth;            /* the game's float depth bits (positive: larger = farther) */
};

#define SR_HUD_QUADS 96
extern struct SrHudQuad g_srHudQuads[SR_HUD_QUADS];
extern int g_srHudCount;
/* quads the HUD asked for and the console cannot draw (a page or a rectangle the atlas does not hold) */
extern uint32_t g_srHudMiss;

/* the fade iris (fade_overlay.c RenderFadeOverlay): 32 black quads at most, corners in the GPU's order, 320 x 240 */
struct SrIrisQuad {
    int16_t x[4], y[4];
};
#define SR_IRIS_QUADS 32
extern struct SrIrisQuad g_srIris[SR_IRIS_QUADS];
extern int g_srIrisCount;

/* the HUD of this frame (RenderHUD's DrawTimerAndStatus, then DrawPauseOverlay, then RenderFadeOverlay while
 * g_fadeLevel < 0; draw only) -> g_srHudQuads, sorted far to near (stable), and g_srIris; returns the number of
 * both (single player). */
int sr_hudFrame(void);
/* P15b WP2: two-player split HUD: per-viewport status/timer (sets viewport vp, sets g_srEnvR for vp == 0), and
 * full-screen overlays (sets slot 4, DrawPauseOverlay + RenderFadeOverlay). */
int sr_hudView(int vp);
int sr_hudOverlay(void);

#ifdef __cplusplus
}
#endif
