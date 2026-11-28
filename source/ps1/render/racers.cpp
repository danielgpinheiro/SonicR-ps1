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
/* per vertex after RTPT: which tests it fails, so a face takes one AND (all corners: far, off one edge) and one OR
 * (any corner: near, outside the box where no face can be too big) instead of the tests on every corner */
uint8_t s_code[kMaxVerts + 3];
enum : uint8_t { kFar = 1, kLeft = 2, kRight = 4, kTop = 8, kBottom = 16, kNear = 32, kUnsafe = 64 };
/* the course tint as tables (UpdateVertexLightingPhase: 5-bit channel -> 8 bits + tint, clamped, halved) */
uint32_t s_tint[3][32];
int s_tintKey = -1;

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

/* the tinted lighting byte as the GPU colour (P09): the PC draws texel + colour - 1/2 (ADD_SIGNED), the GPU
 * texel x colour / 128, so 128 = the texel as it is in both (docs/ps1/look.md) */
inline uint32_t gpuColour(uint32_t w) { return ((w & 31) << 3) | ((w & 0x3e0) << 6) | ((w & 0x7c00) << 9); }

void codes(unsigned first, unsigned n, int32_t farSz) {
    for (unsigned i = first; i < first + n; i++) {
        const uint32_t xy = s_xy[i];
        const int x = sx(xy), y = sy(xy);
        const int32_t z = s_z[i];
        uint32_t c = z > farSz ? kFar : 0;
        c |= x < 0 ? kLeft : 0;
        c |= x > 319 ? kRight : 0;
        c |= y < 0 ? kTop : 0;
        c |= y > 239 ? kBottom : 0;
        c |= z < kNearSz ? kNear : 0;
        /* a corner inside x -352..671, y -136..375 (a box 1,023 x 511 around the screen): a face of such corners is
         * never too big (tooBig's width and height tests); outside it, tooBig decides */
        c |= (unsigned)(x + 352) > 1023u || (unsigned)(y + 136) > 511u ? kUnsafe : 0;
        s_code[i] = (uint8_t)c;
    }
}

inline int32_t cross(uint32_t a, uint32_t b, uint32_t c) {
    return (sy(b) - sy(a)) * (sx(c) - sx(a)) - (sy(c) - sy(a)) * (sx(b) - sx(a));
}

__attribute__((noinline)) bool tooBig(uint32_t a, uint32_t b, uint32_t c) {
    int x0 = sx(a), x1 = sx(a), y0 = sy(a), y1 = sy(a);
    for (uint32_t p : {b, c}) {
        const int x = sx(p), y = sy(p);
        x0 = x < x0 ? x : x0, x1 = x > x1 ? x : x1, y0 = y < y0 ? y : y0, y1 = y > y1 ? y : y1;
    }
    return x1 - x0 > 1023 || y1 - y0 > 511 || x1 < 0 || y1 < 0 || x0 > 319 || y0 > 239;
}

struct FaceCtx {
    uint32_t *q, *qEnd;
    psyqo::Fragments::ChainEntry *ot;
    int32_t last, mirror; /* mirror: -1 flips the back-face sign (the game's mirror mode), else 0 */
    unsigned shift;       /* the four corners' SZ sum to a bucket (kOtShift in a race) */
    unsigned faces, out, full;
};

constexpr uint32_t kClutHi[2] = {kClut[0] << 16, kClut[1] << 16}, kTpageHi[2] = {kTpage[0] << 16, kTpage[1] << 16};

/* A limb's faces (RenderCharacterD3D's rules, see the top). A face is five words (pack sections are 4-aligned,
 * pack_core.c): v0 | v1 << 16, v2 | v3 << 16, the four uv pairs (u | t << 8, the GPU's own halfword) two a word,
 * then page | flags << 8. */
__attribute__((noinline)) void limbFaces(const SrCharFace *f, unsigned n, FaceCtx &cx) {
    static_assert(sizeof(SrCharFace) == 20, "SrCharFace: 5 words");
    const uint32_t *__restrict xy = s_xy;
    const uint8_t *__restrict code = s_code;
    const uint32_t *__restrict rgb = s_rgb;
    const int32_t m = cx.mirror;
    uint32_t *q = cx.q;
    unsigned faces = 0, out = 0, full = 0;
    for (const SrCharFace *fe = f + n; f < fe; f++) {
        const uint32_t *w = reinterpret_cast<const uint32_t *>(f);
        const uint32_t w0 = w[0], w1 = w[1];
        const unsigned i0 = w0 & 0xffff, i1 = w0 >> 16, i2 = w1 & 0xffff, i3 = w1 >> 16;
        const uint32_t c0 = code[i0], c1 = code[i1], c2 = code[i2];
        if (c0 & c1 & c2 & kFar) continue;
        const uint32_t pf = w[4], flags = pf >> 8 & 0xff;
        const uint32_t a = xy[i0], b = xy[i1], c = xy[i2], e = xy[i3];
        if (!(flags & 4)) {
            /* the game's test (x > 0 = back face; mirror mode: x < 0) */
            if (((cross(a, b, c) ^ m) - m) > 0) {
                if ((flags & 3) != 3) continue;
                if (((cross(a, c, e) ^ m) - m) > 0) continue;
            }
        }
        const bool quad = flags & 1;
        const uint32_t c3 = quad ? code[i3] : 0;
        /* tooBig(a, b, c) / (a, c, e): off screen (all three past one edge) or too big; near: any corner */
        const uint32_t any = c0 | c1 | c2 | c3;
        constexpr uint32_t kEdges = kLeft | kRight | kTop | kBottom;
        bool drop;
        if (any & kNear) drop = true;
        else if (any & kUnsafe) drop = tooBig(a, b, c) || (quad && tooBig(a, c, e));
        else drop = (c0 & c1 & c2 & kEdges) || (quad && (c0 & c2 & c3 & kEdges));
        if (drop) {
            out++;
            continue;
        }
        if (q + 13 > cx.qEnd) {
            full++;
            continue;
        }
        const uint32_t page = pf & 1;
        int32_t sum;
        uint32_t nw;
        if (!quad) {
            q[1] = 0x34000000u | rgb[i0];
            q[2] = a;
            const uint32_t uv01 = w[2];
            q[3] = (uv01 & 0xffff) | kClutHi[page];
            q[4] = rgb[i1];
            q[5] = b;
            q[6] = (uv01 >> 16) | kTpageHi[page];
            q[7] = rgb[i2];
            q[8] = c;
            q[9] = w[3] & 0xffff;
            sum = s_z[i0] + s_z[i1] + 2 * s_z[i2];
            nw = 9;
        } else {
            /* the game's fan A B C, A C D as the GPU's (v0 v1 v2), (v1 v2 v3): B A C D */
            q[1] = 0x3c000000u | rgb[i1];
            q[2] = b;
            const uint32_t uv01 = w[2], uv23 = w[3];
            q[3] = (uv01 >> 16) | kClutHi[page];
            q[4] = rgb[i0];
            q[5] = a;
            q[6] = (uv01 & 0xffff) | kTpageHi[page];
            q[7] = rgb[i2];
            q[8] = c;
            q[9] = uv23 & 0xffff;
            q[10] = rgb[i3];
            q[11] = e;
            q[12] = uv23 >> 16;
            sum = s_z[i0] + s_z[i1] + s_z[i2] + s_z[i3];
            nw = 12;
        }
        int32_t z = sum >> cx.shift;
        z = z < 1 ? 1 : z > cx.last ? cx.last : z;
        q[0] = (nw << 24) | (cx.ot[z].head & 0xffffff);
        cx.ot[z].head = (uint32_t)q & 0xffffff;
        q += nw + 1;
        faces++;
    }
    cx.q = q;
    cx.faces += faces, cx.out += out, cx.full += full;
}

}  // namespace

unsigned drawRacers(const SrRacerDraw *d, int n, psyqo::Fragments::ChainEntry *ot, unsigned buckets,
                    uint32_t *prims, unsigned words, int32_t farSz, unsigned otShift) {
    FaceCtx fc;
    fc.q = prims, fc.qEnd = prims + words, fc.ot = ot, fc.last = (int32_t)buckets - 1;
    fc.faces = fc.out = fc.full = 0;
    fc.shift = otShift;
    for (int r = 0; r < n; r++) {
        const SrRacerDraw &rd = d[r];
        fc.mirror = rd.mirror ? -1 : 0;
        const SrRacerModel &m = *rd.model;
        const unsigned nv = m.info->nverts < kMaxVerts ? m.info->nverts : kMaxVerts;
        /* this frame's colours: the lighting row, plus the course's tint (UpdateVertexLightingPhase); D63: untinted,
         * each drawn limb converts its own vertices below (a far racer's LOD skips most of them) */
        if (rd.tint) {
            const int key = (rd.tr & 0x3ff) | (rd.tg & 0x3ff) << 10 | (rd.tb & 0x3ff) << 20;
            if (key != s_tintKey) {
                const int t[3] = {rd.tr, rd.tg, rd.tb};
                for (int k = 0; k < 3; k++)
                    for (int c = 0; c < 32; c++) {
                        int b = (c << 3 | c >> 2) + t[k];
                        b = b < 0 ? 0 : b > 255 ? 255 : b;
                        s_tint[k][c] = (uint32_t)b << (8 * k);
                    }
                s_tintKey = key;
            }
            for (unsigned i = 0; i < nv; i++) {
                const uint32_t w = rd.light[i];
                s_rgb[i] = s_tint[0][w & 31] | s_tint[1][w >> 5 & 31] | s_tint[2][w >> 10 & 31];
            }
        }
        for (unsigned l = 0; l < rd.nlimbs; l++) {
            const SrCharLimb &L = m.limbs[l];
            if (rd.lodCut && L.fcount < rd.lodCut) continue;
            if (!L.vcount || L.vfirst + L.vcount > nv) continue;
            setLimb(rd.limb[l]);
            if (!rd.tint) {
                const uint16_t *lt = rd.light + L.vfirst;
                uint32_t *o = s_rgb + L.vfirst;
                for (unsigned i = 0; i < L.vcount; i++) o[i] = gpuColour(lt[i]);
            }
            transform(m.verts + L.vfirst, L.vcount, s_xy + L.vfirst, s_z + L.vfirst);
            codes(L.vfirst, L.vcount, farSz);
            limbFaces(m.faces + L.ffirst, L.fcount, fc);
        }
    }
    g_srRacerStats[0] = (uint32_t)n;
    g_srRacerStats[1] = fc.faces;
    g_srRacerStats[2] = g_srRacerStats[2] + fc.out;
    g_srRacerStats[3] = g_srRacerStats[3] + fc.full;
    return (unsigned)(fc.q - prims);
}

}  // namespace sr
