/* P09 WP4: render/envmap.hh. RenderEnvMappedModel3D (title_render.c, FUN_00468744) for the "R", in the game's
 * integer maths:
 *   - the matrix from the sine table (>> 2: 4096 = 1), a vertex at (x / 8, -y / 8, z / 8) rotated, zBase added, and
 *     projected with the display's centre and scales (g_disp*, 640 x 480 units; halved here);
 *   - triangles culled as the game does: a corner nearer than -zNearBias, back facing, all corners off one edge;
 *   - EnvMapComputeVertexUV: the view vector is (0, 0, -z) for every vertex (the model's camera offsets are zero), so
 *     it normalises to (0, 0, -4096) and the reflection reduces to the rotated normal's z; its two square roots are
 *     integer ones (isqrt32). u, v in 16.16 texels of the 128 x 128 env map: the atlas holds it at half size;
 *   - colour: red (255, 0, 0) on the letter's faces, blue (0, 0, 255) on its sides (gen/srenvmap.h), drawn
 *     ADD_SIGNED on the PC (texel + c - 1/2). As the water (world.cpp): the textured triangle modulates by
 *     min(c, 128) (red: the texel's red as it is, green and blue gone) and an untextured additive triangle over it
 *     adds max(c - 128, 0) (+127 red). The textured triangle's page word carries ABR 1 (B + F) for the one after it;
 *     opaque itself, it ignores it;
 *   - the PC clears the depth buffer first and depth-tests the triangles: here they go far to near in 128 depth
 *     buckets (an insertion sort cost about 45 lines). */
#define SR_ENV_DEFINE /* the "R"'s tables are defined here (gen/srenvmap.h, first included through envmap.hh) */
#include "render/envmap.hh"

#include "game/envmap.h"
#include "gen/srhud.h"

extern "C" {
extern int g_sinTable[];
extern int g_dispCenterX, g_dispCenterY, g_dispProjScaleX, g_dispProjScaleY;
extern int g_clipLeft, g_clipRight, g_clipTop, g_clipBottom;
}

namespace sr {
namespace {

struct EnvV {
    int32_t z;      /* camera depth (the game's vtx[8]) */
    int16_t sx, sy; /* 640 x 480 */
    uint8_t u, v;   /* env map texels (EnvTex) */
};
static_assert(SR_ENV_R_VERTICES <= SR_ENV_MAX_VERTICES && SR_ENV_R_TRIANGLES <= SR_ENV_MAX_TRIANGLES, "R size");
EnvV s_v[SR_ENV_MAX_VERTICES];
uint32_t s_uvDone[(SR_ENV_MAX_VERTICES + 31) / 32]; /* the vertices whose UV this frame has */
/* far to near: 128 buckets of 8 units of the three corners' depth sum around 3 zBase (the R spans about +-330) */
constexpr int kEnvBuckets = 128;
int16_t s_head[kEnvBuckets], s_next[SR_ENV_MAX_TRIANGLES];
const SrEnvMesh kR = {SR_ENV_R_VERTICES, SR_ENV_R_TRIANGLES, srEnvRVertex, &srEnvRTriangle[0][0], srEnvRRed};

/* floor(sqrt(n)), 32-bit: the game's (int)sqrtf differs by at most 1 at these sizes, and this is drawing only (a
 * texel at most; sr_sqrtF's exact float rounding cost about 250 lines a frame here) */
inline uint32_t isqrt32(uint32_t n) {
    uint32_t root = 0, bit = 1u << 30;
    while (bit > n) bit >>= 2;
    while (bit) {
        if (n >= root + bit) n -= root + bit, root = (root >> 1) + bit;
        else root >>= 1;
        bit >>= 2;
    }
    return root;
}

/* sqrt(16 i) for the reflection's scale (its argument is 0..16384): within a texel of the 128-texel map */
struct SqrtTab {
    uint8_t v[1025];
    constexpr SqrtTab() : v() {
        for (uint32_t i = 0; i < 1025; i++) {
            uint32_t r = 0;
            while ((r + 1) * (r + 1) <= 16 * i) r++;
            v[i] = (uint8_t)r;
        }
    }
};
constexpr SqrtTab kSqrt16;

inline int32_t sinT(int a) { return g_sinTable[a & 4095]; }
inline int32_t cosT(int a) { return g_sinTable[(a & 4095) + 1024]; }

/* EnvMapComputeVertexUV with the view vector (0, 0, -4096): -> half-size texels */
void envUV(const int32_t *m, const SrEnvVertex &p, const EnvTex &tx, uint8_t &uo, uint8_t &vo) {
    const int32_t nx = p.nx, ny = -p.ny, nz = p.nz;
    const int32_t tn0 = (nx * m[0] + ny * m[4] + nz * m[8]) / 4096;
    const int32_t tn1 = (nx * m[1] + ny * m[5] + nz * m[9]) / 4096;
    const int32_t tn2 = (nx * m[2] + ny * m[6] + nz * m[10]) / 4096;
    const int32_t dot = (tn2 * -4096) / 4096;
    int32_t u, v;
    if (dot >= 0) {
        const int32_t refX = (tn0 * dot) / 2048, refY = (tn1 * dot) / 2048, refZ = (tn2 * dot) / 2048 + 4096;
        const int32_t mag = (int32_t)isqrt32((uint32_t)(refX * refX + refY * refY)) + 1;
        const int32_t normX = (refX * 4096) / mag, normY = (-refY * 4096) / mag;
        int32_t arg = refZ * 2 + 0x2000;
        arg = arg < 0 ? 0 : arg > 16384 ? 16384 : arg;
        const int32_t scale = kSqrt16.v[arg >> 4];
        u = normX * scale * 8 + 0x400000;
        v = normY * scale * 8 + 0x400000;
    } else {
        u = v = 0x1000 * 0x400 + 0x200; /* the reflection is (0, 0, 4096): normX = normY = 0 */
    }
    int32_t tu = (u >> 16) >> tx.shift, tv = (v >> 16) >> tx.shift;
    tu = tu < 0 ? 0 : tu > tx.size - 1 ? tx.size - 1 : tu;
    tv = tv < 0 ? 0 : tv > tx.size - 1 ? tx.size - 1 : tv;
    uo = (uint8_t)(tx.au + tu), vo = (uint8_t)(tx.av + tv);
}

inline uint32_t xy(int x, int y) { return (uint32_t)(x & 0xffff) | ((uint32_t)(y & 0xffff) << 16); }

}  // namespace

unsigned drawEnvR(psyqo::Fragments::ChainEntry &front, uint32_t *prims, unsigned words) {
    /* the HUD atlas's env map: the course's NO<n>.RAW at half size */
    static constexpr EnvTex kHud = {SR_HUD_ATLAS_TPAGE, SR_HUD_EMAP_CLUT, SR_HUD_EMAP_AU, SR_HUD_EMAP_AV, 1,
                                    SR_HUD_EMAP_SIZE};
    return drawEnvModel(g_srEnvR, kHud, front, prims, words);
}

unsigned drawEnvModel(const SrEnvCall &c, const EnvTex &tx, psyqo::Fragments::ChainEntry &front, uint32_t *prims,
                      unsigned words) {
    if (!c.active) return 0;
    const SrEnvMesh &mesh = c.mesh ? *c.mesh : kR;
    if (mesh.nv > SR_ENV_MAX_VERTICES || mesh.nt > SR_ENV_MAX_TRIANGLES) return 0;
    const SrEnvVertex *const V = mesh.v;
    const uint8_t *const Tr = mesh.t;
    /* the matrix (the game's mat[], column-major with a 4-int stride) */
    const int32_t sA = sinT(c.rotA) >> 2, cA = cosT(c.rotA) >> 2, sB = sinT(c.rotB) >> 2, cB = cosT(c.rotB) >> 2;
    const int32_t sC = sinT(c.rotC) >> 2, cC = cosT(c.rotC) >> 2;
    int32_t m[12] = {};
    m[0] = (cC * cB) >> 12;
    m[1] = (((sC * cB) >> 12) * cA + sB * sA) >> 12;
    m[2] = ((-sB) * cA + ((sC * cB) >> 12) * sA) >> 12;
    m[4] = -sC;
    m[5] = (cC * cA) >> 12;
    m[6] = (cC * sA) >> 12;
    m[8] = (sB * cC) >> 12;
    m[9] = (((sB * sC) >> 12) * cA - cB * sA) >> 12;
    m[10] = (cB * cA + sA * ((sB * sC) >> 12)) >> 12;
    /* vertices */
    for (int i = 0; i < mesh.nv; i++) {
        const SrEnvVertex &p = V[i];
        const int32_t rx = p.x / 8, ry = -p.y / 8, rz = p.z / 8;
        EnvV &o = s_v[i];
        o.z = c.zBase + (rx * m[2] + ry * m[6] + rz * m[10]) / 4096;
        if (o.z > 0) {
            const int32_t xc = c.xOff + (rx * m[0] + ry * m[4] + rz * m[8]) / 4096;
            const int32_t yc = c.yOff + (rx * m[1] + ry * m[5] + rz * m[9]) / 4096;
            o.sx = (int16_t)(g_dispCenterX + (xc * g_dispProjScaleX) / o.z);
            o.sy = (int16_t)(g_dispCenterY - (yc * g_dispProjScaleY) / o.z);
        }
    }
    /* the game's culls, then far to near */
    int n = 0;
    for (auto &w : s_uvDone) w = 0;
    for (auto &h : s_head) h = -1;
    const int32_t keyLo = 3 * c.zBase - 4 * kEnvBuckets;
    for (int t = 0; t < mesh.nt; t++) {
        const EnvV &a = s_v[Tr[3 * t]], &b = s_v[Tr[3 * t + 1]], &d = s_v[Tr[3 * t + 2]];
        if (a.z + c.zNearBias < 1 || b.z + c.zNearBias < 1 || d.z + c.zNearBias < 1) continue;
        if ((a.sy - b.sy) * (d.sx - b.sx) - (d.sy - b.sy) * (a.sx - b.sx) < 0) continue;
        if (a.sx < g_clipLeft && b.sx < g_clipLeft && d.sx < g_clipLeft) continue;
        if (a.sx > g_clipRight && b.sx > g_clipRight && d.sx > g_clipRight) continue;
        if (a.sy < g_clipTop && b.sy < g_clipTop && d.sy < g_clipTop) continue;
        if (a.sy > g_clipBottom && b.sy > g_clipBottom && d.sy > g_clipBottom) continue;
        for (int e = 0; e < 3; e++) { /* UVs only for the corners of drawn triangles */
            const int vi = Tr[3 * t + e];
            if (s_uvDone[vi >> 5] & (1u << (vi & 31))) continue;
            s_uvDone[vi >> 5] |= 1u << (vi & 31);
            envUV(m, V[vi], tx, s_v[vi].u, s_v[vi].v);
        }
        int32_t bk = (a.z + b.z + d.z - keyLo) >> 3;
        bk = bk < 0 ? 0 : bk >= kEnvBuckets ? kEnvBuckets - 1 : bk;
        s_next[t] = s_head[bk], s_head[bk] = (int16_t)t;
        n++;
    }
    /* linked nearest first, so the farthest is drawn first (a bucket draws its last link first); a white mesh is the
     * textured triangle alone (MODULATE by white: the texel as it is) */
    const bool white = !mesh.red;
    const unsigned stride = white ? 10 : 17;
    uint32_t *q = prims;
    int bk = 0, t = -1;
    for (int k = 0; k < n && (unsigned)(q - prims) + stride <= words; k++) {
        t = t >= 0 ? s_next[t] : -1;
        while (t < 0) t = s_head[bk++];
        uint32_t w[3];
        uint32_t *a = q + 10; /* the add, linked first: drawn after the textured triangle */
        for (int e = 0; e < 3; e++) {
            const int vi = Tr[3 * t + e];
            const EnvV &p = s_v[vi];
            const bool red = !white && ((mesh.red[vi >> 5] >> (vi & 31)) & 1);
            q[1 + 3 * e] = (e == 0 ? 0x34000000u : 0) | (white ? 0x808080u : red ? 0x000080u : 0x800000u);
            q[2 + 3 * e] = xy(p.sx >> 1, p.sy >> 1);
            w[e] = (uint32_t)p.u | ((uint32_t)p.v << 8);
            if (!white) {
                a[1 + 2 * e] = (e == 0 ? 0x32000000u : 0) | (red ? 0x00007fu : 0x7f0000u);
                a[2 + 2 * e] = q[2 + 3 * e];
            }
        }
        q[3] = w[0] | ((uint32_t)tx.clut << 16);
        q[6] = w[1] | ((uint32_t)(tx.tpage | 0x20u) << 16);
        q[9] = w[2];
        if (!white) {
            a[0] = (6u << 24) | (front.head & 0xffffff);
            front.head = (uint32_t)a & 0xffffff;
        }
        q[0] = (9u << 24) | (front.head & 0xffffff);
        front.head = (uint32_t)q & 0xffffff;
        q += stride;
    }
    return (unsigned)(q - prims);
}

}  // namespace sr
