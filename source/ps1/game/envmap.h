/* P09 WP4: the env-mapped model calls of the game's frame, recorded for the scene (render/envmap.cpp draws them). */
#pragma once
#include <stdint.h>

#include "gen/srenvmap.h"

#ifdef __cplusplus
extern "C" {
#endif

/* RenderEnvMappedModel3D's arguments (title_render.c), as hud_full.c RenderHUD passes them for the demos' "R" */
/* An env-mapped model: vertices, triangles (three u8 vertex indices each), and per vertex red (bit set) or blue as
 * the "R" (FillVertexColorsByDepth), or white when `red` is null (the results' trophies: MODULATE, white) */
struct SrEnvMesh {
    uint16_t nv, nt;
    const struct SrEnvVertex *v;
    const uint8_t *t;
    const uint32_t *red;
};
#define SR_ENV_MAX_VERTICES 208  /* the largest model: trophy 6, 205 vertices */
#define SR_ENV_MAX_TRIANGLES 284 /* 281 */

struct SrEnvCall {
    int active; /* 1: the game drew it this frame */
    int xOff, yOff, zBase, rotA, rotB, rotC, zNearBias;
    const struct SrEnvMesh *mesh; /* P11: null = the "R" (model 0) */
};
extern struct SrEnvCall g_srEnvR; /* game/hud.c, set by sr_hudFrame */

#ifdef __cplusplus
}
#endif
