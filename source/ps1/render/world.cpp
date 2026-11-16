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
 * the eye, or when its projected sphere misses the screen (the game's tests, same order). Per face: skipped when
 * a vertex is past the far distance (the game's rule), back faces culled with the game's cross product and its
 * flags (runtime flags = file flags * 2 | quad: bit 1 retry on (v0, v2, v3), bit 2 no cull), rejected when every
 * vertex is off one side of the screen. A face with a vertex nearer than the near limit, or larger than the GPU
 * draws (1024 x 512), goes to the clip path (P05 WP3); until it exists it is counted and skipped.
 *
 * Slot order (asset-format.md): a strip face f uses vertices 2f, 2f+1, 2f+3, 2f+2 as slots 0..3; the GPU's quad
 * order A B C D is slots 0, 1, 3, 2. Static decorations are pivot + local on every course (track_geometry.c
 * InitTrackObjectModes); the rotating ones (mode 2) take their angles from the game's logic: drawn unrotated
 * here until the game runs (P05 WP4 notes).
 */
#include "world.hh"

#include <psyqo/fixed-point.hh>
#include <psyqo/gte-registers.hh>

volatile uint32_t g_srWorld[sr::kWdCount];

namespace sr {

namespace {

using psyqo::GTE::Register;
using psyqo::GTE::Unsafe;

constexpr int32_t kNearSz = 128;   /* H / 2: nearer, the GTE's projection saturates */
constexpr unsigned kMaxVerts = 320; /* a decoration has up to 315 vertices (Resort Island) */
constexpr unsigned kOtShift = 6;    /* sum of four SZ -> bucket: 4 * 4 * depth / 64 = depth / 4 */
constexpr int kScreenW = 320, kScreenH = 240;

/* Vertex outcodes: a face is skipped when the OR has kFar (the game's rule), clipped when it has kNear, rejected
 * when the AND has a side (every vertex off that side), and its size checked only when the OR has a side. */
enum : uint8_t { kLeft = 1, kRight = 2, kTop = 4, kBottom = 8, kSides = 15, kNear = 16, kFar = 32 };

uint32_t s_xy[kMaxVerts + 3];
uint32_t s_z[kMaxVerts + 3];
uint32_t s_col[kMaxVerts + 3];
uint8_t s_code[kMaxVerts + 3];

inline uint32_t gpuColour(uint32_t w) { return ((w & 31) << 2) | ((w & 0x3e0) << 5) | ((w & 0x7c00) << 8); }
inline int sx(uint32_t xy) { return (int16_t)(xy & 0xffff); }
inline int sy(uint32_t xy) { return (int16_t)(xy >> 16); }
inline uint32_t uv(const SrTexRef &t, unsigned k) {
    const uint8_t *p = &t.u0 + 2 * k;
    return p[0] | (p[1] << 8);
}

/* The game's cross product (render_track_internal.h TrackBackfaceCross): negative = back face. */
inline int32_t cross(uint32_t a, uint32_t b, uint32_t c) {
    return (sy(a) - sy(b)) * (sx(c) - sx(b)) - (sx(a) - sx(b)) * (sy(c) - sy(b));
}

/* RTPT over n vertices (8-byte SrVertex: VXY = word 0, VZ = low half of word 1) -> s_xy, s_z; then each vertex's
 * outcode and GPU colour. Reads up to two vertices past the end (inside the pack or the arena; never stored past
 * s_xy[kMaxVerts + 2]). */
void transform(const SrVertex *v, unsigned n, int32_t far4) {
    for (unsigned i = 0; i < n; i += 3) {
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
            : "r"(v + i), "r"(&s_xy[i]), "r"(&s_z[i])
            : "memory");
    }
    for (unsigned i = 0; i < n; i++) {
        const int32_t z = s_z[i];
        const uint32_t xy = s_xy[i];
        const int x = sx(xy), y = sy(xy);
        uint32_t code = 0;
        if (z > far4) code |= kFar;
        if (z < kNearSz) code |= kNear;
        if (x < 0) code |= kLeft;
        if (x > kScreenW - 1) code |= kRight;
        if (y < 0) code |= kTop;
        if (y > kScreenH - 1) code |= kBottom;
        s_code[i] = code;
        s_col[i] = gpuColour(v[i].rgb);
    }
}

struct Ctx {
    const Camera *cam;
    int32_t far4;
    psyqo::Fragments::ChainEntry *ot;
    unsigned otLast;
    uint32_t *prims;
    unsigned used, words;
    unsigned faces, flat, back, far, near, big;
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

inline void link(Ctx &x, uint32_t *q, unsigned words, int32_t z) {
    z >>= kOtShift;
    if (z < 1) z = 1;
    if (z > (int32_t)x.otLast) z = x.otLast;
    q[0] = (words << 24) | (x.ot[z].head & 0xffffff);
    x.ot[z].head = (uint32_t)q & 0xffffff;
}

/* One face: slots s0..s3 (indices into the vertex arrays; a triangle passes s3 = s2 and quad = false). The
 * caller has checked that the primitive buffer has room for the object. */
inline void face(Ctx &x, bool quad, unsigned s0, unsigned s1, unsigned s2, unsigned s3, uint32_t flat,
                 uint8_t flags, const SrTexRef &t) {
    const uint32_t or4 = s_code[s0] | s_code[s1] | s_code[s2] | s_code[s3];
    if (or4 & kFar) {
        x.far++;
        return;
    }
    if (or4 & kNear) {
        x.near++;
        return;
    }
    if (s_code[s0] & s_code[s1] & s_code[s2] & s_code[s3]) return; /* every vertex off one side */
    const uint32_t a = s_xy[s0], b = s_xy[s1], c = s_xy[s2], d = s_xy[s3];
    /* runtime flags = pack flags * 2 | quad: bit 1 (pack bit 0) retry, bit 2 (pack bit 1) no cull */
    if ((flags & 2) == 0 && cross(a, b, c) < 0) {
        if (!quad || (flags & 1) == 0 || cross(a, c, d) < 0) {
            x.back++;
            return;
        }
    }
    if (or4 & kSides) {
        int minx = sx(a), maxx = minx, miny = sy(a), maxy = miny;
        const uint32_t v[3] = {b, c, d};
        for (unsigned k = 0; k < 3; k++) {
            const int px = sx(v[k]), py = sy(v[k]);
            if (px < minx) minx = px;
            if (px > maxx) maxx = px;
            if (py < miny) miny = py;
            if (py > maxy) maxy = py;
        }
        if (maxx - minx >= 1024 || maxy - miny >= 512) {
            x.big++;
            return;
        }
    }
    uint32_t *q = x.prims + x.used;
    const uint32_t clut = (uint32_t)t.clut << 16, tpage = (uint32_t)t.tpage << 16;
    if (quad && flat) {
        /* GP0 2Ch: flat-shaded textured quad, GPU order slots 0, 1, 3, 2 */
        q[1] = 0x2c000000u | gpuColour(flat);
        q[2] = a;
        q[3] = uv(t, 0) | clut;
        q[4] = b;
        q[5] = uv(t, 1) | tpage;
        q[6] = d;
        q[7] = uv(t, 3);
        q[8] = c;
        q[9] = uv(t, 2);
        link(x, q, 9, s_z[s0] + s_z[s1] + s_z[s2] + s_z[s3]);
        x.used += 10;
        x.flat++;
    } else if (quad) {
        /* GP0 3Ch: Gouraud-shaded textured quad */
        q[1] = 0x3c000000u | s_col[s0];
        q[2] = a;
        q[3] = uv(t, 0) | clut;
        q[4] = s_col[s1];
        q[5] = b;
        q[6] = uv(t, 1) | tpage;
        q[7] = s_col[s3];
        q[8] = d;
        q[9] = uv(t, 3);
        q[10] = s_col[s2];
        q[11] = c;
        q[12] = uv(t, 2);
        link(x, q, 12, s_z[s0] + s_z[s1] + s_z[s2] + s_z[s3]);
        x.used += 13;
    } else {
        /* GP0 34h: Gouraud-shaded textured triangle */
        q[1] = 0x34000000u | s_col[s0];
        q[2] = a;
        q[3] = uv(t, 0) | clut;
        q[4] = s_col[s1];
        q[5] = b;
        q[6] = uv(t, 1) | tpage;
        q[7] = s_col[s2];
        q[8] = c;
        q[9] = uv(t, 2);
        link(x, q, 9, s_z[s0] + s_z[s1] + 2 * s_z[s2]);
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
    auto pair = [](int32_t lo, int32_t hi) { return (uint32_t)(lo & 0xffff) | ((uint32_t)hi << 16); };
    psyqo::GTE::write<Register::R11R12, Unsafe>(pair(4 * m[0], 0));
    psyqo::GTE::write<Register::R13R21, Unsafe>(pair(4 * m[2], -4 * m[3]));
    psyqo::GTE::write<Register::R22R23, Unsafe>(pair(-4 * m[4], -4 * m[5]));
    psyqo::GTE::write<Register::R31R32, Unsafe>(pair(4 * m[6], 4 * m[7]));
    psyqo::GTE::write<Register::R33, Unsafe>((uint32_t)(4 * m[8]));
    psyqo::GTE::write<Register::OFX, Unsafe>(psyqo::FixedPoint<16>(160.0).raw());
    psyqo::GTE::write<Register::OFY, Unsafe>(psyqo::FixedPoint<16>(120.0).raw());
    psyqo::GTE::write<Register::H, Unsafe>(256);

    Ctx x = {};
    x.cam = &cam;
    x.far4 = cam.far8 * 4;
    x.ot = ot;
    x.otLast = buckets - 1;
    x.prims = prims;
    x.words = words;
    unsigned objects = 0, drawn = 0, dropped = 0;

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
        transform(m_pv + p.vfirst, p.vcount, x.far4);
        const SrStripFace *sf = m_pf + p.ffirst;
        for (unsigned f = 0, b = 0; f < p.fcount; f++, sf++, b += 2)
            face(x, true, b, b + 1, b + 3, b + 2, (sf->flags & 0x80) ? (sf->flat | 0x8000u) : 0, sf->flags,
                 m_tref[sf->tref]);
    }

    const unsigned ndecs = m_info->ndecs;
    for (unsigned i = 0; i < ndecs && m_decos; i++) {
        const SrDeco &d = m_decos[i];
        if (d.radius == 0xffff) continue;
        objects++;
        /* the game culls a static decoration by its position (obj[0..2]); its vertices are pivot + local */
        if (!objectVisible(cam, d.px, d.py, d.pz, d.radius)) continue;
        const unsigned nf = d.ntris + d.nquads;
        if (x.used + nf * 13u > words || d.vcount > kMaxVerts) {
            dropped++;
            continue;
        }
        drawn++;
        translate(cam, d.kx, d.ky, d.kz); /* vertices are relative to the pivot */
        transform(m_dv + d.vfirst, d.vcount, x.far4);
        const SrDecoFace *df = m_df + d.ffirst;
        for (unsigned f = 0; f < nf; f++, df++) {
            const unsigned h = df->hi;
            face(x, df->flags & 0x80, df->i0 | ((h & 1u) << 8), df->i1 | ((h & 2u) << 7), df->i2 | ((h & 4u) << 6),
                 df->i3 | ((h & 8u) << 5), 0, df->flags & 0x7f, m_tref[df->tref]);
        }
    }

    g_srWorld[kWdObjects] = objects;
    g_srWorld[kWdDrawnObj] = drawn;
    g_srWorld[kWdFaces] = x.faces;
    g_srWorld[kWdFlat] = x.flat;
    g_srWorld[kWdBack] = x.back;
    g_srWorld[kWdFar] = x.far;
    g_srWorld[kWdNear] = x.near;
    g_srWorld[kWdBig] = x.big;
    g_srWorld[kWdDropped] = g_srWorld[kWdDropped] + dropped;
    g_srWorld[kWdWords] = x.used;
    if (x.used > g_srWorld[kWdWordsMost]) g_srWorld[kWdWordsMost] = x.used;
    return x.faces;
}

}  // namespace sr
