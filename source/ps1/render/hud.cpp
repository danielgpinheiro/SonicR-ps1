/*
 * P08 WP5: the race HUD into the frame's nearest ordering-table bucket (drawn after the world, the racers and the
 * objects), in game/hud.c's order (far to near, the game's depth test). A quad drawn one texel a pixel (every HUD
 * quad of the game, which draws the PC's 640 x 480 at twice its texels) is a GPU sprite (GP0 64h / 65h, exact
 * texels) after a draw-mode word (GP0 E1h: its page); any other a textured quad. docs/ps1/hud-layout.md.
 */
#include "render/hud.hh"

volatile uint32_t g_srHudStats[3]; /* drawn, as quads (not one texel a pixel), buffer full (cumulative) */

namespace sr {

namespace {
inline uint32_t xy(int x, int y) { return (uint32_t)(x & 0xffff) | ((uint32_t)y << 16); }
}  // namespace

/* P12 WP1: the words drawHud will take for this frame's quads (the same sizes: iris 6, an unscaled sprite 6, a scaled
 * quad 10, an empty one none), so the scene can give the 3D passes the rest */
unsigned hudWords() {
    unsigned n = 6u * (unsigned)(g_srIrisCount > 0 ? g_srIrisCount : 0);
    for (int i = 0; i < g_srHudCount; i++) {
        const SrHudQuad &o = g_srHudQuads[i];
        const int sw = o.x1 - o.x0, sh = o.y1 - o.y0;
        if (sw <= 0 || sh <= 0) continue;
        n += sw == o.w && sh == o.h ? 6u : 10u;
    }
    return n;
}

unsigned drawHud(psyqo::Fragments::ChainEntry &bucket, uint32_t *prims, unsigned words) {
    unsigned used = 0, quads = 0, full = 0;
    /* the iris first: linked first, drawn last (over the HUD); flat black quads (GP0 28h) */
    for (int i = 0; i < g_srIrisCount; i++) {
        if (used + 6 > words) {
            full++;
            continue;
        }
        const SrIrisQuad &o = g_srIris[i];
        uint32_t *q = prims + used;
        q[1] = 0x28000000u;
        for (int k = 0; k < 4; k++) q[2 + k] = xy(o.x[k], o.y[k]);
        q[0] = (5u << 24) | (bucket.head & 0xffffff);
        bucket.head = (uint32_t)q & 0xffffff;
        used += 6;
    }
    const int n = g_srHudCount;
    /* a bucket's chain runs from its head: link nearest first so the farthest is drawn first */
    for (int i = n - 1; i >= 0; i--) {
        const SrHudQuad &o = g_srHudQuads[i];
        const int sw = o.x1 - o.x0, sh = o.y1 - o.y0;
        if (sw <= 0 || sh <= 0) continue;
        const bool raw = o.colour == 0x808080u;
        uint32_t *q = prims + used;
        unsigned len;
        if (sw == o.w && sh == o.h) {
            if (used + 6 > words) {
                full++;
                continue;
            }
            q[1] = 0xe1000000u | 0x400u | (o.tpage & 0x1ffu);
            q[2] = ((raw ? 0x65u : 0x64u) << 24) | o.colour;
            q[3] = xy(o.x0, o.y0);
            q[4] = o.u | (uint32_t)o.v << 8 | (uint32_t)o.clut << 16;
            q[5] = o.w | (uint32_t)o.h << 16;
            len = 5;
        } else {
            if (used + 10 > words) {
                full++;
                continue;
            }
            /* texels u .. u + w - 1 over the quad (its right / bottom edge pixels are not drawn) */
            const uint32_t u0 = o.u, v0 = o.v, u1 = o.u + o.w - 1, v1 = o.v + o.h - 1;
            q[1] = ((raw ? 0x2du : 0x2cu) << 24) | o.colour;
            q[2] = xy(o.x0, o.y0);
            q[3] = u0 | v0 << 8 | (uint32_t)o.clut << 16;
            q[4] = xy(o.x1, o.y0);
            q[5] = u1 | v0 << 8 | (uint32_t)o.tpage << 16;
            q[6] = xy(o.x0, o.y1);
            q[7] = u0 | v1 << 8;
            q[8] = xy(o.x1, o.y1);
            q[9] = u1 | v1 << 8;
            len = 9;
            quads++;
        }
        q[0] = (len << 24) | (bucket.head & 0xffffff);
        bucket.head = (uint32_t)q & 0xffffff;
        used += len + 1;
    }
    g_srHudStats[0] = (uint32_t)n - full, g_srHudStats[1] = quads;
    g_srHudStats[2] = g_srHudStats[2] + full;
    return used;
}

}  // namespace sr
