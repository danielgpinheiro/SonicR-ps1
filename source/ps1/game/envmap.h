/* P09 WP4: the env-mapped model calls of the game's frame, recorded for the scene (render/envmap.cpp draws them). */
#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/* RenderEnvMappedModel3D's arguments (title_render.c), as hud_full.c RenderHUD passes them for the demos' "R" */
struct SrEnvCall {
    int active; /* 1: the game drew it this frame */
    int xOff, yOff, zBase, rotA, rotB, rotC, zNearBias;
};
extern struct SrEnvCall g_srEnvR; /* game/hud.c, set by sr_hudFrame */

#ifdef __cplusplus
}
#endif
