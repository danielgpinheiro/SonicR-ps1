/*
 * P08 WP5: the race HUD on the console. hud_full.c's 2D layout (DrawTimerAndStatus and what it calls) and
 * pause_menu.c's DrawPauseOverlay run for the console as they are, without hud_full.c's state writes
 * (SONICR_PS1_CONSOLE: SrFrameLogic makes them, frame_logic.c), called from the scene after the fiber has yielded, as
 * RenderHUD calls them (outside demos). Their one drawing call, DrawTexturedQuad, lands here: the game's 640 x 480
 * rectangle halved, its page mapped to the console's (docs/ps1/hud-layout.md): ICON00 and MISC00 as they are (shared
 * pages), the ICON01 composite through the HUD atlas's regions (gen/srhud.h). render/hud.cpp draws the list.
 * Test kind: g_srHudCensus records every distinct (page file, texel rectangle) the HUD asks for.
 */
#include <string.h>

#include "game/hud.h"
#include "game/front.h"
#include "game/envmap.h"
#define SR_HUD_DEFINE
#include "gen/srhud.h"
#include "sonicr_types.h"
#include "sonicr_globals.h"
#include "sonicr_functions.h"

struct SrHudQuad g_srHudQuads[SR_HUD_QUADS];
int g_srHudCount;

uint32_t g_srHudMiss;

/* what each texture page holds, from the file texture.c's LoadTPageRGB loaded into it (no-draw build) */
enum { HUD_PAGE_NONE, HUD_PAGE_ICON00, HUD_PAGE_ICON01, HUD_PAGE_MISC00 };
static uint8_t s_pageKind[64];
#ifdef SONICR_ORACLE
const char *g_srTpageFile[64];
#endif
void sr_tpageLoaded(int tpage, const char *filename)
{
    if (tpage < 0 || tpage >= 64) return;
#ifdef SONICR_ORACLE
    g_srTpageFile[tpage] = filename;
#endif
    const char *b = strrchr(filename, '/');
    b = b ? b + 1 : filename;
    s_pageKind[tpage] = !strcmp(b, "ICON00.RAW") ? HUD_PAGE_ICON00
                        : !strcmp(b, "ICON01.RAW") ? HUD_PAGE_ICON01
                        : !strcmp(b, "MISC00.RAW") ? HUD_PAGE_MISC00 : HUD_PAGE_NONE;
    sr_frontPageLoaded(tpage, filename); /* P11: the front end's pages (game/front.c) */
}

/* P11: inside sr_hudFrame (the race HUD, from the scene); outside it the screens draw on the fiber (front.c) */
static int s_hudFrame;

#ifdef SONICR_ORACLE /* the test kind */
extern volatile uint32_t g_srPaced; /* testmode.c: a paced (measurement) run leaves the census out */
/* the page's file name (pointer), then uvX << 24 | uvY << 16 | (uvW & 0xff) << 8 | (uvH & 0xff) */
volatile uint32_t g_srHudCensus[2 * 192];
static int s_inHud;
volatile uint32_t g_srHudCensusN;
static void census(int tpage, int u, int v, int w, int h)
{
    const uint32_t a = (uint32_t)(uintptr_t)(tpage >= 0 && tpage < 64 ? g_srTpageFile[tpage] : 0);
    const uint32_t b = (uint32_t)(u & 0xff) << 24 | (uint32_t)(v & 0xff) << 16 | (uint32_t)(w & 0xff) << 8 | (uint32_t)(h & 0xff);
    for (uint32_t i = 0; i < g_srHudCensusN; i++)
        if (g_srHudCensus[2 * i] == a && g_srHudCensus[2 * i + 1] == b) return;
    if (g_srHudCensusN < 192) {
        g_srHudCensus[2 * g_srHudCensusN] = a, g_srHudCensus[2 * g_srHudCensusN + 1] = b;
        g_srHudCensusN++;
    }
}
#endif

/* ICON01's rectangles in the HUD atlas: the first region holding the rectangle -> its CLUT and atlas texel; a frame
 * asks for the same few rectangles again and again, so the answer is kept in a small table by rectangle (exact: the
 * regions never change) */
static int atlasRect(int uvX, int uvY, int uvW, int uvH, uint16_t *cl, int *u, int *v)
{
    static uint32_t s_memoKey[64];
    static uint8_t s_memoIdx[64];
    const uint32_t key = (uint32_t)(uvX & 0xff) << 24 | (uint32_t)(uvY & 0xff) << 16 | (uint32_t)(uvW & 0x1ff) << 7 |
                         (uint32_t)(uvH & 0x7f); /* uvW > 0: never 0 */
    const unsigned slot = (key * 0x9E3779B1u) >> 26;
    const struct SrHudRegion *r, *e = srHudRegions + SR_HUD_NREGIONS;
    if (s_memoKey[slot] == key && uvH < 128) {
        r = srHudRegions + s_memoIdx[slot];
    } else {
        for (r = srHudRegions; r < e; r++) {
            const int rw = r->w ? r->w : 256;
            if (uvX >= r->u && uvX + uvW <= r->u + rw && uvY >= r->v && uvY + uvH <= r->v + r->h) break;
        }
        if (r == e) return 0;
        if (uvH < 128) s_memoKey[slot] = key, s_memoIdx[slot] = (uint8_t)(r - srHudRegions);
    }
    *cl = r->clut, *u = r->au + (uvX - r->u), *v = r->av + (uvY - r->v);
    return 1;
}

void DrawTexturedQuad(int xPos, int yPos, int depth, int width, int height, int tpage, int uvX, int uvY, int uvW,
                      int uvH, unsigned int color)
{
    if (tpage < 0 || tpage >= 64 || g_tpageStateArray[tpage] != 0x04) return;
#ifdef SONICR_ORACLE /* the test kind */
    if (s_inHud && !g_srPaced) census(tpage, uvX, uvY, uvW, uvH);
#endif
    /* render_helpers.c: x = clipLeft + xPos * projScaleX / 512 at 640 x 480 (its clip test against the clip
     * rectangle); the console's screen is half of it */
    const int sx0 = g_clipLeft + (xPos * g_projScaleXCurrent) / 512, sy0 = g_clipTop + (yPos * g_projScaleY) / 512;
    const int sx1 = sx0 + (width * g_projScaleXCurrent) / 512, sy1 = sy0 + (height * g_projScaleY) / 512;
    if (sx1 < g_clipLeft || sx0 > g_clipRight || sy1 < g_clipTop || sy0 > g_clipBottom) return;
    if (!s_hudFrame) { /* P11: a menu frame */
        uint16_t ftp, fcl;
        if (uvW <= 0 || uvH <= 0 || uvW > 256 || uvH > 256 || uvX < 0 || uvY < 0 || uvX + uvW > 256 || uvY + uvH > 256) {
            g_srFrontStats[2] = g_srFrontStats[2] + 1;
            return;
        }
        if (sr_frontMap(tpage, &ftp, &fcl)) {
            sr_frontAdd(sx0 >> 1, sy0 >> 1, sx1 >> 1, sy1 >> 1, depth, ftp, fcl, uvX, uvY, uvW, uvH, color);
            return;
        }
        /* the race's shared pages as they are in VRAM (ICON00, MISC00: results, the pause overlay's glyphs) */
        if (s_pageKind[tpage] == HUD_PAGE_ICON00 || s_pageKind[tpage] == HUD_PAGE_MISC00) {
            const int ic = s_pageKind[tpage] == HUD_PAGE_ICON00;
            sr_frontAdd(sx0 >> 1, sy0 >> 1, sx1 >> 1, sy1 >> 1, depth, ic ? SR_HUD_ICON00_TPAGE : SR_HUD_MISC00_TPAGE,
                        ic ? SR_HUD_ICON00_CLUT : SR_HUD_MISC00_CLUT, uvX, uvY, uvW, uvH, color);
            return;
        }
        /* ICON01's (the results' times, RenderTimeDigits on g_tpageParallax1): the HUD atlas, untouched by the front
         * end's homes (x 960) */
        if (s_pageKind[tpage] == HUD_PAGE_ICON01) {
            uint16_t acl;
            int au, av;
            if (atlasRect(uvX, uvY, uvW, uvH, &acl, &au, &av) && au + uvW <= 256 && av + uvH <= 256) {
                sr_frontAdd(sx0 >> 1, sy0 >> 1, sx1 >> 1, sy1 >> 1, depth, SR_HUD_ATLAS_TPAGE, acl, au, av, uvW, uvH,
                            color);
                return;
            }
        }
        g_srFrontStats[2] = g_srFrontStats[2] + 1;
        return;
    }
    if (uvW <= 0 || uvH <= 0 || uvW > 256 || uvH > 256 || g_srHudCount == SR_HUD_QUADS) {
        g_srHudMiss++;
        return;
    }
    uint16_t tp, cl;
    int u = uvX, v = uvY;
    switch (s_pageKind[tpage]) {
    case HUD_PAGE_ICON00: tp = SR_HUD_ICON00_TPAGE, cl = SR_HUD_ICON00_CLUT; break;
    case HUD_PAGE_MISC00: tp = SR_HUD_MISC00_TPAGE, cl = SR_HUD_MISC00_CLUT; break;
    case HUD_PAGE_ICON01:
        if (!atlasRect(uvX, uvY, uvW, uvH, &cl, &u, &v)) {
            g_srHudMiss++;
            return;
        }
        tp = SR_HUD_ATLAS_TPAGE;
        break;
    default: g_srHudMiss++; return;
    }
    if (u < 0 || v < 0 || u + uvW > 256 || v + uvH > 256) {
        g_srHudMiss++;
        return;
    }
    struct SrHudQuad *q = &g_srHudQuads[g_srHudCount++];
    q->x0 = (int16_t)(sx0 >> 1), q->y0 = (int16_t)(sy0 >> 1), q->x1 = (int16_t)(sx1 >> 1), q->y1 = (int16_t)(sy1 >> 1);
    q->tpage = tp, q->clut = cl, q->u = (uint8_t)u, q->v = (uint8_t)v, q->w = (uint16_t)uvW, q->h = (uint16_t)uvH;
    /* the game's ARGB: modulated in D3D (white = the texel); the GPU's 0x80 = 1.0 */
    q->colour = ((color >> 17) & 0x7f) | ((color >> 9) & 0x7f) << 8 | ((color >> 1) & 0x7f) << 16;
    if ((color & 0xffffff) == 0xffffff) q->colour = 0x808080;
    q->depth = depth;
}

struct SrIrisQuad g_srIris[SR_IRIS_QUADS];
int g_srIrisCount;

/* RenderFadeOverlay's quad: corners inner i, outer i, outer i + 1, inner i + 1 (a ring segment) at 640 x 480 ->
 * the GPU's order (0 1 3 2), halved. The game's outer ring is 2,000 PC pixels from the centre (its sin table is
 * 16384 for 1): 1,000 console pixels, past the GPU's 11-bit coordinates and its 1023 x 511 polygon size. It is
 * pulled to a third around the centre (about 333 pixels, outside the screen's corners at 200 and the open inner
 * ring's 267 x 200): the segments still tile the ring, so the screen shows the same black. */
void sr_irisQuad(int x0, int y0, int x1, int y1, int x2, int y2, int x3, int y3)
{
    if (s_hudFrame && g_srIrisCount >= SR_IRIS_QUADS) return;
    const int cx = g_screenCenterX, cy = g_screenCenterY;
    x1 = cx + (x1 - cx) / 3, y1 = cy + (y1 - cy) / 3, x2 = cx + (x2 - cx) / 3, y2 = cy + (y2 - cy) / 3;
    struct SrIrisQuad menu, *q = s_hudFrame ? &g_srIris[g_srIrisCount++] : &menu;
    q->x[0] = (int16_t)(x0 >> 1), q->y[0] = (int16_t)(y0 >> 1), q->x[1] = (int16_t)(x1 >> 1), q->y[1] = (int16_t)(y1 >> 1);
    q->x[2] = (int16_t)(x3 >> 1), q->y[2] = (int16_t)(y3 >> 1), q->x[3] = (int16_t)(x2 >> 1), q->y[3] = (int16_t)(y2 >> 1);
    if (!s_hudFrame) sr_frontIris(q->x, q->y); /* P11: a menu frame's fade */
}

struct SrEnvCall g_srEnvR;

extern void SetViewportFromConfig(int *config);

static void sortHudQuads(void)
{
    /* the game's depth test: nearer quads over farther ones, call order among equals (insertion sort, stable) */
    for (int i = 1; i < g_srHudCount; i++) {
        const struct SrHudQuad t = g_srHudQuads[i];
        int j = i;
        for (; j > 0 && g_srHudQuads[j - 1].depth < t.depth; j--) g_srHudQuads[j] = g_srHudQuads[j - 1];
        g_srHudQuads[j] = t;
    }
}

static void setEnvR(int active)
{
    g_srEnvR.active = active;
    if (g_srEnvR.active) {
        g_srEnvR.xOff = -1500, g_srEnvR.yOff = 1125, g_srEnvR.zBase = 3072, g_srEnvR.zNearBias = -2816;
        g_srEnvR.rotA = (g_totalFrames & 0x3F) << 6;
        g_srEnvR.rotB = (g_totalFrames & 0x7F) << 5;
        g_srEnvR.rotC = (g_totalFrames & 0xFF) << 4;
    }
}

int sr_hudFrame(void)
{
    s_hudFrame = 1;
    g_srHudCount = 0;
    g_srIrisCount = 0;
    /* RenderHUD's demo / replay "R" (hud_full.c, binary 0x4CD71B), its arguments as the game passes them; drawn by
     * the scene (render/envmap.cpp) under the HUD (P09 WP4) */
    setEnvR(g_skipThisFrame == 0 && g_demoMode != DEMO_NONE);
    if (g_demoMode == DEMO_NONE) {
        const int vp = (g_isNetworkGame != 0) ? g_localPlayerIndex : 0;
#ifdef SONICR_ORACLE
        s_inHud = 1;
#endif
        DrawTimerAndStatus(vp);
#ifdef SONICR_ORACLE
        s_inHud = 0;
#endif
    }
    DrawPauseOverlay(); /* RenderHUD's full-screen overlays (its demo branch: the replay mark) */
    sortHudQuads();
    if (g_fadeLevel < 0) RenderFadeOverlay(); /* RenderHUD: the iris, last */
    s_hudFrame = 0;
    return g_srHudCount + g_srIrisCount;
}

int sr_hudView(int vp)
{
    s_hudFrame = 1;
    g_srHudCount = 0;
    g_srIrisCount = 0;
    SetViewportFromConfig(g_viewportArray + vp * 21);
    setEnvR(vp == 0 && g_skipThisFrame == 0 && g_demoMode != DEMO_NONE);
    if (g_demoMode == DEMO_NONE) {
#ifdef SONICR_ORACLE
        s_inHud = 1;
#endif
        DrawTimerAndStatus(vp);
#ifdef SONICR_ORACLE
        s_inHud = 0;
#endif
    }
    sortHudQuads();
    s_hudFrame = 0;
    return g_srHudCount;
}

int sr_hudOverlay(void)
{
    s_hudFrame = 1;
    g_srHudCount = 0;
    g_srIrisCount = 0;
    SetViewportFromConfig(g_viewportArray + 4 * 21);
    DrawPauseOverlay();
    sortHudQuads();
    if (g_fadeLevel < 0) RenderFadeOverlay();
    s_hudFrame = 0;
    return g_srHudCount + g_srIrisCount;
}
