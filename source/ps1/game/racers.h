/* P08 WP3: the racers on the console (game/racers.c, render/racers.cpp). */
#pragma once
#include <stdint.h>

#if !defined(__cplusplus) && !defined(static_assert)
#define static_assert _Static_assert /* the generated header's checks (the console C library has none) */
#endif
#include "gen/srpack.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SR_RACER_MODELS 10
#define SR_RACERS 5
#define SR_RACER_LIMBS 18

struct SrRacerModel {
    const struct SrCharInfo *info;
    const struct SrCharLimb *limbs;
    const struct SrCharVertex *verts;
    const struct SrCharFace *faces;
    uint16_t *light;       /* 32 rows x nverts, 15-bit, tinted at load */
    const uint8_t *frames;
    /* P13 WP1: a menu pack's (CHM<n>.PAK, INFO flags bit1) frame map: per frame of the full pack, its place in
     * frames (0xFFFF = not kept); NULL for a full pack */
    const uint16_t *fmap;
    uint32_t nfmap;
};

struct SrRacerLimb {
    int16_t r[9]; /* GTE rotation, rows x, -y, z (4.12, quarter units) */
    int32_t t[3]; /* GTE translation (quarter units) */
};

struct SrRacerDraw {
    const struct SrRacerModel *model;
    const uint16_t *light; /* this frame's lighting row */
    int depth;             /* camera depth of the racer's centre (world units) */
    uint8_t lodCut, tint, mirror, nlimbs; /* lodCut: skip this racer's limbs of fewer faces (0 = full detail, D61) */
    int16_t tr, tg, tb;    /* the course's colour tint (bytes) when tint */
    struct SrRacerLimb limb[SR_RACER_LIMBS];
};

/* On the game's fiber: load the race's racer packs when the set or the course changed. */
void sr_racersLoad(void);
/* In the scene: the racers to draw this frame (at most SR_RACERS) -> count; farDepth8 = far in world units. */
int sr_racersFrame(struct SrRacerDraw *out, int farDepth8);
/* P15b WP2/WP4: per-view variant with half-screen cull bounds and optional LOD overrides (0 = default). */
int sr_racersFrameView(struct SrRacerDraw *out, int farDepth8, int halfW, int halfH, int midOverride, int midCutOverride);
uint32_t sr_racersBytes(void);
const uint8_t *sr_coursePack(uint32_t *generation);
/* P11: a racer model in the menus, loaded with `keep` (a key of models to keep) when not in the block; NULL if none */
/* P12b WP2: all = 1 on character select (every racer it can show, in one read: screen_charsel.c sets
 * g_srPodiumRoster around its podium), 0 on the other screens (only what is missing) */
extern int g_srPodiumRoster;
const struct SrRacerModel *sr_racersMenuModel(int c, int keep, int all);
void sr_racersDropMenu(void); /* P11: before a race loads */
const struct SrRacerModel *sr_racersModel(int c);
void sr_frontRacersMoving(void); /* game/front.c */

#ifdef __cplusplus
}
#endif
