/*
 * P11 WP2: the front end's menu frames: g_srFront (game/front.c's list of the last present, far to near) as GPU
 * packets in one ordering-table bucket. A sprite (GP0 64h / 65h) after a draw-mode word (E1h: its page and blend
 * mode), a textured quad (2Ch / 2Dh, the blend mode in its page attribute), a flat quad (28h). Semi-transparent
 * packets set bit 25; the UI pages' CLUT words all have bit 15 set, so a blend covers every texel but the key.
 * docs/ps1/ui-layout.md.
 */
#include "render/front.hh"
#include "render/envmap.hh"
#include "render/racers.hh"

#include "psyqo/gte-kernels.hh"
#include "psyqo/gte-registers.hh"

extern "C" int g_sinTable[5120];

namespace sr {

namespace {
inline uint32_t xy(int x, int y) { return (uint32_t)(x & 0xffff) | ((uint32_t)y << 16); }
/* front.h's blend -> the GPU's semi-transparency mode (0 B/2 + F/2, 1 B + F, 3 B + F/4) */
constexpr uint32_t kMode[4] = {0, 0, 1, 3};
}  // namespace

namespace {
using psyqo::GTE::Register;
using psyqo::GTE::Unsafe;

inline int sx(uint32_t v) { return (int16_t)(v & 0xffff); }
inline int sy(uint32_t v) { return (int32_t)v >> 16; }
inline unsigned bucketOf(unsigned z, unsigned last) { return z < 1 ? 1 : z > last ? last : z; }

/* RTPT over n 8-byte vertices (x | y << 16, z | colour << 16: the GTE takes VZ's low half) */
void transform(const uint32_t *v, unsigned n, uint32_t *xy, int32_t *z)
{
    for (unsigned i = 0; i < n; i += 3, v += 6, xy += 3, z += 3) {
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

inline uint32_t chan(int byte) { return (uint32_t)(byte < 0 ? 0 : byte > 255 ? 255 : byte); }

/* one menu model (Draw3DModelD3D's faces): a corner at depth <= 0 or past the far clip drops the face, back faces
 * (cross < 0 as the PC tests it; flag 4 two-sided; flag 2 tests the second half too), all corners past one screen
 * edge; then Gouraud textured triangles and quads (the PC's fan A B C, A C D as the GPU's B A C D) by their mean
 * depth. Corners nearer than the GTE's safe limit or a face larger than the GPU draws are left out. */
unsigned drawModel(const SrFrontModel &m, psyqo::Fragments::ChainEntry *ot, unsigned last, uint32_t *prims,
                   unsigned words, unsigned &faces)
{
    auto pair = [](int32_t lo, int32_t hi) { return (uint32_t)(lo & 0xffff) | ((uint32_t)hi << 16); };
    psyqo::GTE::write<Register::R11R12, Unsafe>(pair(m.r[0], m.r[1]));
    psyqo::GTE::write<Register::R13R21, Unsafe>(pair(m.r[2], m.r[3]));
    psyqo::GTE::write<Register::R22R23, Unsafe>(pair(m.r[4], m.r[5]));
    psyqo::GTE::write<Register::R31R32, Unsafe>(pair(m.r[6], m.r[7]));
    psyqo::GTE::write<Register::R33, Unsafe>((uint32_t)(m.r[8] & 0xffff));
    psyqo::GTE::write<Register::TRX, Unsafe>((uint32_t)m.tr[0]);
    psyqo::GTE::write<Register::TRY, Unsafe>((uint32_t)m.tr[1]);
    psyqo::GTE::write<Register::TRZ, Unsafe>((uint32_t)m.tr[2]);
    psyqo::GTE::write<Register::OFX, Unsafe>((uint32_t)m.ofx);
    psyqo::GTE::write<Register::OFY, Unsafe>((uint32_t)m.ofy);
    psyqo::GTE::write<Register::H, Unsafe>((uint32_t)m.h);
    uint32_t *xy = reinterpret_cast<uint32_t *>(g_srFront3d);
    int32_t *z = reinterpret_cast<int32_t *>(xy + SR_FRONT_3D_VERTS + 3);
    uint32_t *rgb = reinterpret_cast<uint32_t *>(z + SR_FRONT_3D_VERTS + 3);
    const uint32_t *v = static_cast<const uint32_t *>(m.v);
    const unsigned nv = m.nv;
    transform(v, nv, xy, z);
    /* the colours: the vertex's (5 bits a channel as bytes) plus the game's tint, or Radiant Emerald's sines */
    for (unsigned i = 0; i < nv; i++) {
        int c[3];
        if (m.emerald) {
            const int p[3] = {(int16_t)(v[2 * i] & 0xffff), (int16_t)(v[2 * i] >> 16), (int16_t)(v[2 * i + 1] & 0xffff)};
            for (int k = 0; k < 3; k++) c[k] = (g_sinTable[(p[k] + m.em[k]) & 0xFFF] * 0x40 + 0x100020) >> 13;
        } else {
            const uint32_t w = v[2 * i + 1] >> 16;
            for (int k = 0; k < 3; k++) {
                const int b = (int)(w >> (5 * k) & 31);
                int lit = (b << 3 | b >> 2) + m.em[k]; /* the load tint, clamped as ClampColor13 */
                lit = lit > 255 ? 255 : lit;
                c[k] = ((lit << 13) + m.tint[k]) >> 13;
            }
        }
        rgb[i] = chan(c[0]) | chan(c[1]) << 8 | chan(c[2]) << 16;
    }
    const uint8_t *f = static_cast<const uint8_t *>(m.f);
    const uint32_t *tr = static_cast<const uint32_t *>(m.t);
    unsigned used = 0;
    for (unsigned fi = 0; fi < m.nf; fi++, f += 8) {
        const unsigned hi = f[7];
        unsigned ix[4];
        for (int k = 0; k < 4; k++) ix[k] = f[k] | ((hi >> k) & 1) << 8;
        const unsigned flags = f[6];
        const bool quad = flags & 0x80;
        const int nc = quad ? 4 : 3;
        bool bad = false;
        int32_t sum = 0;
        for (int k = 0; k < nc; k++) {
            if (ix[k] >= nv) { bad = true; break; }
            const int32_t zz = z[ix[k]];
            if (zz < 16 || zz > m.far) { bad = true; break; }
            sum += zz;
        }
        if (bad) continue;
        const uint32_t a = xy[ix[0]], b = xy[ix[1]], c = xy[ix[2]], d = quad ? xy[ix[3]] : c;
        if (!(flags & 4)) {
            const int32_t cr = (sy(a) - sy(b)) * (sx(c) - sx(b)) - (sx(a) - sx(b)) * (sy(c) - sy(b));
            if (cr < 0) {
                if (!quad || !(flags & 2)) continue;
                const int32_t c2 = (sy(a) - sy(c)) * (sx(d) - sx(c)) - (sx(a) - sx(c)) * (sy(d) - sy(c));
                if (c2 < 0) continue;
            }
        }
        int x0 = sx(a), x1 = x0, y0 = sy(a), y1 = y0;
        for (uint32_t p : {b, c, d}) {
            const int px = sx(p), py = sy(p);
            x0 = px < x0 ? px : x0, x1 = px > x1 ? px : x1, y0 = py < y0 ? py : y0, y1 = py > y1 ? py : y1;
        }
        if (x1 < 0 || y1 < 0 || x0 > 319 || y0 > 239 || x1 - x0 > 1023 || y1 - y0 > 511) continue;
        const unsigned nw = quad ? 12 : 9;
        if (used + nw + 1 > words) break;
        const uint32_t *t = tr + 3u * (f[4] | (uint32_t)f[5] << 8);
        const uint32_t clut = t[0] & 0xffff0000u, page = t[1] & 0xffff0000u;
        const uint32_t uv0 = t[0] & 0xffff, uv1 = t[1] & 0xffff, uv2 = t[2] & 0xffff, uv3 = t[2] >> 16;
        uint32_t *q = prims + used;
        if (!quad) {
            q[1] = 0x34000000u | rgb[ix[0]], q[2] = a, q[3] = uv0 | clut;
            q[4] = rgb[ix[1]], q[5] = b, q[6] = uv1 | page;
            q[7] = rgb[ix[2]], q[8] = c, q[9] = uv2;
        } else {
            q[1] = 0x3c000000u | rgb[ix[1]], q[2] = b, q[3] = uv1 | clut;
            q[4] = rgb[ix[0]], q[5] = a, q[6] = uv0 | page;
            q[7] = rgb[ix[2]], q[8] = c, q[9] = uv2;
            q[10] = rgb[ix[3]], q[11] = d, q[12] = uv3;
        }
        const unsigned zb = bucketOf((unsigned)(sum / nc) >> 1, last);
        q[0] = (nw << 24) | (ot[zb].head & 0xffffff);
        ot[zb].head = (uint32_t)q & 0xffffff;
        used += nw + 1;
        faces++;
    }
    return used;
}
}  // namespace

unsigned drawFront(psyqo::Fragments::ChainEntry *ot, unsigned buckets, uint32_t *prims, unsigned words)
{
    unsigned used = 0;
    const unsigned last = buckets - 1;
    const int n = g_srFront ? g_srFrontCount : 0;
    /* each primitive in its depth's bucket; a bucket's chain runs from its head, so linking nearest first keeps the
     * sorted order (far first) among the primitives of one bucket */
    for (int i = n - 1; i >= 0; i--) {
        const unsigned idx = g_srFrontOrder[i];
        const SrFrontPrim &o = g_srFront[idx];
        psyqo::Fragments::ChainEntry &bucket = ot[bucketOf(g_srFrontZ[idx], last)];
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
    /* the models' faces after the quads: in a bucket they share, the quads are drawn over them */
    unsigned faces = 0;
    const int nm = g_srFront ? g_srFrontModelCount : 0;
    for (int i = 0; i < nm; i++) used += drawModel(g_srFrontModels[i], ot, last, prims + used, words - used, faces);
    /* the racers on podiums and turntables (RenderCharacterOnPodium): the racers' renderer, in this projection; its
     * buckets are the four corners' SZ (16 x the PC's depth) sum >> 7 = depth / 2 */
    if (g_srFront && g_srFrontPodium && g_srFrontPodiumCount > 0 && used < words) {
        int n = 0;
        while (n < g_srFrontPodiumCount && g_srFrontPodium[n].model) n++;
        psyqo::GTE::write<psyqo::GTE::Register::H, psyqo::GTE::Unsafe>((uint32_t)g_srFrontPodiumProj[0]);
        psyqo::GTE::write<psyqo::GTE::Register::OFX, psyqo::GTE::Unsafe>((uint32_t)g_srFrontPodiumProj[1]);
        psyqo::GTE::write<psyqo::GTE::Register::OFY, psyqo::GTE::Safe>((uint32_t)g_srFrontPodiumProj[2]);
        if (n) used += drawRacers(g_srFrontPodium, n, ot, last + 1, prims + used, words - used, 65535, 7);
    }
    /* the title's PRESS START BUTTON (RenderTitleLogo): one Gouraud textured quad */
    if (g_srFront && g_srFrontLogo.active && used + 13 <= words) {
        const SrFrontLogo &l = g_srFrontLogo;
        uint32_t *q = prims + used;
        for (int k = 0; k < 4; k++) {
            q[1 + 3 * k] = (k == 0 ? 0x3c000000u : 0) | l.bgr[k];
            q[2 + 3 * k] = xy(l.x[k], l.y[k]);
            q[3 + 3 * k] = l.u[k] | (uint32_t)l.v[k] << 8;
        }
        q[3] |= (uint32_t)l.clut << 16;
        q[6] |= (uint32_t)l.tpage << 16;
        psyqo::Fragments::ChainEntry &b = ot[bucketOf(l.bucket, last)];
        q[0] = (12u << 24) | (b.head & 0xffffff);
        b.head = (uint32_t)q & 0xffffff;
        used += 13;
    }
    /* RenderEnvMappedModel3D: the title's "R" (EMSONICR) or the results' trophy (NO<place>): its triangles far to
     * near in the bucket of its depth */
    if (g_srFront && g_srFrontEnv.active && used < words) {
        const EnvTex tx = {g_srFrontEnvTex[0], g_srFrontEnvTex[1], 0, 0, 0, 128};
        used += drawEnvModel(g_srFrontEnv, tx,
                             ot[bucketOf((unsigned)g_srFrontEnv.zBase >> 1, last)], prims + used, words - used);
    }
    g_srFrontStats[4] = g_srFrontStats[4] + faces;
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
