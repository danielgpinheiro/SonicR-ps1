/* P15b WP2/WP4: per-view split-screen configuration and GP0 drawing-area packets. */
#pragma once

#include <stdint.h>

#include <psyqo/fragments.hh>

namespace sr {

/* Per-view viewport and look parameters. Passing null to World::draw keeps the single-player full-screen path
 * (320 x 240, shipped D61 defaults) unchanged. */
struct ViewCfg {
    uint8_t viewIdx;       /* 0 or 1: only viewIdx == 0 advances m_waterScroll; indexes m_impOn[viewIdx] */
    int16_t vx0, vy0;      /* screen clip top-left (320 x 240, inclusive) */
    int16_t vx1, vy1;      /* screen clip bottom-right (320 x 240, inclusive) */
    int16_t halfW, halfH;  /* virtual view half-size around (160, 120): vw / 2, vh / 2 */
    int16_t dx, dy;        /* GP0 drawing-offset delta: (vx0 + halfW) - 160, (vy0 + halfH) - 120 */
    uint8_t farPct;        /* far distance % (0 = g_srFarPct) */
    uint8_t flatPct;       /* 0 = default (kFlatPct), 1..100 = override */
    uint8_t lodPct;        /* 0 = default (kLodPct), 1..100 = override */
    uint8_t impPct;        /* 0 = default (kImpPct), 1..100 = override */
    uint8_t waterRows;     /* 0 = default (kWaterRowsDefault), 2..8 = override */
    uint8_t skySimple;     /* 1 = flat sky / water rectangles only (no panorama strips / ripple rows) */
    uint8_t racerMid;      /* 0 = default (0x40), else middle LOD distance */
    uint8_t racerMidCut;   /* 0 = default (8), else limb face cut */
    uint8_t precipStep;    /* 0 or 1 = all precipitation particles, 2 = half */
    uint8_t nearShadows;   /* 1 = half-far pickup/foot shadows, 2 = also skip footprints in 2P */
};

/* D68 (P15b WP4): per-course two-player look table (measured on DuckStation SCPH-101 with I-cache on; single player
 * never reads this table and keeps D60 60% far + D61 defaults unchanged). */
struct SplitLook {
    uint8_t farPct, flatPct, lodPct, impPct, waterRows, skySimple, racerMid, racerMidCut, precipStep, nearShadows;
};
constexpr SplitLook kSplitLook[6] = {
    /* 0 fallback */         {32, 45, 15, 25, 4, 0, 32, 16, 2, 2},
    /* 1 Resort Island */    {36, 45, 15, 25, 4, 0, 32, 16, 2, 2},
    /* 2 Radical City */     {28, 25, 10, 20, 2, 0, 32, 16, 2, 2},
    /* 3 Regal Ruin */       {30, 25, 10,  0, 2, 0, 24, 16, 2, 2},
    /* 4 Reactive Factory */ {30, 25, 10, 20, 2, 0, 32, 16, 2, 2},
    /* 5 Radiant Emerald */  {45, 45,  0,  0, 0, 0, 32, 16, 0, 0},
};

/* GP0 drawing-area and drawing-offset words (progressive back-buffer origin: fbX = 0, fbY = parity ? 0 : 256). */
inline uint32_t gp0DrawAreaTL(int x, int y) {
    return 0xe3000000u | ((uint32_t)x & 0x3ffu) | (((uint32_t)y & 0x3ffu) << 10);
}
inline uint32_t gp0DrawAreaBR(int x, int y) {
    return 0xe4000000u | ((uint32_t)x & 0x3ffu) | (((uint32_t)y & 0x3ffu) << 10);
}
inline uint32_t gp0DrawOffset(int x, int y) {
    return 0xe5000000u | ((uint32_t)x & 0x7ffu) | (((uint32_t)y & 0x7ffu) << 11);
}

/* Link GP0 E3h / E4h / E5h at the head of `bucket` (runs before packets already linked in `bucket`). */
inline unsigned emitDrawArea(psyqo::Fragments::ChainEntry &bucket, uint32_t *prims, unsigned words,
                             int x0, int y0, int x1, int y1, int ox, int oy) {
    if (words < 4) return 0;
    prims[1] = gp0DrawAreaTL(x0, y0);
    prims[2] = gp0DrawAreaBR(x1, y1);
    prims[3] = gp0DrawOffset(ox, oy);
    prims[0] = (3u << 24) | (bucket.head & 0xffffffu);
    bucket.head = (uint32_t)prims & 0xffffffu;
    return 4;
}

/* Link GP0 E5h drawing offset at the head of `bucket`. */
inline unsigned emitDrawOffset(psyqo::Fragments::ChainEntry &bucket, uint32_t *prims, unsigned words,
                               int ox, int oy) {
    if (words < 2) return 0;
    prims[1] = gp0DrawOffset(ox, oy);
    prims[0] = (1u << 24) | (bucket.head & 0xffffffu);
    bucket.head = (uint32_t)prims & 0xffffffu;
    return 2;
}

/* Link a GP0 60h flat black rectangle (split-screen border) at the head of `bucket`. */
inline unsigned emitBlackRect(psyqo::Fragments::ChainEntry &bucket, uint32_t *prims, unsigned words,
                              int x, int y, int w, int h) {
    if (words < 4) return 0;
    prims[1] = 0x60000000u;
    prims[2] = ((uint32_t)x & 0xffffu) | (((uint32_t)y & 0xffffu) << 16);
    prims[3] = ((uint32_t)w & 0xffffu) | (((uint32_t)h & 0xffffu) << 16);
    prims[0] = (3u << 24) | (bucket.head & 0xffffffu);
    bucket.head = (uint32_t)prims & 0xffffffu;
    return 4;
}

}  // namespace sr
