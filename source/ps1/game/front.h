/* P11 WP2: the front end's 2D layer on the console (game/front.c, render/front.cpp; docs/ps1/ui-layout.md). */
#pragma once
#include "game/envmap.h"
#include "game/racers.h"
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
/* per primitive (by index): its ordering-table bucket, the depth / 2 (the game's depth units: a model vertex's projZ
 * and a quad's float depth are both divided by the far clip, so one table orders both as the PC's z-buffer does) */
extern uint16_t *g_srFrontZ;

/* P11 WP3: a menu model (Draw3DModelD3D: a decoration of the front end's scene pack, FRONT.PAK or TITLE.PAK) for the
 * scene's GTE: rows of the rotation already in the GTE's form (Y flipped, the X scale and the game's scale divisor
 * folded in), the translation, the projection; faces go into the menu frame's ordering table by depth */
struct SrFrontModel {
    const void *v, *f, *t;   /* SrVertex[nv], SrDecoFace[nf], the pack's SrTexRef[] */
    uint16_t nv, nf;
    int16_t r[9];
    int16_t emerald;         /* Radiant Emerald's moving colours (Draw3DModelD3D's track 5 rule) */
    int32_t tr[3];
    int32_t h, ofx, ofy;     /* H; the screen centre (16.16) */
    int32_t far;             /* the far clip (projZ) */
    int32_t tint[3];         /* g_colorTint* (13-bit fixed), 0 when off */
    int32_t em[3];           /* emerald: the sine offsets, added to each vertex's file position; else the scene's
                              * load tint (TintTrackGourauds: s + 1 a channel, added to the byte before the clamp) */
};
#define SR_FRONT_MODELS 24
extern struct SrFrontModel *g_srFrontModels;
extern int g_srFrontModelCount;         /* the last present's */
extern volatile int g_srFrontModelsBuilding;
extern uint8_t *g_srFront3d;            /* the scene's transform scratch (SR_FRONT_3D_BYTES, in the claimed arena) */
#define SR_FRONT_3D_VERTS 512
#define SR_FRONT_3D_BYTES ((SR_FRONT_3D_VERTS + 3) * 9 + SR_FRONT_3D_VERTS * 4)
/* set by a VRAM upload since the last present: the pages under the presented frame may have changed, so the scene
 * shows the displayed picture again (a copy) instead of drawing the list */
extern volatile uint32_t g_srFrontFrozen;
/* presents, primitives the list could not hold, quads whose page the console does not hold, models not drawn (no
 * scene pack, list full), model faces drawn, models recorded (cumulative) */
extern volatile uint32_t g_srFrontStats[6];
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
/* track_geometry.c LoadTrack3File (a front-end scene, TITLES3.BIN / OPTION3.BIN): its pack into the claimed arena */
void sr_frontSceneLoad(const char *filename);
/* the scene's TintTrackGourauds (sr_courseTint with no course pack): kept, applied as each model is drawn */
void sr_frontSceneTint(int r, int g, int b);
/* sr_course.c: SHR.PAK (the racer pages among it) is in VRAM */
void sr_frontPlayersInVram(void);
/* the title's env-mapped "R" of the last present (game/envmap.h), and its page / CLUT words (EMSONICR) */
extern struct SrEnvCall g_srFrontEnv;
extern uint16_t g_srFrontEnvTex[2];
/* the title's "PRESS START BUTTON" (title_render.c RenderTitleLogo): one Gouraud textured quad of page 0's bottom rows
 * (u 0..223, v 200..255), the corners halved in the GPU's order, the colours halved (128 = the texel), the bucket of
 * its mean depth */
struct SrFrontLogo {
    int active;
    uint16_t tpage, clut;
    int16_t x[4], y[4];
    uint8_t u[4], v[4];
    uint32_t bgr[4];
    unsigned bucket;
};
extern struct SrFrontLogo g_srFrontLogo;

/* RenderCharacterOnPodium (character select, results): racers in the racers' GTE form (game/racers.h), each limb's
 * rotation and translation in the menu models' projection (X scaled, Y flipped: g_srFrontPodiumProj = H, OFX, OFY),
 * SZ = 16 x the PC's depth. In the course arena after the 3D scratch. */
#define SR_FRONT_PODIUMS 4
extern struct SrRacerDraw *g_srFrontPodium;
extern int g_srFrontPodiumCount;
extern volatile int g_srFrontPodiumBuilding;
extern int32_t g_srFrontPodiumProj[3];
void sr_frontSceneTint(int r, int g, int b);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
static_assert(sizeof(SrFrontModel) == 88, "SrFrontModel");
#else
_Static_assert(sizeof(struct SrFrontModel) == 88, "SrFrontModel");
#endif
