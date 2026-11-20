/*
 * P08 WP4: race objects into the world's ordering table: one textured quad a billboard (game/objects.c gives them
 * in screen space) from a shared page (tools/ps1/srconv/tex.py SHARED_PAGES): MISC00 8-bit at (576, 256), CLUT
 * (0, 508); MISC01 4-bit at (704, 256), a 16-colour
 * CLUT per 64 x 64 cell at (16 * cell, 507). Half (alpha 0x80) and additive blends are the GPU's modes 0 and 1;
 * HALF2X (P09 WP5, the gate ribbon's ADD_SIGNED at alpha 0x80) is mode 0 with the texel modulated by 255.
 */
#include "render/objects.hh"

#include "gen/srhud.h"
#include "srbuild.h"

volatile uint32_t g_srObjStats[10]; /* rings, chasers, effects, effects on another page, footprints, pickup shadows,
                                     drawn, buffer full, racer shadows, ground splashes */
#if SR_TEST
/* P09 WP5: the racers' attached sprites over a run (character sprites, items, shields, ribbon segments), and the
 * trace row of the last one of each (testmode.c g_srTrace[3] = rows written) */
volatile uint32_t g_srAttachTotals[8];
extern "C" volatile uint32_t g_srTrace[];
#endif

namespace sr {

namespace {
constexpr uint32_t kTpage[SR_PAGE_COUNT] = {(576 / 64) | (1 << 4) | (1 << 7), (704 / 64) | (1 << 4), SR_HUD_ATLAS_TPAGE};
constexpr uint32_t kClut[SR_PAGE_COUNT] = {508u << 6, 507u << 6, 0};
inline uint32_t xy(int x, int y) { return (uint32_t)(x & 0xffff) | ((uint32_t)y << 16); }
}  // namespace

unsigned drawQuads(const SrQuad *b, int n, const SrObjStats &st, psyqo::Fragments::ChainEntry *ot, unsigned buckets,
                   uint32_t *prims, unsigned words) {
    unsigned used = 0, full = 0;
    const int32_t last = (int32_t)buckets - 1;
    for (int i = 0; i < n; i++) {
        if (used + 10 > words) {
            full++;
            continue;
        }
        const SrQuad &o = b[i];
        uint32_t *q = prims + used;
        const uint32_t semi = o.blend != SR_BLEND_NONE ? 2u : 0u;
        const uint32_t abr = o.blend == SR_BLEND_ADD ? 1u : 0u;
        q[1] = ((0x2cu | semi) << 24) | (o.blend == SR_BLEND_HALF2X ? 0xffffffu : 0x808080u);
        q[2] = xy(o.x[0], o.y[0]);
        const uint32_t clut = o.page == SR_PAGE_MISC01 ? kClut[o.page] | ((o.v0 >> 6) * 4 + (o.u0 >> 6))
                              : o.page == SR_PAGE_HUD  ? o.clut
                                                       : kClut[o.page];
        q[3] = o.u0 | (uint32_t)o.v0 << 8 | clut << 16;
        q[4] = xy(o.x[1], o.y[1]);
        q[5] = o.u1 | (uint32_t)o.v0 << 8 | (kTpage[o.page] | abr << 5) << 16;
        q[6] = xy(o.x[2], o.y[2]);
        q[7] = o.u0 | (uint32_t)o.v1 << 8;
        q[8] = xy(o.x[3], o.y[3]);
        q[9] = o.u1 | (uint32_t)o.v1 << 8;
        /* the bucket of a face whose four corners are at this depth (sum of four SZ, quarter units, >> 6) */
        int32_t z = (16 * o.depth) >> 6;
        z = z < 1 ? 1 : z > last ? last : z;
        q[0] = (9u << 24) | (ot[z].head & 0xffffff);
        ot[z].head = (uint32_t)q & 0xffffff;
        used += 10;
    }
    g_srObjStats[0] = st.rings, g_srObjStats[1] = st.chasers, g_srObjStats[2] = st.effects;
    g_srObjStats[3] = g_srObjStats[3] + st.effectsOtherPage;
    g_srObjStats[4] = st.footprints, g_srObjStats[5] = st.pickupShadows;
    g_srObjStats[6] = (uint32_t)n - full;
    g_srObjStats[7] = g_srObjStats[7] + full;
    g_srObjStats[8] = st.racerShadows;
    g_srObjStats[9] = st.splashes;
#if SR_TEST
    const uint32_t a[4] = {st.charSprites, st.items, st.shields, st.trails};
    for (int k = 0; k < 4; k++)
        if (a[k]) g_srAttachTotals[k] = g_srAttachTotals[k] + a[k], g_srAttachTotals[4 + k] = g_srTrace[3];
#endif
    return used;
}

}  // namespace sr
