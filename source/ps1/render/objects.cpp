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

extern "C" unsigned char g_srTrailGrad[2][9][3]; /* sky_gradient.c (P12d, plan D45) */

volatile uint32_t g_srObjStats[10]; /* rings, chasers, effects, effects on another page, footprints, pickup shadows,
                                     drawn, buffer full, racer shadows, ground splashes */
#if SR_TEST
/* P12d: speed-pad ribbon quads drawn from the strips' colours (SR_BLEND_GRAD), over a run */
volatile uint32_t g_srTrailGradQuads;
/* P12 WP3: pieces of the gradient faces drawn (Regal Ruin's start-line flags, SR_BLEND_GOURAUD), over a run */
volatile uint32_t g_srGradPieces;
/* P13 WP4 (plan D34): over a run, balloons drawn, their faces, their ground shadows, faces dropped (SR_LIT_QUADS or the
 * buffer); then the trace row of the last frame with a balloon, and the most faces in one frame */
volatile uint32_t g_srBalloon[6];
/* P12 WP2: over a run, particles drawn from a course page (Reactive Factory's smoke), the moving emerald shadows, and
 * particles / effects on a page the console has not got (g_srObjStats[3] is the same count); then the trace row of the
 * last frame with each of the first two */
volatile uint32_t g_srCoursePage[7]; /* + [3] / [4]: the trace row of the last course-page particle / moving shadow;
                                     * [5] / [6]: the widest moving shadow (pixels) and its row */
/* P09 WP5: the racers' attached sprites over a run (character sprites, items, shields, ribbon segments), and the
 * trace row of the last one of each (testmode.c g_srTrace[3] = rows written) */
volatile uint32_t g_srAttachTotals[8];
extern "C" volatile uint32_t g_srTrace[];
#endif

namespace sr {

namespace {
/* MISC00, MISC01, the HUD atlas, a course page (given per quad), PLAYER00 8-bit at (320, 256), CLUT (0, 509) (P13) */
constexpr uint32_t kTpage[SR_PAGE_COUNT] = {(576 / 64) | (1 << 4) | (1 << 7), (704 / 64) | (1 << 4), SR_HUD_ATLAS_TPAGE,
                                            0, (320 / 64) | (1 << 4) | (1 << 7)};
constexpr uint32_t kClut[SR_PAGE_COUNT] = {508u << 6, 507u << 6, 0, 0, 509u << 6};
inline uint32_t xy(int x, int y) { return (uint32_t)(x & 0xffff) | ((uint32_t)y << 16); }
/* SR_BLEND_GRAD: a corner's colour = the strip's 5-bit entry + 1/2 (the PC's ADD_SIGNED white), 0 -> 128, 31 -> 255 */
inline uint32_t gradColour(const unsigned char *c) {
    uint32_t w = 0;
    for (int k = 0; k < 3; k++) w |= (uint32_t)(128 + (c[k] * 127 + 15) / 31) << (8 * k);
    return w;
}
}  // namespace

unsigned drawQuads(const SrQuad *b, int n, const SrObjStats &st, psyqo::Fragments::ChainEntry *ot, unsigned buckets,
                   uint32_t *prims, unsigned words) {
    unsigned used = 0, full = 0;
    const int32_t last = (int32_t)buckets - 1;
    for (int i = 0; i < n; i++) {
        const SrQuad &o = b[i];
        const unsigned size = o.blend == SR_BLEND_LIT ? 13 : 10;
        if (used + size > words) {
            full++;
            continue;
        }
        uint32_t *q = prims + used;
        if (o.blend == SR_BLEND_LIT) {
            /* P13 WP4 (plan D34): a balloon face, opaque textured Gouraud GP0 3Ch, PLAYER00's page and CLUT, the
             * corners' colours from g_srLitRgb (GPU order) */
            const uint32_t *c = g_srLitRgb[o.clut % SR_LIT_QUADS];
            q[1] = (0x3cu << 24) | c[0];
            q[2] = xy(o.x[0], o.y[0]);
            q[3] = o.u0 | (uint32_t)o.v0 << 8 | kClut[SR_PAGE_PLAYER00] << 16;
            q[4] = c[1];
            q[5] = xy(o.x[1], o.y[1]);
            q[6] = o.u1 | (uint32_t)o.v0 << 8 | kTpage[SR_PAGE_PLAYER00] << 16;
            q[7] = c[2];
            q[8] = xy(o.x[2], o.y[2]);
            q[9] = o.u0 | (uint32_t)o.v1 << 8;
            q[10] = c[3];
            q[11] = xy(o.x[3], o.y[3]);
            q[12] = o.u1 | (uint32_t)o.v1 << 8;
        } else if (o.blend == SR_BLEND_GRAD) {
            /* P12d (plan D45): the speed-pad ribbon. The PC samples strip u0 of the cell GenerateSkyGradientTpage paints
             * (bilinear between four corner colours); an untextured Gouraud quad draws the same strip. A flat or
             * Gouraud polygon's blend is the draw mode's: E1h first (MISC00's page, ABR 0 = B/2 + F/2, drawing to the
             * display area allowed, as the HUD's words), then GP0 3Ah. Corners in the GPU's order TL TR BL BR =
             * (u0, v0) (u1, v0) (u0, v1) (u1, v1): top[s], top[s + 1], bottom[s], bottom[s + 1]. */
            const int s = o.u0 & 7;
            q[1] = 0xe1000400u | (kTpage[SR_PAGE_MISC00] & 0x1ffu);
            q[2] = (0x3au << 24) | gradColour(g_srTrailGrad[0][s]);
            q[3] = xy(o.x[0], o.y[0]);
            q[4] = gradColour(g_srTrailGrad[0][s + 1]);
            q[5] = xy(o.x[1], o.y[1]);
            q[6] = gradColour(g_srTrailGrad[1][s]);
            q[7] = xy(o.x[2], o.y[2]);
            q[8] = gradColour(g_srTrailGrad[1][s + 1]);
            q[9] = xy(o.x[3], o.y[3]);
#if SR_TEST
            g_srTrailGradQuads = g_srTrailGradQuads + 1;
#endif
        } else if (o.blend == SR_BLEND_GOURAUD) {
            /* P12 WP3: a piece of a gradient face (Regal Ruin's start-line flags, game/objects.c gradPieces): opaque
             * GP0 38h, the corners' colours from g_srGradRgb (GPU order); E1h as the ribbon's (no blend is asked) */
            const uint32_t *c = g_srGradRgb[o.u0 % SR_GRAD_PIECES];
            q[1] = 0xe1000400u | (kTpage[SR_PAGE_MISC00] & 0x1ffu);
            q[2] = (0x38u << 24) | c[0];
            q[3] = xy(o.x[0], o.y[0]);
            q[4] = c[1];
            q[5] = xy(o.x[1], o.y[1]);
            q[6] = c[2];
            q[7] = xy(o.x[2], o.y[2]);
            q[8] = c[3];
            q[9] = xy(o.x[3], o.y[3]);
#if SR_TEST
            g_srGradPieces = g_srGradPieces + 1;
#endif
        } else {
            const uint32_t semi = o.blend != SR_BLEND_NONE ? 2u : 0u;
            const uint32_t abr = o.blend == SR_BLEND_ADD ? 1u : 0u;
            q[1] = ((0x2cu | semi) << 24) | (o.blend == SR_BLEND_HALF2X ? 0xffffffu : 0x808080u);
            q[2] = xy(o.x[0], o.y[0]);
            const uint32_t clut = o.page == SR_PAGE_MISC01                          ? kClut[o.page] | ((o.v0 >> 6) * 4 + (o.u0 >> 6))
                                  : o.page == SR_PAGE_HUD || o.page == SR_PAGE_COURSE ? o.clut
                                                                                      : kClut[o.page];
            /* SR_PAGE_COURSE (P12 WP2): a frame in the course atlas, its TexRef's texpage (the blend bits replaced) */
            const uint32_t tpage = o.page == SR_PAGE_COURSE ? (o.tpage & ~(3u << 5)) : kTpage[o.page];
            q[3] = o.u0 | (uint32_t)o.v0 << 8 | clut << 16;
            q[4] = xy(o.x[1], o.y[1]);
            q[5] = o.u1 | (uint32_t)o.v0 << 8 | (tpage | abr << 5) << 16;
            q[6] = xy(o.x[2], o.y[2]);
            q[7] = o.u0 | (uint32_t)o.v1 << 8;
            q[8] = xy(o.x[3], o.y[3]);
            q[9] = o.u1 | (uint32_t)o.v1 << 8;
        }
        /* the bucket of a face whose four corners are at this depth (sum of four SZ, quarter units, >> 6) */
        int32_t z = (16 * o.depth) >> 6;
        z = z < 1 ? 1 : z > last ? last : z;
        q[0] = ((size - 1) << 24) | (ot[z].head & 0xffffff);
        ot[z].head = (uint32_t)q & 0xffffff;
        used += size;
    }
    g_srObjStats[0] = st.rings, g_srObjStats[1] = st.chasers, g_srObjStats[2] = st.effects;
    g_srObjStats[3] = g_srObjStats[3] + st.effectsOtherPage;
    g_srObjStats[4] = st.footprints, g_srObjStats[5] = st.pickupShadows;
    g_srObjStats[6] = (uint32_t)n - full;
    g_srObjStats[7] = g_srObjStats[7] + full;
    g_srObjStats[8] = st.racerShadows;
    g_srObjStats[9] = st.splashes;
#if SR_TEST
    g_srCoursePage[0] = g_srCoursePage[0] + st.coursePage, g_srCoursePage[1] = g_srCoursePage[1] + st.movingShadows;
    g_srCoursePage[2] = g_srCoursePage[2] + st.effectsOtherPage;
    if (st.coursePage) g_srCoursePage[3] = g_srTrace[3];
    if (st.movingShadows) g_srCoursePage[4] = g_srTrace[3];
    g_srBalloon[0] = g_srBalloon[0] + st.balloons, g_srBalloon[1] = g_srBalloon[1] + st.balloonQuads;
    g_srBalloon[2] = g_srBalloon[2] + st.balloonShadows, g_srBalloon[3] = g_srBalloon[3] + st.balloonDropped;
    if (st.balloons) g_srBalloon[4] = g_srTrace[3];
    if (st.balloonQuads > g_srBalloon[5]) g_srBalloon[5] = st.balloonQuads;
    if (st.movingShadowSize > g_srCoursePage[5]) g_srCoursePage[5] = st.movingShadowSize, g_srCoursePage[6] = g_srTrace[3];
    const uint32_t a[4] = {st.charSprites, st.items, st.shields, st.trails};
    for (int k = 0; k < 4; k++)
        if (a[k]) g_srAttachTotals[k] = g_srAttachTotals[k] + a[k], g_srAttachTotals[4 + k] = g_srTrace[3];
#endif
    return used;
}

}  // namespace sr
