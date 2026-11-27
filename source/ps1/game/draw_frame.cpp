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
#include "render/world.hh"
#include "game/racers.h"

extern "C" {
extern int g_camIntX, g_camIntY, g_camIntZ;
extern int g_viewMtx[16];
extern int g_farClipDepth;
extern int g_numHumans;
extern int g_viewportConfigArray[];
extern void SetViewportClipRect(int *camBlock);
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
    /* P15: one view is drawn even when the game made two (the attract's Factory demo is the 2P one): the first
     * player's camera, not whichever viewport the game's loop left in the globals (the second player's) */
    if (g_numHumans > 1) SetViewportClipRect(g_viewportConfigArray);
    /* the oracle's pose rows (oracle/trace.c, tools/ps1/campath.py): position, view rows x / y / z (4.12), far */
    static constexpr unsigned kUsed[9] = {0, 4, 8, 1, 5, 9, 2, 6, 10};
    cam.x = g_camIntX;
    cam.y = g_camIntY;
    cam.z = g_camIntZ;
    for (unsigned i = 0; i < 9; i++) cam.m[i] = (int16_t)g_viewMtx[kUsed[i]];
    cam.far8 = (int32_t)(uint16_t)g_farClipDepth * 8 * (int32_t)farPercent / 100;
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
