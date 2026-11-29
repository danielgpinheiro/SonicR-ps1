/*
 * P08: the console's frame of a race, drawn from the game's own state.
 *
 * The game's frame is RenderHUD() (hud_full.c). The console links the twin's stand-in for it (twin/null_hud_full.c),
 * which runs the state part (SrFrameLogic) and then calls sr_consoleFrameReady(). The fiber yields at the game's
 * frame wait right after, so the scene (demo.cpp, on the main stack) draws the frame from the globals as RenderHUD
 * left them: nothing the game reads is written here.
 */
#include "game/draw_frame.hh"

#include "game/sr_console.h"
#include "render/view.hh"
#include "render/world.hh"
#include "game/racers.h"

extern "C" {
extern int g_camIntX, g_camIntY, g_camIntZ;
extern int g_viewMtx[16];
extern int g_farClipDepth;
extern int g_numHumans;
extern int g_viewportConfigArray[];
extern int g_viewportArray[];
extern void SetViewportClipRect(int *camBlock);
extern void SetViewportFromConfig(int *config);
const uint8_t *sr_coursePack(uint32_t *generation);
}

volatile uint32_t g_srDrawReady = 0;   /* a race frame is waiting to be drawn (set on the fiber) */
volatile uint32_t g_srDrawFrames = 0;  /* race frames drawn */

/* on the fiber: the race's racer packs first (a CD read, so here and not in the scene), then the frame is ready */
extern "C" void sr_consoleFrameReady(void) {
    sr_racersLoad();
    g_srDrawReady = 1;
}

namespace sr {

bool gameFrameReady() {
    if (!g_srDrawReady) return false;
    g_srDrawReady = 0;
    return true;
}

void gameCamera(Camera &cam, unsigned farPercent) {
    /* the oracle's pose rows (oracle/trace.c, tools/ps1/campath.py): position, view rows x / y / z (4.12), far */
    static constexpr unsigned kUsed[9] = {0, 4, 8, 1, 5, 9, 2, 6, 10};
    cam.x = g_camIntX;
    cam.y = g_camIntY;
    cam.z = g_camIntZ;
    for (unsigned i = 0; i < 9; i++) cam.m[i] = (int16_t)g_viewMtx[kUsed[i]];
    cam.far8 = (int32_t)(uint16_t)g_farClipDepth * 8 * (int32_t)farPercent / 100;
}

void gameView(unsigned vp, Camera &cam, ViewCfg &view, unsigned farPercent) {
    /* P15b WP2: viewport vp's clip rect (g_viewportArray + vp * 21, halved from 640 x 480) and camera (g_viewportConfigArray + vp * 0xC8).
     * Works for both vertical (side-by-side) and horizontal (top/bottom) split modes without hardcoding layout. */
    int *vpCfg = g_viewportArray + vp * 21;
    SetViewportFromConfig(vpCfg);
    SetViewportClipRect(reinterpret_cast<int *>(reinterpret_cast<char *>(g_viewportConfigArray) + vp * 0xC8));
    gameCamera(cam, farPercent);
    const int vx0 = vpCfg[0] >> 1, vy0 = vpCfg[1] >> 1;
    const int vx1 = vpCfg[2] >> 1, vy1 = vpCfg[3] >> 1;
    const int vw = vx1 - vx0 + 1, vh = vy1 - vy0 + 1;
    const int hw = vw >> 1, hh = vh >> 1;
    view.viewIdx = (uint8_t)vp;
    view.vx0 = (int16_t)vx0, view.vy0 = (int16_t)vy0;
    view.vx1 = (int16_t)vx1, view.vy1 = (int16_t)vy1;
    view.halfW = (int16_t)hw, view.halfH = (int16_t)hh;
    view.dx = (int16_t)((vx0 + hw) - 160);
    view.dy = (int16_t)((vy0 + hh) - 120);
}

bool gameWorldBind(World &world) {
    static uint32_t s_bound = 0;
    uint32_t gen = 0;
    const uint8_t *pack = sr_coursePack(&gen);
    if (!pack) return false;
    if (gen != s_bound || !world.bound()) {
        if (!world.bind(pack)) return false;
        const SrSkyStats *sky = sr_courseSky();
        if (sky) world.setSkyStats(sky->x, sky->y, sky->clut_x, sky->clut_y, sky->texel0, sky->clut, sky->hist);
        s_bound = gen;
    }
    return true;
}

}  // namespace sr
