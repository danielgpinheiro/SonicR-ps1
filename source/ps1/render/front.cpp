/*
 * P11 WP2: the front end's menu frames: g_srFront (game/front.c's list of the last present, far to near) as GPU
 * packets in one ordering-table bucket. A sprite (GP0 64h / 65h) after a draw-mode word (E1h: its page and blend
 * mode), a textured quad (2Ch / 2Dh, the blend mode in its page attribute), a flat quad (28h). Semi-transparent
 * packets set bit 25; the UI pages' CLUT words all have bit 15 set, so a blend covers every texel but the key.
 * docs/ps1/ui-layout.md.
 */
#include "render/front.hh"

namespace sr {

namespace {
inline uint32_t xy(int x, int y) { return (uint32_t)(x & 0xffff) | ((uint32_t)y << 16); }
/* front.h's blend -> the GPU's semi-transparency mode (0 B/2 + F/2, 1 B + F, 3 B + F/4) */
constexpr uint32_t kMode[4] = {0, 0, 1, 3};
}  // namespace

unsigned drawFront(psyqo::Fragments::ChainEntry &bucket, uint32_t *prims, unsigned words)
{
    unsigned used = 0;
    const int n = g_srFront ? g_srFrontCount : 0;
    /* a bucket's chain runs from its head: link nearest first so the farthest is drawn first */
    for (int i = n - 1; i >= 0; i--) {
        const SrFrontPrim &o = g_srFront[g_srFrontOrder[i]];
        const unsigned kind = o.colour >> 24 & 3, blend = o.colour >> 26 & 3;
        const uint32_t colour = o.colour & 0xffffffu;
        const uint32_t st = blend != SR_FB_OPAQUE ? 0x02000000u : 0;
        const uint32_t page = (o.tpage & 0x19fu) | kMode[blend] << 5;
        uint32_t *q = prims + used;
        unsigned len;
        if (kind == SR_FP_SPRITE) {
            if (used + 6 > words) break;
            const bool raw = colour == 0x808080u;
            q[1] = 0xe1000000u | 0x400u | (page & 0x1ffu);
            q[2] = ((raw ? 0x65u : 0x64u) << 24) | st | colour;
            q[3] = xy(o.x[0], o.y[0]);
            q[4] = o.u[0] | (uint32_t)o.v[0] << 8 | (uint32_t)o.clut << 16;
            q[5] = (uint16_t)o.x[1] | (uint32_t)(uint16_t)o.y[1] << 16;
            len = 5;
        } else if (kind == SR_FP_QUAD) {
            if (used + 10 > words) break;
            const bool raw = colour == 0x808080u;
            q[1] = ((raw ? 0x2du : 0x2cu) << 24) | st | colour;
            q[2] = xy(o.x[0], o.y[0]);
            q[3] = o.u[0] | (uint32_t)o.v[0] << 8 | (uint32_t)o.clut << 16;
            q[4] = xy(o.x[1], o.y[1]);
            q[5] = o.u[1] | (uint32_t)o.v[1] << 8 | page << 16;
            q[6] = xy(o.x[2], o.y[2]);
            q[7] = o.u[2] | (uint32_t)o.v[2] << 8;
            q[8] = xy(o.x[3], o.y[3]);
            q[9] = o.u[3] | (uint32_t)o.v[3] << 8;
            len = 9;
        } else {
            if (used + 7 > words) break;
            /* a flat quad's blend mode is the draw mode's: set it first (E1h, no texture page needed) */
            q[1] = 0xe1000000u | 0x400u | (page & 0x1ffu);
            q[2] = (0x28u << 24) | st | colour;
            for (int k = 0; k < 4; k++) q[3 + k] = xy(o.x[k], o.y[k]);
            len = 6;
        }
        q[0] = (len << 24) | (bucket.head & 0xffffff);
        bucket.head = (uint32_t)q & 0xffffff;
        used += len + 1;
    }
    return used;
}

unsigned drawFrozen(psyqo::Fragments::ChainEntry &bucket, uint32_t *prims, unsigned words, unsigned parity)
{
    if (words < 5) return 0;
    /* psyqo: parity 0 draws at y 256 and shows y 0, parity 1 the other way (gpu.cpp getNextClear / flip) */
    const uint32_t src = parity ? 256u : 0u, dst = parity ? 0u : 256u;
    prims[1] = 0x80000000u;
    prims[2] = src << 16;
    prims[3] = dst << 16;
    prims[4] = 240u << 16 | 320u;
    prims[0] = (4u << 24) | (bucket.head & 0xffffff);
    bucket.head = (uint32_t)prims & 0xffffff;
    return 5;
}

}  // namespace sr
