/* P09 WP2: render/weather.hh. */
#include "render/weather.hh"

extern "C" {
extern int g_colorTintEnable, g_colorTintR, g_colorTintG, g_colorTintB, g_trackId;
}

namespace sr {
namespace {

inline void linkFront(psyqo::Fragments::ChainEntry &b, uint32_t *q, uint32_t n) {
    q[0] = (n << 24) | (b.head & 0xffffff);
    b.head = (uint32_t)q & 0xffffff;
}

inline uint32_t tintByte(int t) {
    const int k = t >> 13; /* the byte BuildModelVertex adds (the 0x1000 half rounds away) */
    return (uint32_t)(k < 0 ? 0 : k > 255 ? 255 : k);
}

}  // namespace

unsigned drawWorldFlash(psyqo::Fragments::ChainEntry *ot, unsigned buckets, psyqo::Fragments::ChainEntry &front,
                        uint32_t *prims, unsigned words, int x0, int y0, int w, int h) {
    /* Radiant Emerald recolours its own track (P08 racers.c kept its racers out too) */
    if (g_colorTintEnable <= 0 || g_trackId == 5 || buckets < 3 || words < 12) return 0;
    const uint32_t r = tintByte(g_colorTintR), g = tintByte(g_colorTintG), b = tintByte(g_colorTintB);
    if ((r | g | b) == 0) return 0;
    uint32_t *q = prims;
    /* drawn first in the backdrop's bucket (linked last): set the mask bit on what the backdrop draws */
    q[1] = 0xe6000001u;
    linkFront(ot[buckets - 1], q, 1);
    q += 2;
    /* drawn first in the next bucket: stop setting it (the world's pixels clear it as they cover the sky) */
    q[1] = 0xe6000000u;
    linkFront(ot[buckets - 2], q, 1);
    q += 2;
    /* before the HUD: check the mask, additive (texpage ABR 1 = B + F; the HUD sets its own draw mode), the
     * rectangle, then the mask off again */
    q[1] = 0xe6000002u;
    q[2] = 0xe1000420u;
    q[3] = 0x62000000u | b << 16 | g << 8 | r;
    q[4] = ((uint32_t)x0 & 0xffffu) | (((uint32_t)y0 & 0xffffu) << 16);
    q[5] = ((uint32_t)w & 0xffffu) | (((uint32_t)h & 0xffffu) << 16);
    q[6] = 0xe6000000u;
    linkFront(front, q, 6);
    q += 7;
    return (unsigned)(q - prims);
}

}  // namespace sr
