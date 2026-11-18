/*
 * P08 WP3: the racers' faces on the GTE. game/racers.c gives each racer's limbs as GTE rotations and translations
 * (the game's own integer body and bone matrices composed with the view, quarter units like the world renderer) and
 * the frame's lighting row; here each limb's vertices go through RTPT, and its faces follow RenderCharacterD3D's
 * rules: the far-limb LOD (a far racer drops limbs of fewer than 4 faces), the far cut (all three first corners past
 * the far distance), back faces (flag 4 = two-sided; a quad with flags 3 tests its second half too; mirror mode
 * flips the sign). Faces go into the world's ordering table by the sum of their corners' depths, without the
 * road's bias, so a racer sorts in front of the road under it. Faces with a corner nearer than the GTE's limit or
 * larger than the GPU draws are left out and counted (the game clips them; P08 measures how often).
 */
#include "render/racers.hh"

#include "psyqo/gte-kernels.hh"
#include "psyqo/gte-registers.hh"

volatile uint32_t g_srRacerStats[4]; /* racers drawn, faces drawn, faces left out (near / size), buffer full */

namespace sr {
namespace {

using psyqo::GTE::Register;
using psyqo::GTE::Unsafe;

constexpr int32_t kNearSz = 128;
constexpr unsigned kOtShift = 6;
constexpr unsigned kMaxVerts = 470; /* Egg Robo has 467 */
/* the shared racer pages (tools/ps1/srconv/tex.py SHARED_PAGES): PLAYER00 8-bit at (320, 256), CLUT (0, 509);
 * PLAYER01 at (448, 256), CLUT (0, 510) */
constexpr uint32_t kTpage[2] = {(320 / 64) | (1 << 4) | (1 << 7), (448 / 64) | (1 << 4) | (1 << 7)};
constexpr uint32_t kClut[2] = {509u << 6, 510u << 6};

uint32_t s_xy[kMaxVerts + 3];
int32_t s_z[kMaxVerts + 3];
uint32_t s_rgb[kMaxVerts];

inline int sx(uint32_t xy) { return (int16_t)(xy & 0xffff); }
inline int sy(uint32_t xy) { return (int32_t)xy >> 16; }

void setLimb(const SrRacerLimb &L) {
    auto pair = [](int32_t lo, int32_t hi) { return (uint32_t)(lo & 0xffff) | ((uint32_t)hi << 16); };
    psyqo::GTE::write<Register::R11R12, Unsafe>(pair(L.r[0], L.r[1]));
    psyqo::GTE::write<Register::R13R21, Unsafe>(pair(L.r[2], L.r[3]));
    psyqo::GTE::write<Register::R22R23, Unsafe>(pair(L.r[4], L.r[5]));
    psyqo::GTE::write<Register::R31R32, Unsafe>(pair(L.r[6], L.r[7]));
    psyqo::GTE::write<Register::R33, Unsafe>((uint32_t)(L.r[8] & 0xffff));
    psyqo::GTE::write<Register::TRX, Unsafe>((uint32_t)L.t[0]);
    psyqo::GTE::write<Register::TRY, Unsafe>((uint32_t)L.t[1]);
    psyqo::GTE::write<Register::TRZ, Unsafe>((uint32_t)L.t[2]);
}

/* RTPT over n 8-byte vertices (VXY = word 0, VZ = low half of word 1) into xy / z. Reads up to two vertices past the
 * end (inside the pack: the lighting section follows). */
void transform(const SrCharVertex *v, unsigned n, uint32_t *xy, int32_t *z) {
    for (unsigned i = 0; i < n; i += 3, v += 3, xy += 3, z += 3) {
        __asm__ volatile(
            "lwc2 $0, 0(%0)\n\t"
            "lwc2 $1, 4(%0)\n\t"
            "lwc2 $2, 8(%0)\n\t"
            "lwc2 $3, 12(%0)\n\t"
            "lwc2 $4, 16(%0)\n\t"
            "lwc2 $5, 20(%0)\n\t"
            "nop\n\t"
            "nop\n\t"
            "cop2 0x0280030\n\t"
            "swc2 $12, 0(%1)\n\t"
            "swc2 $13, 4(%1)\n\t"
            "swc2 $14, 8(%1)\n\t"
            "swc2 $17, 0(%2)\n\t"
            "swc2 $18, 4(%2)\n\t"
            "swc2 $19, 8(%2)\n\t"
            :
            : "r"(v), "r"(xy), "r"(z)
            : "memory");
    }
}

/* 15-bit colour -> GPU colour (128 = the texel as it is, as the world's) */
inline uint32_t gpuColour(uint32_t w) { return ((w & 31) << 2) | ((w & 0x3e0) << 5) | ((w & 0x7c00) << 8); }

inline int32_t cross(uint32_t a, uint32_t b, uint32_t c) {
    return (sy(b) - sy(a)) * (sx(c) - sx(a)) - (sy(c) - sy(a)) * (sx(b) - sx(a));
}

inline bool tooBig(uint32_t a, uint32_t b, uint32_t c) {
    int x0 = sx(a), x1 = sx(a), y0 = sy(a), y1 = sy(a);
    for (uint32_t p : {b, c}) {
        const int x = sx(p), y = sy(p);
        x0 = x < x0 ? x : x0, x1 = x > x1 ? x : x1, y0 = y < y0 ? y : y0, y1 = y > y1 ? y : y1;
    }
    return x1 - x0 > 1023 || y1 - y0 > 511 || x1 < 0 || y1 < 0 || x0 > 319 || y0 > 239;
}

}  // namespace

unsigned drawRacers(const SrRacerDraw *d, int n, psyqo::Fragments::ChainEntry *ot, unsigned buckets,
                    uint32_t *prims, unsigned words, int32_t farSz) {
    unsigned used = 0, faces = 0, out = 0, full = 0;
    const int32_t last = (int32_t)buckets - 1;
    auto link = [&](uint32_t *q, uint32_t nw, int32_t sum) {
        int32_t z = sum >> kOtShift;
        z = z < 1 ? 1 : z > last ? last : z;
        q[0] = (nw << 24) | (ot[z].head & 0xffffff);
        ot[z].head = (uint32_t)q & 0xffffff;
    };
    for (int r = 0; r < n; r++) {
        const SrRacerDraw &rd = d[r];
        const SrRacerModel &m = *rd.model;
        const unsigned nv = m.info->nverts < kMaxVerts ? m.info->nverts : kMaxVerts;
        /* this frame's colours: the lighting row, plus the course's tint (UpdateVertexLightingPhase) */
        for (unsigned i = 0; i < nv; i++) {
            const uint32_t w = rd.light[i];
            if (!rd.tint) {
                s_rgb[i] = gpuColour(w);
                continue;
            }
            int c[3] = {(int)(w & 31), (int)(w >> 5 & 31), (int)(w >> 10 & 31)};
            const int t[3] = {rd.tr, rd.tg, rd.tb};
            uint32_t o = 0;
            for (int k = 0; k < 3; k++) {
                int b = (c[k] << 3 | c[k] >> 2) + t[k];
                b = b < 0 ? 0 : b > 255 ? 255 : b;
                o |= (uint32_t)(b >> 1) << (8 * k);
            }
            s_rgb[i] = o;
        }
        for (unsigned l = 0; l < rd.nlimbs; l++) {
            const SrCharLimb &L = m.limbs[l];
            if (rd.lodFar && L.fcount < 4) continue;
            if (!L.vcount || L.vfirst + L.vcount > nv) continue;
            setLimb(rd.limb[l]);
            transform(m.verts + L.vfirst, L.vcount, s_xy + L.vfirst, s_z + L.vfirst);
            const SrCharFace *f = m.faces + L.ffirst;
            for (unsigned k = 0; k < L.fcount; k++, f++) {
                const bool quad = f->flags & 1;
                const int32_t za = s_z[f->v0], zb = s_z[f->v1], zc = s_z[f->v2], zd = s_z[f->v3];
                if (za > farSz && zb > farSz && zc > farSz) continue;
                const uint32_t a = s_xy[f->v0], b = s_xy[f->v1], c = s_xy[f->v2], e = s_xy[f->v3];
                if (!(f->flags & 4)) {
                    const int32_t x1 = cross(a, b, c);
                    if (rd.mirror ? x1 < 0 : x1 > 0) {
                        if ((f->flags & 3) != 3) continue;
                        const int32_t x2 = cross(a, c, e);
                        if (rd.mirror ? x2 < 0 : x2 > 0) continue;
                    }
                }
                if (za < kNearSz || zb < kNearSz || zc < kNearSz || (quad && zd < kNearSz) || tooBig(a, b, c) ||
                    (quad && tooBig(a, c, e))) {
                    out++;
                    continue;
                }
                if (used + 13 > words) {
                    full++;
                    continue;
                }
                uint32_t *q = prims + used;
                const uint32_t tp = kTpage[f->page], cl = kClut[f->page];
                const uint32_t uv0 = f->u0 | (uint32_t)f->t0 << 8, uv1 = f->u1 | (uint32_t)f->t1 << 8,
                               uv2 = f->u2 | (uint32_t)f->t2 << 8, uv3 = f->u3 | (uint32_t)f->t3 << 8;
                if (!quad) {
                    q[1] = 0x34000000u | s_rgb[f->v0];
                    q[2] = a;
                    q[3] = uv0 | cl << 16;
                    q[4] = s_rgb[f->v1];
                    q[5] = b;
                    q[6] = uv1 | tp << 16;
                    q[7] = s_rgb[f->v2];
                    q[8] = c;
                    q[9] = uv2;
                    link(q, 9, za + zb + 2 * zc);
                    used += 10;
                } else {
                    /* the game's fan A B C, A C D as the GPU's (v0 v1 v2), (v1 v2 v3): B A C D */
                    q[1] = 0x3c000000u | s_rgb[f->v1];
                    q[2] = b;
                    q[3] = uv1 | cl << 16;
                    q[4] = s_rgb[f->v0];
                    q[5] = a;
                    q[6] = uv0 | tp << 16;
                    q[7] = s_rgb[f->v2];
                    q[8] = c;
                    q[9] = uv2;
                    q[10] = s_rgb[f->v3];
                    q[11] = e;
                    q[12] = uv3;
                    link(q, 12, za + zb + zc + zd);
                    used += 13;
                }
                faces++;
            }
        }
    }
    g_srRacerStats[0] = (uint32_t)n;
    g_srRacerStats[1] = faces;
    g_srRacerStats[2] = g_srRacerStats[2] + out;
    g_srRacerStats[3] = g_srRacerStats[3] + full;
    return used;
}

}  // namespace sr
