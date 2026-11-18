/*
 * P08 WP4: race objects into the world's ordering table (game/objects.c gives them in screen space).
 * Rings: one textured quad each from MISC00's top row (16 frames of 16 x 16 texels), 8-bit shared page at
 * (576, 256), CLUT (0, 508) (tools/ps1/srconv/tex.py SHARED_PAGES), at the depth of their centre.
 */
#include "render/objects.hh"

volatile uint32_t g_srObjStats[2]; /* rings drawn, buffer full */

namespace sr {

namespace {
constexpr uint32_t kMiscTpage = (576 / 64) | (1 << 4) | (1 << 7);
constexpr uint32_t kMiscClut = 508u << 6;
inline uint32_t xy(int x, int y) { return (uint32_t)(x & 0xffff) | ((uint32_t)y << 16); }
}  // namespace

unsigned drawRings(const SrRing *r, int n, unsigned frame, psyqo::Fragments::ChainEntry *ot, unsigned buckets,
                   uint32_t *prims, unsigned words) {
    unsigned used = 0, full = 0;
    const int32_t last = (int32_t)buckets - 1;
    const uint32_t u0 = frame * 16, u1 = u0 + 15;
    for (int i = 0; i < n; i++) {
        if (used + 10 > words) {
            full++;
            continue;
        }
        uint32_t *q = prims + used;
        q[1] = 0x2c808080u;
        q[2] = xy(r[i].x0, r[i].y0);
        q[3] = u0 | kMiscClut << 16;
        q[4] = xy(r[i].x1, r[i].y0);
        q[5] = u1 | kMiscTpage << 16;
        q[6] = xy(r[i].x0, r[i].y1);
        q[7] = u0 | 15u << 8;
        q[8] = xy(r[i].x1, r[i].y1);
        q[9] = u1 | 15u << 8;
        /* the bucket of a face whose four corners are at this depth (sum of four SZ, quarter units, >> 6) */
        int32_t z = (16 * r[i].depth) >> 6;
        z = z < 1 ? 1 : z > last ? last : z;
        q[0] = (9u << 24) | (ot[z].head & 0xffffff);
        ot[z].head = (uint32_t)q & 0xffffff;
        used += 10;
    }
    g_srObjStats[0] = (uint32_t)n;
    g_srObjStats[1] = g_srObjStats[1] + full;
    return used;
}

}  // namespace sr
