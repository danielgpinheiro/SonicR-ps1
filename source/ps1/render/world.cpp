/*
 * World renderer (P05, PS1/docs/ports/sonic-r/execution/p05-world-renderer.md): track parts and decorations of a
 * course pack through the GTE, the game's culling rules (render_track_sdl.c RenderTrackD3D), raw GP0 packets
 * linked into an ordering table.
 *
 * Camera (the game's, verified by tools/ps1/srconv/preview.py against the oracle):
 *   cx = (m00 dx + m20 dz) >> 12            (the game drops m10 dy from X)
 *   cy = (m01 dx + m11 dy + m21 dz) >> 12
 *   cz = (m02 dx + m12 dy + m22 dz) >> 12
 *   screen = 160 + 256 cx / cz, 120 - 256 cy / cz        (320x240)
 * On the GTE: rotation = those rows times 4 with the y row negated (screen y grows down), translation per object
 * R (origin - camera) computed on the CPU in 32 bits, vertices local 16-bit, H = 256, offset (160, 120). The factor
 * 4 keeps the GTE's divide from saturating until 32 world units from the eye (SZ < H / 2 = 128); SZ, the far test
 * and the ordering-table depth are in those quarter units.
 *
 * Per object (part: origin; decoration: position): hidden if radius = 0xFFFF; skipped past the far distance, behind
 * the eye, or when its projected sphere misses the screen (the game's tests, same order, cross-multiplied). The
 * object's vertices go through RTPT three at a time, nothing else per vertex. Per face, cheapest test first: a
 * vertex past the far distance (the game's rule: skipped), every vertex nearer than the near limit (gone), some
 * (clip path), back face (the game's cross product and flags: runtime flags = file flags * 2 | quad, bit 1 retry on
 * (v0, v2, v3), bit 2 no cull), off the screen, too large for the GPU or strongly foreshortened near the eye (clip
 * path), else a GP0 3Ch / 2Ch (flat) / 34h packet.
 *
 * Clip path (WP3): the corners again through RTPS for their camera-space position (MAC1-3), pieces split at
 * midpoints in camera space and tested against the view frustum before any division; a piece crossing the near
 * plane (32 world units, the GTE's limit) is clipped (Sutherland-Hodgman) and projected on the CPU.
 *
 * Slot order (asset-format.md): a strip face f uses vertices 2f, 2f+1, 2f+3, 2f+2 as slots 0..3; the GPU's quad
 * order A B C D is slots 0, 1, 3, 2. Static decorations are pivot + local on every course (track_geometry.c
 * InitTrackObjectModes), culled at their position. Rotating ones (the game's mode 2, Deco flags bit 0) are
 * L(yaw, pitch, roll) local + pivot, culled at the pivot, L built as RenderTrackD3D builds it (the game's sine
 * table >> 2) and composed into the GTE rotation (view rows x 4, then L); their angles come from the game's logic
 * each frame (camera_per_track.c AnimateTrackObjects_*): until it runs, the bench draws the pack's starting angles.
 */
#include "world.hh"

#include <psyqo/fixed-point.hh>
#include <psyqo/gte-registers.hh>

#include "srbuild.h"

volatile uint32_t g_srWorld[sr::kWdCount];
#if SR_PERF
#include "../platform/perf.hh"
/* PERF build: lines spent per section of draw(), last frame: object tests, transforms, faces (fast path), clip
 * path, the whole of draw() (sections telescoped from one free-running counter, so they sum to the total). */
volatile uint32_t g_srWorldLines[5];
#define SR_LAP(k)                          \
    do {                                   \
        const uint16_t now_ = lines();     \
        lap[k] += (uint16_t)(now_ - mark); \
        mark = now_;                       \
    } while (0)
#else
#define SR_LAP(k) \
    do {          \
    } while (0)
#endif

namespace sr {

namespace {

using psyqo::GTE::Register;
using psyqo::GTE::Unsafe;

constexpr int32_t kNearSz = 128;    /* H / 2: nearer, the GTE's projection saturates; also the clip plane */
constexpr unsigned kMaxVerts = 320; /* a decoration has up to 315 vertices (Resort Island) */
constexpr unsigned kOtShift = 6;    /* sum of four SZ -> bucket: 4 * 4 * depth / 64 = depth / 4 */
constexpr int kScreenW = 320, kScreenH = 240;

/* Clip path. Faces nearer than kAffineZ whose screen span exceeds kAffineSpan and whose depth varies by more than
 * half are split for perspective (the GPU maps textures affinely); at most kMaxDepth levels (64 pieces). */
constexpr int32_t kClipZ = kNearSz;  /* quarter units: 32 world units */
constexpr int32_t kAffineZ = 2400;   /* quarter units: 600 world units */
constexpr int kAffineSpan = 96;      /* pixels, width + height */
constexpr unsigned kAffineDepth = 2; /* perspective splits stop here; size and near splits go to kMaxDepth */
constexpr unsigned kMaxDepth = 3;

enum : uint32_t { kLeft = 1, kRight = 2, kTop = 4, kBottom = 8, kNear = 16 };

/* The game's sine table (source/sdl/src/sin_table_data.h: trunc(sin * 16384), cos = sin + 1024), as 16 bits.
 * P06 links the game's own g_sinTable and this copy goes. */
const int16_t kSin[5120] =
#include "../../sdl/src/sin_table_data.h"
    ;

uint32_t s_xy[kMaxVerts + 3];
int32_t s_z[kMaxVerts + 3];

inline uint32_t gpuColour(uint32_t w) { return ((w & 31) << 2) | ((w & 0x3e0) << 5) | ((w & 0x7c00) << 8); }
inline int sx(uint32_t xy) { return (int16_t)(xy & 0xffff); }
inline int sy(uint32_t xy) { return (int32_t)xy >> 16; }
inline uint32_t uv(const SrTexRef &t, unsigned k) {
    const uint8_t *p = &t.u0 + 2 * k;
    return p[0] | (p[1] << 8);
}

/* The game's cross product (render_track_internal.h TrackBackfaceCross): negative = back face. */
inline int32_t cross(uint32_t a, uint32_t b, uint32_t c) {
    return (sy(a) - sy(b)) * (sx(c) - sx(b)) - (sx(a) - sx(b)) * (sy(c) - sy(b));
}

/* RTPT over n vertices (8-byte SrVertex: VXY = word 0, VZ = low half of word 1) -> s_xy, s_z. Reads up to two
 * vertices past the end (inside the pack or the arena; never stored past s_xy[kMaxVerts + 2]). */
void transform(const SrVertex *v, unsigned n) {
    uint32_t *xy = s_xy;
    int32_t *z = s_z;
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

struct Ctx {
#if SR_PERF
    uint32_t slowLines;
#endif
    int32_t far4;
    psyqo::Fragments::ChainEntry *ot;
    unsigned otLast;
    uint32_t *prims;
    unsigned used, words;
    unsigned faces, flat, back, far, near, big, split, slowPrims, clipDrop, cells;
    const SrVertex *verts; /* the current object's vertices (colours; the clip path reloads its corners) */
};

/* The game's object test (render_track_sdl.c: past the far distance, behind the eye, projected sphere off the
 * screen), its projections cross-multiplied instead of divided (the same decision up to the game's rounding). */
bool objectVisible(const Camera &c, int32_t ox, int32_t oy, int32_t oz, int32_t radius) {
    const int32_t dx = ox - c.x, dy = oy - c.y, dz = oz - c.z;
    int32_t cz = (c.m[6] * dx + c.m[7] * dy + c.m[8] * dz) >> 12;
    if (cz - radius > c.far8) return false;
    if (cz < -radius) return false;
    if (cz < 1) cz = 1;
    const int32_t cx = (c.m[0] * dx + c.m[1] * dy + c.m[2] * dz) >> 12;
    /* 160 + 256 (cx -+ r) / cz beyond 319 or below 0 */
    if (256 * (cx - radius) > (kScreenW / 2 - 1) * cz || 256 * (cx + radius) < -(kScreenW / 2) * cz) return false;
    const int32_t cy = (c.m[3] * dx + c.m[4] * dy + c.m[5] * dz) >> 12;
    /* 120 - 256 (cy +- r) / cz beyond 239 or below 0 */
    if (-256 * (cy + radius) > (kScreenH / 2 - 1) * cz || 256 * (cy - radius) > (kScreenH / 2) * cz) return false;
    return true;
}

/* GTE translation for an object whose vertices are relative to `origin`: (R d) >> 12 times 4 (quarter units). */
void translate(const Camera &c, int32_t ox, int32_t oy, int32_t oz) {
    const int32_t dx = ox - c.x, dy = oy - c.y, dz = oz - c.z;
    psyqo::GTE::write<Register::TRX, Unsafe>((uint32_t)((c.m[0] * dx + c.m[2] * dz) >> 10));
    psyqo::GTE::write<Register::TRY, Unsafe>((uint32_t)((-(c.m[3] * dx + c.m[4] * dy + c.m[5] * dz)) >> 10));
    psyqo::GTE::write<Register::TRZ, Unsafe>((uint32_t)((c.m[6] * dx + c.m[7] * dy + c.m[8] * dz) >> 10));
}

/* GTE rotation from nine 4.12 entries, rows x, y, z. */
void setRotation(const int32_t *r) {
    auto pair = [](int32_t lo, int32_t hi) { return (uint32_t)(lo & 0xffff) | ((uint32_t)hi << 16); };
    psyqo::GTE::write<Register::R11R12, Unsafe>(pair(r[0], r[1]));
    psyqo::GTE::write<Register::R13R21, Unsafe>(pair(r[2], r[3]));
    psyqo::GTE::write<Register::R22R23, Unsafe>(pair(r[4], r[5]));
    psyqo::GTE::write<Register::R31R32, Unsafe>(pair(r[6], r[7]));
    psyqo::GTE::write<Register::R33, Unsafe>((uint32_t)r[8]);
}

/* The game's mode-2 local rotation (render_track_sdl.c, binary 0x45360C), composed after the view rows `v`. */
void composeEuler(int32_t *out, const int32_t *v, int yaw, int pitch, int roll) {
    auto sn = [](int a) { return (int32_t)kSin[a & 0xfff] >> 2; };
    auto cs = [](int a) { return (int32_t)kSin[(a & 0xfff) + 1024] >> 2; };
    const int32_t sinY = sn(yaw), cosY = cs(yaw), cosR = cs(roll), sinR = sn(roll);
    const int32_t sinP2 = sn(pitch), cosP2 = cs(pitch);
    const int32_t cYsR = (-(cosY * sinR)) >> 12;
    const int32_t sRsY = (sinR * sinY) >> 12;
    const int32_t L[9] = {
        (cosR * cosP2) >> 12, (cYsR * cosP2 + sinY * sinP2) >> 12, (cosY * sinP2 + sRsY * cosP2) >> 12,
        sinR, (cosY * cosR) >> 12, (-(sinY * cosR)) >> 12,
        (-(cosR * sinP2)) >> 12, (sinY * cosP2 - cYsR * sinP2) >> 12, (cosP2 * cosY - sinP2 * sRsY) >> 12,
    };
    for (unsigned r = 0; r < 3; r++)
        for (unsigned c = 0; c < 3; c++)
            out[3 * r + c] = (v[3 * r] * L[c] + v[3 * r + 1] * L[3 + c] + v[3 * r + 2] * L[6 + c]) >> 12;
}

inline void link(Ctx &x, uint32_t *q, unsigned words, int32_t z) {
    z >>= kOtShift;
    if (z < 1) z = 1;
    if (z > (int32_t)x.otLast) z = x.otLast;
    q[0] = (words << 24) | (x.ot[z].head & 0xffffff);
    x.ot[z].head = (uint32_t)q & 0xffffff;
}

struct Bbox {
    int minx, maxx, miny, maxy;
};
inline Bbox bbox(const uint32_t *xy, unsigned n) {
    Bbox b = {sx(xy[0]), sx(xy[0]), sy(xy[0]), sy(xy[0])};
    for (unsigned k = 1; k < n; k++) {
        const int px = sx(xy[k]), py = sy(xy[k]);
        if (px < b.minx) b.minx = px;
        if (px > b.maxx) b.maxx = px;
        if (py < b.miny) b.miny = py;
        if (py > b.maxy) b.maxy = py;
    }
    return b;
}
inline bool offScreen(const Bbox &b) {
    return b.maxx < 0 || b.maxy < 0 || b.minx > kScreenW - 1 || b.miny > kScreenH - 1;
}
inline bool tooBig(const Bbox &b) { return b.maxx - b.minx >= 1024 || b.maxy - b.miny >= 512; }

/* ---- clip path ------------------------------------------------------------------------------------------- */

/* A vertex of the clip path: camera space in quarter units (the GTE's rows), texture and colour times 16. */
struct CV {
    int32_t x, y, z, u, v, r, g, b;
};

/* Camera-space position of a local vertex: RTPS with the object's matrix, MAC1-3 (32 bits, unsaturated). */
inline void cvLoad(CV &o, const SrVertex &v, uint32_t col, uint32_t uvw) {
    int32_t m1, m2, m3;
    __asm__ volatile(
        "lwc2 $0, 0(%3)\n\t"
        "lwc2 $1, 4(%3)\n\t"
        "nop\n\t"
        "nop\n\t"
        "cop2 0x0180001\n\t"
        "mfc2 %0, $25\n\t"
        "mfc2 %1, $26\n\t"
        "mfc2 %2, $27\n\t"
        "nop\n\t"
        : "=r"(m1), "=r"(m2), "=r"(m3)
        : "r"(&v)
        : "memory");
    o.x = m1;
    o.y = m2;
    o.z = m3;
    o.u = (uvw & 0xff) << 4;
    o.v = ((uvw >> 8) & 0xff) << 4;
    o.r = (col & 0xff) << 4;
    o.g = ((col >> 8) & 0xff) << 4;
    o.b = ((col >> 16) & 0xff) << 4;
}

inline void cvMid(CV &o, const CV &a, const CV &b) {
    o.x = (a.x + b.x) >> 1;
    o.y = (a.y + b.y) >> 1;
    o.z = (a.z + b.z) >> 1;
    o.u = (a.u + b.u) >> 1;
    o.v = (a.v + b.v) >> 1;
    o.r = (a.r + b.r) >> 1;
    o.g = (a.g + b.g) >> 1;
    o.b = (a.b + b.b) >> 1;
}

/* The point of a-b on the near plane (a in front, b behind). */
inline void cvClip(CV &o, const CV &a, const CV &b) {
    const int32_t t = ((kClipZ - a.z) << 12) / (b.z - a.z);
    o.x = a.x + (((b.x - a.x) * t) >> 12);
    o.y = a.y + (((b.y - a.y) * t) >> 12);
    o.z = kClipZ;
    o.u = a.u + (((b.u - a.u) * t) >> 12);
    o.v = a.v + (((b.v - a.v) * t) >> 12);
    o.r = a.r + (((b.r - a.r) * t) >> 12);
    o.g = a.g + (((b.g - a.g) * t) >> 12);
    o.b = a.b + (((b.b - a.b) * t) >> 12);
}

inline int32_t clamp16(int32_t v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }
inline uint32_t project(const CV &c) {
    const int32_t px = clamp16(kScreenW / 2 + (c.x * 256) / c.z);
    const int32_t py = clamp16(kScreenH / 2 + (c.y * 256) / c.z); /* the y row is already negated */
    return (uint32_t)(px & 0xffff) | ((uint32_t)py << 16);
}
inline uint32_t cvColour(const CV &c) { return (c.r >> 4) | ((c.g >> 4) << 8) | ((c.b >> 4) << 16); }
inline uint32_t cvUv(const CV &c) { return (c.u >> 4) | ((c.v >> 4) << 8); }

/* Camera-space outcode against the near plane and the four planes through the eye and the screen edges
 * (x = -+160 z / 256, y = -+120 z / 256): a piece outside one plane at every corner is gone before any division. */
inline uint32_t frustum(const CV &c) {
    uint32_t o = 0;
    if (c.z < kClipZ) o |= kNear;
    if (256 * c.x < -(kScreenW / 2) * c.z) o |= kLeft;
    if (256 * c.x > (kScreenW / 2) * c.z) o |= kRight;
    if (256 * c.y < -(kScreenH / 2) * c.z) o |= kTop;
    if (256 * c.y > (kScreenH / 2) * c.z) o |= kBottom;
    return o;
}

struct Face {
    uint8_t flags; /* pack flags: bit 0 retry, bit 1 no cull */
    uint32_t flat; /* GPU colour of a flat face, or 0 (a flat black face is drawn Gouraud: its corners are black too) */
    uint32_t clut, tpage;
};

/* Emit a projected polygon of 3 to 5 vertices in cyclic order (quad: GPU order 0, 1, 3, 2; five: quad + tri). */
void emitPoly(Ctx &x, const Face &f, const CV *const *p, const uint32_t *xy, unsigned n) {
    if ((f.flags & 2) == 0 && cross(xy[0], xy[1], xy[2]) < 0) {
        if (n < 4 || (f.flags & 1) == 0 || cross(xy[0], xy[2], xy[3]) < 0) return;
    }
    if (x.used + 26 > x.words) {
        x.clipDrop++;
        return;
    }
    auto colour = [&](unsigned k) { return f.flat ? f.flat : cvColour(*p[k]); };
    auto tri = [&](unsigned a, unsigned b, unsigned c) {
        uint32_t *q = x.prims + x.used;
        q[1] = 0x34000000u | colour(a);
        q[2] = xy[a];
        q[3] = cvUv(*p[a]) | f.clut;
        q[4] = colour(b);
        q[5] = xy[b];
        q[6] = cvUv(*p[b]) | f.tpage;
        q[7] = colour(c);
        q[8] = xy[c];
        q[9] = cvUv(*p[c]);
        link(x, q, 9, p[a]->z + p[b]->z + 2 * p[c]->z);
        x.used += 10;
        x.slowPrims++;
    };
    if (n == 3) {
        tri(0, 1, 2);
        return;
    }
    uint32_t *q = x.prims + x.used;
    q[1] = 0x3c000000u | colour(0);
    q[2] = xy[0];
    q[3] = cvUv(*p[0]) | f.clut;
    q[4] = colour(1);
    q[5] = xy[1];
    q[6] = cvUv(*p[1]) | f.tpage;
    q[7] = colour(3);
    q[8] = xy[3];
    q[9] = cvUv(*p[3]);
    q[10] = colour(2);
    q[11] = xy[2];
    q[12] = cvUv(*p[2]);
    link(x, q, 12, p[0]->z + p[1]->z + p[2]->z + p[3]->z);
    x.used += 13;
    x.slowPrims++;
    if (n == 5) tri(0, 3, 4);
}

void slowCell(Ctx &x, const Face &f, const CV *const *p, unsigned n, unsigned depth);

void split(Ctx &x, const Face &f, const CV *const *p, unsigned n, unsigned depth) {
    if (n == 4) {
        /* cyclic p0 p1 p2 p3: edge midpoints m01 m12 m23 m30 and the centre */
        CV m[5];
        cvMid(m[0], *p[0], *p[1]);
        cvMid(m[1], *p[1], *p[2]);
        cvMid(m[2], *p[2], *p[3]);
        cvMid(m[3], *p[3], *p[0]);
        cvMid(m[4], m[0], m[2]);
        const CV *c0[4] = {p[0], &m[0], &m[4], &m[3]}, *c1[4] = {&m[0], p[1], &m[1], &m[4]},
                 *c2[4] = {&m[4], &m[1], p[2], &m[2]}, *c3[4] = {&m[3], &m[4], &m[2], p[3]};
        slowCell(x, f, c0, 4, depth + 1);
        slowCell(x, f, c1, 4, depth + 1);
        slowCell(x, f, c2, 4, depth + 1);
        slowCell(x, f, c3, 4, depth + 1);
    } else {
        CV m[3];
        cvMid(m[0], *p[0], *p[1]);
        cvMid(m[1], *p[1], *p[2]);
        cvMid(m[2], *p[2], *p[0]);
        const CV *c0[3] = {p[0], &m[0], &m[2]}, *c1[3] = {&m[0], p[1], &m[1]}, *c2[3] = {&m[2], &m[1], p[2]},
                 *c3[3] = {&m[0], &m[1], &m[2]};
        slowCell(x, f, c0, 3, depth + 1);
        slowCell(x, f, c1, 3, depth + 1);
        slowCell(x, f, c2, 3, depth + 1);
        slowCell(x, f, c3, 3, depth + 1);
    }
}

void slowCell(Ctx &x, const Face &f, const CV *const *p, unsigned n, unsigned depth) {
    x.cells++;
    uint32_t all = ~0u, any = 0;
    int32_t minz = p[0]->z, maxz = minz;
    for (unsigned k = 0; k < n; k++) {
        const uint32_t o = frustum(*p[k]);
        all &= o;
        any |= o;
        if (p[k]->z < minz) minz = p[k]->z;
        if (p[k]->z > maxz) maxz = p[k]->z;
    }
    if (all) return;
    uint32_t xy[5];
    if ((any & kNear) == 0) {
        for (unsigned k = 0; k < n; k++) xy[k] = project(*p[k]);
        const Bbox b = bbox(xy, n);
        if (offScreen(b)) return;
        const bool big = tooBig(b);
        const bool persp = depth < kAffineDepth && minz < kAffineZ &&
                           (b.maxx - b.minx) + (b.maxy - b.miny) > kAffineSpan && 2 * (maxz - minz) > minz;
        if ((big || persp) && depth < kMaxDepth) {
            split(x, f, p, n, depth);
            return;
        }
        if (big) {
            x.clipDrop++;
            return;
        }
        emitPoly(x, f, p, xy, n);
        return;
    }
    /* crosses the near plane: split while the piece is still coarse, then clip (Sutherland-Hodgman, one plane) */
    if (depth < kAffineDepth) {
        split(x, f, p, n, depth);
        return;
    }
    CV o[5];
    const CV *op[5];
    unsigned m = 0;
    for (unsigned k = 0; k < n; k++) {
        const CV &a = *p[k], &b = *p[k + 1 == n ? 0 : k + 1];
        const bool ina = a.z >= kClipZ, inb = b.z >= kClipZ;
        if (ina) {
            op[m] = &a;
            m++;
        }
        if (ina != inb) {
            cvClip(o[m], ina ? a : b, ina ? b : a);
            op[m] = &o[m];
            m++;
        }
    }
    for (unsigned k = 0; k < m; k++) xy[k] = project(*op[k]);
    const Bbox b = bbox(xy, m);
    if (offScreen(b)) return;
    if (tooBig(b)) {
        if (depth < kMaxDepth) split(x, f, p, n, depth);
        else x.clipDrop++;
        return;
    }
    emitPoly(x, f, op, xy, m);
}

/* Entry from face(): corners from the object's local vertices (the GTE still holds its matrix). */
__attribute__((noinline)) void slowFace(Ctx &x, bool quad, const unsigned *s, uint32_t flat, uint8_t flags,
                                        const SrTexRef &t) {
#if SR_PERF
    const uint16_t t0 = sr::lines();
#endif
    const Face f = {flags, flat, (uint32_t)t.clut << 16, (uint32_t)t.tpage << 16};
    const unsigned n = quad ? 4 : 3;
    CV c[4];
    const CV *p[4] = {&c[0], &c[1], &c[2], &c[3]};
    for (unsigned k = 0; k < n; k++) cvLoad(c[k], x.verts[s[k]], gpuColour(x.verts[s[k]].rgb), uv(t, k));
    slowCell(x, f, p, n, 0);
#if SR_PERF
    x.slowLines += (uint16_t)(sr::lines() - t0);
#endif
}

/* ---- fast path ------------------------------------------------------------------------------------------- */

/* One face: slots s0..s3 (indices into the object's vertices; a triangle passes s3 = s2 and quad = false). The
 * caller has checked that the primitive buffer has room for the object. */
__attribute__((always_inline)) inline void face(Ctx &x, bool quad, unsigned s0, unsigned s1, unsigned s2, unsigned s3,
                                                uint32_t flat, uint8_t flags, const SrTexRef &t) {
    const int32_t z0 = s_z[s0], z1 = s_z[s1], z2 = s_z[s2], z3 = s_z[s3];
    int32_t zmax = z0 > z1 ? z0 : z1, zmin = z0 < z1 ? z0 : z1;
    const int32_t zmax2 = z2 > z3 ? z2 : z3, zmin2 = z2 < z3 ? z2 : z3;
    if (zmax2 > zmax) zmax = zmax2;
    if (zmin2 < zmin) zmin = zmin2;
    if (zmax > x.far4) {
        x.far++;
        return;
    }
    if (zmin < kNearSz) {
        if (zmax < kNearSz) return; /* behind the eye or inside the near plane: nothing to draw */
        x.near++;
        const unsigned s[4] = {s0, s1, s2, s3};
        slowFace(x, quad, s, flat, flags, t);
        return;
    }
    const uint32_t a = s_xy[s0], b = s_xy[s1], c = s_xy[s2], d = s_xy[s3];
    /* runtime flags = pack flags * 2 | quad: bit 1 (pack bit 0) retry, bit 2 (pack bit 1) no cull */
    if ((flags & 2) == 0 && cross(a, b, c) < 0) {
        if (!quad || (flags & 1) == 0 || cross(a, c, d) < 0) {
            x.back++;
            return;
        }
    }
    const uint32_t v[4] = {a, b, c, d};
    const Bbox bb = bbox(v, 4);
    if (offScreen(bb)) return;
    const bool big = tooBig(bb);
    if (big ||
        (zmin < kAffineZ && (bb.maxx - bb.minx) + (bb.maxy - bb.miny) > kAffineSpan && 2 * (zmax - zmin) > zmin)) {
        if (big) x.big++;
        else x.split++;
        const unsigned s[4] = {s0, s1, s2, s3};
        slowFace(x, quad, s, flat, flags, t);
        return;
    }
    uint32_t *q = x.prims + x.used;
    const uint32_t clut = (uint32_t)t.clut << 16, tpage = (uint32_t)t.tpage << 16;
    const SrVertex *vt = x.verts;
    if (quad && flat) {
        /* GP0 2Ch: flat-shaded textured quad, GPU order slots 0, 1, 3, 2 */
        q[1] = 0x2c000000u | flat;
        q[2] = a;
        q[3] = uv(t, 0) | clut;
        q[4] = b;
        q[5] = uv(t, 1) | tpage;
        q[6] = d;
        q[7] = uv(t, 3);
        q[8] = c;
        q[9] = uv(t, 2);
        link(x, q, 9, z0 + z1 + z2 + z3);
        x.used += 10;
        x.flat++;
    } else if (quad) {
        /* GP0 3Ch: Gouraud-shaded textured quad */
        q[1] = 0x3c000000u | gpuColour(vt[s0].rgb);
        q[2] = a;
        q[3] = uv(t, 0) | clut;
        q[4] = gpuColour(vt[s1].rgb);
        q[5] = b;
        q[6] = uv(t, 1) | tpage;
        q[7] = gpuColour(vt[s3].rgb);
        q[8] = d;
        q[9] = uv(t, 3);
        q[10] = gpuColour(vt[s2].rgb);
        q[11] = c;
        q[12] = uv(t, 2);
        link(x, q, 12, z0 + z1 + z2 + z3);
        x.used += 13;
    } else {
        /* GP0 34h: Gouraud-shaded textured triangle */
        q[1] = 0x34000000u | gpuColour(vt[s0].rgb);
        q[2] = a;
        q[3] = uv(t, 0) | clut;
        q[4] = gpuColour(vt[s1].rgb);
        q[5] = b;
        q[6] = uv(t, 1) | tpage;
        q[7] = gpuColour(vt[s2].rgb);
        q[8] = c;
        q[9] = uv(t, 2);
        link(x, q, 9, z0 + z1 + 2 * z2);
        x.used += 10;
    }
    x.faces++;
}

}  // namespace

void cameraFromPose(Camera &cam, const SrPose &pose, unsigned farPercent) {
    cam.x = pose.x;
    cam.y = pose.y;
    cam.z = pose.z;
    for (unsigned i = 0; i < 9; i++) cam.m[i] = pose.m[i];
    cam.far8 = (int32_t)pose.farClip * 8 * (int32_t)farPercent / 100;
}

bool World::bind(const uint8_t *pack) {
    const auto *h = reinterpret_cast<const SrPackHeader *>(pack);
    if (h->kind != SRPK_KIND_COURSE) return false;
    const auto *table = reinterpret_cast<const SrSectionEntry *>(pack + sizeof(SrPackHeader));
    auto sec = [&](uint32_t id) -> const uint8_t * {
        for (unsigned i = 0; i < h->nsec; i++) {
            uint32_t tid;
            __builtin_memcpy(&tid, table[i].id, 4);
            if (tid == id) return pack + table[i].offset;
        }
        return nullptr;
    };
    m_info = reinterpret_cast<const SrCourseInfo *>(sec(SRPK_ID('I', 'N', 'F', 'O')));
    m_parts = reinterpret_cast<const SrPart *>(sec(SRPK_ID('P', 'A', 'R', 'T')));
    m_pv = reinterpret_cast<const SrVertex *>(sec(SRPK_ID('P', 'V', 'T', 'X')));
    m_pf = reinterpret_cast<const SrStripFace *>(sec(SRPK_ID('P', 'F', 'A', 'C')));
    m_decos = reinterpret_cast<const SrDeco *>(sec(SRPK_ID('D', 'E', 'C', 'O')));
    m_dv = reinterpret_cast<const SrVertex *>(sec(SRPK_ID('D', 'V', 'T', 'X')));
    m_df = reinterpret_cast<const SrDecoFace *>(sec(SRPK_ID('D', 'F', 'A', 'C')));
    m_tref = reinterpret_cast<const SrTexRef *>(sec(SRPK_ID('T', 'R', 'E', 'F')));
    if (!m_info || !m_parts || !m_pv || !m_pf || !m_tref) {
        m_info = nullptr;
        return false;
    }
    return true;
}

unsigned World::draw(const Camera &cam, psyqo::Fragments::ChainEntry *ot, unsigned buckets, uint32_t *prims,
                     unsigned words) {
    /* GTE: rotation (rows x, -y, z of the view matrix, times 4), projection */
    const int16_t *m = cam.m;
    const int32_t view[9] = {4 * m[0], 0, 4 * m[2], -4 * m[3], -4 * m[4], -4 * m[5], 4 * m[6], 4 * m[7], 4 * m[8]};
    setRotation(view);
    psyqo::GTE::write<Register::OFX, Unsafe>(psyqo::FixedPoint<16>(160.0).raw());
    psyqo::GTE::write<Register::OFY, Unsafe>(psyqo::FixedPoint<16>(120.0).raw());
    psyqo::GTE::write<Register::H, Unsafe>(256);

    Ctx x = {};
    x.far4 = cam.far8 * 4;
    x.ot = ot;
    x.otLast = buckets - 1;
    x.prims = prims;
    x.words = words;
    unsigned objects = 0, drawn = 0, dropped = 0, rotated = 0;
#if SR_PERF
    uint32_t lap[4] = {};
    const uint16_t start = lines();
    uint16_t mark = start;
#endif

    const unsigned nparts = m_info->nparts;
    for (unsigned i = 0; i < nparts; i++) {
        const SrPart &p = m_parts[i];
        if (p.radius == 0xffff) continue;
        objects++;
        if (!objectVisible(cam, p.ox, p.oy, p.oz, p.radius)) continue;
        if (x.used + p.fcount * 13u > words) {
            dropped++;
            continue;
        }
        drawn++;
        translate(cam, p.ox, p.oy, p.oz);
        x.verts = m_pv + p.vfirst;
        SR_LAP(0);
        transform(x.verts, p.vcount);
        SR_LAP(1);
        const SrStripFace *sf = m_pf + p.ffirst;
        for (unsigned f = 0, b = 0; f < p.fcount; f++, sf++, b += 2)
            face(x, true, b, b + 1, b + 3, b + 2, (sf->flags & 0x80) ? gpuColour(sf->flat) : 0,
                 sf->flags, m_tref[sf->tref]);
        SR_LAP(2);
    }

    const unsigned ndecs = m_info->ndecs;
    for (unsigned i = 0; i < ndecs && m_decos; i++) {
        const SrDeco &d = m_decos[i];
        if (d.radius == 0xffff) continue;
        objects++;
        /* the game culls a static decoration at its position (obj[0..2]), a rotating one at its pivot (obj[8..10]) */
        const bool rotating = d.flags & 1;
        if (!(rotating ? objectVisible(cam, d.kx, d.ky, d.kz, d.radius)
                       : objectVisible(cam, d.px, d.py, d.pz, d.radius)))
            continue;
        const unsigned nf = d.ntris + d.nquads;
        if (x.used + nf * 13u > words || d.vcount > kMaxVerts) {
            dropped++;
            continue;
        }
        drawn++;
        translate(cam, d.kx, d.ky, d.kz); /* vertices are relative to the pivot */
        if (rotating) {
            int32_t r[9];
            composeEuler(r, view, d.rx, d.ry, d.rz);
            setRotation(r);
            rotated++;
        }
        x.verts = m_dv + d.vfirst;
        SR_LAP(0);
        transform(x.verts, d.vcount);
        SR_LAP(1);
        const SrDecoFace *df = m_df + d.ffirst;
        for (unsigned f = 0; f < nf; f++, df++) {
            const unsigned h = df->hi;
            face(x, df->flags & 0x80, df->i0 | ((h & 1u) << 8), df->i1 | ((h & 2u) << 7), df->i2 | ((h & 4u) << 6),
                 df->i3 | ((h & 8u) << 5), 0, df->flags & 0x7f, m_tref[df->tref]);
        }
        if (rotating) setRotation(view);
        SR_LAP(2);
    }

#if SR_PERF
    SR_LAP(0);
    g_srWorldLines[0] = lap[0];
    g_srWorldLines[1] = lap[1];
    g_srWorldLines[2] = lap[2] - x.slowLines;
    g_srWorldLines[3] = x.slowLines;
    g_srWorldLines[4] = (uint16_t)(mark - start);
#endif
    g_srWorld[kWdObjects] = objects;
    g_srWorld[kWdDrawnObj] = drawn;
    g_srWorld[kWdFaces] = x.faces;
    g_srWorld[kWdFlat] = x.flat;
    g_srWorld[kWdBack] = x.back;
    g_srWorld[kWdFar] = x.far;
    g_srWorld[kWdNear] = x.near;
    g_srWorld[kWdBig] = x.big;
    g_srWorld[kWdSplit] = x.split;
    g_srWorld[kWdSlowPrims] = x.slowPrims;
    g_srWorld[kWdClipDrop] = x.clipDrop;
    g_srWorld[kWdCells] = x.cells;
    g_srWorld[kWdRotated] = rotated;
    g_srWorld[kWdDropped] = g_srWorld[kWdDropped] + dropped;
    g_srWorld[kWdWords] = x.used;
    if (x.used > g_srWorld[kWdWordsMost]) g_srWorld[kWdWordsMost] = x.used;
    return x.faces;
}

}  // namespace sr
