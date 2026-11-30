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
 * On the GTE: rotation = those rows times 4 with the y row negated (screen y grows down), translation
 * R (origin - camera) computed on the CPU in 32 bits, H = 256, offset (160, 120); track part vertices are world
 * positions (one translation for every part, origin 0), decoration vertices local to the pivot. The factor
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
 * Distance fade (WP8): see kFadeDefault; the clip path fades its corners as the fast path does.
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
#include "view.hh"

#include "../pack.hh"
#include "../platform/arena.hh"
#include "spcall.h"

#include <psyqo/alloc.h>
#include <psyqo/fixed-point.hh>
#include <psyqo/gte-kernels.hh>
#include <psyqo/gte-registers.hh>

#include "srbuild.h"
#include "hot_abi.h"

#ifndef WORLD_ASM
#define WORLD_ASM 1
#endif
/* render/hot.S (WORLD_ASM=1; the C loops below are the reference, WORLD_ASM=0); the context is world.cpp's Ctx */
extern "C" {
void sr_stripFaces(void *x, const SrStripFace *sf, unsigned n, const SrTexRef *tref);
void sr_decoFaces(void *x, const SrDecoFace *df, unsigned n, const SrTexRef *tref);
void sr_gridTiles(void *x, const uint8_t *tm, const uint8_t *gvis, const SrTexRef *gtrf, uint32_t colour);
void sr_gridLean(void *x, const uint8_t *tm, const uint8_t *gvis, const SrTexRef *gtrf, uint32_t colour);
struct SrGridCorners {
    int32_t x0, z0, sx, sz;
    uint32_t rgbHi;
    SrVertex *gv;
    uint32_t *xy;
    int32_t *z;
};
void sr_gridCorners(const SrGridCorners *g);
void sr_faceOut(void *x, unsigned quad, uint32_t s01, uint32_t s23, uint32_t flat, unsigned flags, const SrTexRef *t);
}

volatile uint32_t g_srWorld[sr::kWdCount];
#if SR_PERF
#include "../platform/perf.hh"
/* PERF build: lines spent per section of draw(), last frame: object tests, transforms, faces (fast path), clip
 * path, the whole of draw() (sections telescoped from one free-running counter, so they sum to the total). */
volatile uint32_t g_srWorldLines[6]; /* ... and [5] the ground grid (its clip path included) and the backdrop */
volatile uint32_t g_srFaceIn[4];    /* faces handed to the hot strip / hot decoration / lean strip / lean decoration loops */
volatile uint32_t g_srLoopLines[4]; /* lines in the same four loops */
volatile uint32_t g_srOutLines;     /* lines in faceOut (general face + clip path) */
/* PERF: system-clock cycles in the clip path, last frame: [0] slowFace, [1] its corner loads, [2] leaf (emit included),
 * [3] emitPoly, [4] cell's frustum tests, [5] cell's edge tests, [6] faceOut, [7] slowFace calls */
volatile uint32_t g_srCyc[8];
#define SR_CYC0() const uint16_t cyc0_ = cycles()
#define SR_CYC(k) (g_srCyc[k] = g_srCyc[k] + (uint16_t)(cycles() - cyc0_))
volatile uint32_t g_srGridLines[3]; /* PERF: the grid's block tests, corners (build + transform), tiles */
#define SR_FACEIN(k, n) (g_srFaceIn[k] = g_srFaceIn[k] + (n))
#define SR_LOOP(k, call)                                                 \
    do {                                                                 \
        const uint16_t t0_ = lines();                                    \
        call;                                                            \
        g_srLoopLines[k] = g_srLoopLines[k] + (uint16_t)(lines() - t0_); \
    } while (0)
#define SR_LAP(k)                          \
    do {                                   \
        const uint16_t now_ = lines();     \
        lap[k] += (uint16_t)(now_ - mark); \
        mark = now_;                       \
    } while (0)
#else
#define SR_FACEIN(k, n) \
    do {                \
    } while (0)
#define SR_LOOP(k, call) call
#define SR_CYC0() \
    do {          \
    } while (0)
#define SR_CYC(k) \
    do {          \
    } while (0)
#define SR_LAP(k) \
    do {          \
    } while (0)
#endif

#if SR_TEST && SR_GAME
extern "C" volatile uint32_t g_srPaced; /* game/testmode.c: a paced (measurement) run */
/* D63: the per-object cross-checks below cost about as much as the tests they check; a paced run leaves them out so
 * the record times the frame the release runs (the non-paced trace runs keep every check) */
#define SR_XCHECK (!g_srPaced)
#elif SR_TEST
#define SR_XCHECK 1
#endif
#if SR_TEST && SR_GAME
#include "../platform/perf.hh"
/* D63: lines per stage of draw(), last frame (demo.cpp sums them over a paced run's racing frames): [0] the ground grid
 * and the backdrop, [1] the cell walk, [2] cullBits and the moved pivots, [3] the parts, [4] the decorations and the band */
extern "C" volatile uint32_t g_srStage[8];
volatile uint32_t g_srStage[8]; /* [5] cullBits' candidates, [6] those visible, [7] cells that pass */
#define SR_STAGE(k)                              \
    do {                                         \
        const uint16_t now_ = lines();           \
        g_srStage[k] = (uint16_t)(now_ - smark); \
        smark = now_;                            \
    } while (0)
#else
#define SR_STAGE(k) \
    do {            \
    } while (0)
#endif
#if SR_TEST
volatile uint32_t g_srWorldTint;  /* poked by the harness */
volatile uint32_t g_srWaterStill; /* 1: the water's ripple counters restart every frame (pictures that do not depend on
                                     how many frames a pose took: build-to-build comparisons, world_poses.sh) */
#endif
#if SR_PERF
volatile uint32_t g_srExp; /* WP9 experiment: 1 no face loops, 2 return at once, 3 after the back-face test, 4 before the packet */
#endif
#if SR_TEST || SR_PERF
/* Distance fade variant (WP8), poked by the harness: 0 the default (kFadeDefault), 1 cull at the fog end only,
 * 2 + vertex colours towards the horizon tone, 3 + one semi-transparent band. */
volatile uint32_t g_srWorldFade;
#if SR_TEST || SR_PERF
volatile uint32_t g_srFlatPct; /* reserve step 1 (G1 ladder): faces past this share of the far distance drawn flat; 0 = off */
volatile uint32_t g_srLodPct;  /* P05b: ground blocks wholly past this share of the far distance drawn from the LOD page;
                                  0 = the default (kLodPct), 100 or more = off */
volatile uint32_t g_srImpPct;  /* P05d: whole decorations with an impostor past this share of the far distance (and past
                                  their own size limit) drawn as one quad; 0 = the default (kImpPct), 100 or more = off */
volatile uint32_t g_srWaterRows; /* P09 WP3: the water's rows (2..8) for a measurement run; 0 = the game's 8 */
#endif
#endif

namespace sr {

namespace {

using psyqo::GTE::Register;
using psyqo::GTE::Unsafe;

constexpr int32_t kNearSz = 128;    /* H / 2: nearer, the GTE's projection saturates; also the clip plane */
constexpr unsigned kMaxVerts = 320; /* a decoration has up to 315 vertices (Resort Island) */
constexpr unsigned kOtShift = 6;    /* sum of four SZ -> bucket: 4 * 4 * depth / 64 = depth / 4 */
/* The PC game depth-tests; the ordering table sorts faces by their mean depth. Track parts (road, walls, banks) go
 * kRoadBias further back, so what stands on the road (decorations now, racers and rings later) sorts in front of
 * the road face under it. 512 = 32 world units = 8 buckets (a sum of four SZ is 16 x the world depth). */
constexpr int32_t kRoadBias = 512;
constexpr int kScreenW = 320, kScreenH = 240;

/* P15b WP2/WP4: per-view virtual half-dimensions around (160, 120) and look overrides (defaults = 1P full screen).
 * s_xHalfShift/s_yHalfShift encode halfW (160->0, 80->1) and halfH (120->0, 60->1) so frustum culls use shift-adds
 * with zero 32-bit mults on the R3000A in both 1P and 2P. */
int32_t s_halfW = kScreenW / 2, s_halfH = kScreenH / 2;
unsigned s_xHalfShift = 0, s_yHalfShift = 0;
unsigned s_viewIdx = 0, s_viewLodPct = 0, s_viewWaterRows = 0, s_viewSkySimple = 0;

/* Clip path. Every split is decided per edge, from the edge's two ends only, so two faces sharing an edge always
 * split it the same way and meet on the same vertices: no T-junctions, no cracks between neighbours.
 * An edge splits when
 *   - both ends are in front of the near plane and it is longer on screen than the GPU allows a primitive to be
 *     (kEdgeMaxW / kEdgeMaxH: any two corners of a piece then stay within 1023 x 511), or it is nearer than
 *     kAffineZ, longer than kEdgeSpan pixels and its depth varies by more than half (the GPU maps textures
 *     affinely: perspective);
 *   - one end is behind the near plane and it is longer than kNearSplit in camera space (the piece that is
 *     finally clipped stays small enough to draw).
 * kMaxDepth bounds the recursion (a cap the edge rules reach only on degenerate input). */
constexpr int32_t kClipZ = kNearSz;    /* quarter units: 32 world units */
constexpr int32_t kAffineZ = 2400;     /* quarter units: 600 world units */
constexpr int kEdgeSpan = 64;          /* pixels, |dx| + |dy| */
constexpr int kEdgeMaxW = 511, kEdgeMaxH = 255;
constexpr int32_t kNearSplit = 256;    /* quarter units, |dx| + |dy| + |dz|: 64 world units */
constexpr unsigned kMaxDepth = 7;
/* Distance fade (D8, WP8): 2 = vertex colours towards the horizon tone over 0.7..0.9 of the far distance, faces
 * wholly past 0.9 culled (the game's rule). Measured on the 20 poses: 43 % of the drawn faces fade, +7 % CPU; the
 * band (3) costs 2 % more and draws a rectangle edge across the sky; 1 (cull only) shows the pop. P09 tunes the tone. */
constexpr unsigned kFadeDefault = 2;
constexpr unsigned kLodPct = 30; /* P05b: ground blocks wholly past this share of the far distance come from the LOD page (40 until D63, user 2026-11-28: a little nearer) */
/* D61 (the user, 2026-11-28): the look levers that keep the far distance are taken — flat-textured faces past 70 % of
 * the far distance, impostors past 40 %, the water at 6 rows. The far distance itself is a floor (D60) and does not
 * move. The test runs' g_sr* knobs override: 0 = the value here, 100 (8 for the water) = the game's own detail. */
constexpr unsigned kFlatPct = 70;
constexpr unsigned kImpPct = 40;
constexpr unsigned kWaterRowsDefault = 6;
constexpr unsigned kImpHystPct = 5; /* back to the mesh this much nearer than the switch (no flicker at the switch) */

enum : uint32_t { kLeft = 1, kRight = 2, kTop = 4, kBottom = 8, kNear = 16 };

/* The game's sine table (source/sdl/src/sin_table_data.h: trunc(sin * 16384), cos = sin + 1024), as 16 bits.
 * P06 links the game's own g_sinTable and this copy goes. */
#if SR_GAME
}  // namespace
}  // namespace sr
extern "C" int g_sinTable[5120]; /* the game's (globals.c): the same table, never written (P08: -10 KiB) */
extern "C" int g_isPaused, g_weatherType; /* the game's: the water stands still while paused or in snow (P09) */
extern "C" void *g_objectStructArray; /* the game's track objects, 68 bytes each (P08: live visibility and angles) */
extern "C" int g_emeraldSineOffX, g_emeraldSineOffY, g_emeraldSineOffZ; /* the game's (screen_misc.c): +0x4D / +0xB6 / +0x73 a frame */
namespace sr {
namespace {
#define kSin g_sinTable
#else
const int16_t kSin[5120] =
#include "../../sdl/src/sin_table_data.h"
    ;
#endif

#if SR_GAME
/* P12 WP4 (plan D49): Radiant Emerald's vertex colours, each frame. The game overwrites the colour of every vertex of
 * every object it draws (TrackEmeraldRecolourObject, render_track_internal.h): channel byte
 * c = ((sin[(pos + phase) & 0xFFF] << 6) + 0x100020) >> 13 = 128 + sin / 128 (0..255) on the vertex's own axis, the
 * phases moving each frame; drawn ADD_SIGNED (texel + c - 128). The GPU modulates: c itself (exact for a mid-grey
 * texel), 5 bits. s_emSin holds the 5-bit colour of 256 steps of the table (sin[16 k + 8]: a step moves the colour by
 * at most 3 of 255, under one 5-bit step). The index is the game's vertex position plus the phase: a part's vertex in
 * the pack is in world axes already; a decoration's is relative to its pivot, and the game made its own world
 * positions at load (InitTrackObjectModes, local + pivot, rotating ones too), so (ax, ay, az) = the pack's pivot. Like the game, only vertices in front of
 * the camera (the transform's depth > 0) are recoloured: the game near-clips faces, so one crossing the camera's
 * plane shows the colours its vertices behind had when they were last in front (the game's random load colours if
 * never). */
uint8_t s_emSin[256];
bool s_emOn;
int32_t s_emOff[3];

void emeraldColours(const SrVertex *cv, unsigned n, const int32_t *sz, int32_t ax = 0, int32_t ay = 0, int32_t az = 0) {
    auto *v = const_cast<SrVertex *>(cv); /* the pack lives in the course arena (RAM) */
    const uint8_t *t = s_emSin;
    const int ox = s_emOff[0] + ax, oy = s_emOff[1] + ay, oz = s_emOff[2] + az;
    for (; n; n--, v++) {
        if (*sz++ <= 0) continue; /* the game's 0x453B7B: a vertex behind the camera keeps its last colour */
        const uint32_t xy = *reinterpret_cast<const uint32_t *>(v); /* x | y << 16 */
        const int x = (int16_t)xy, y = (int32_t)xy >> 16, z = v->z;
        v->rgb = (uint16_t)(t[((x + ox) >> 4) & 255] | t[((y + oy) >> 4) & 255] << 5 | t[((z + oz) >> 4) & 255] << 10);
    }
}
#endif

/* The current object's projected vertices (SXY) and depths (SZ). On the 1 KiB scratchpad (one-cycle loads; main RAM
 * has no data cache and costs about five) for objects of up to kSpVerts vertices: every track part (38 at most),
 * the grid's 25 corners and most decorations; in RAM for the larger decorations (WP9). */
constexpr unsigned kSpVerts = 100;
__attribute__((section(".scratchpad"))) uint32_t s_xySp[kSpVerts + 3];
__attribute__((section(".scratchpad"))) int32_t s_zSp[kSpVerts + 3];
uint32_t s_xyRam[kMaxVerts + 3];
int32_t s_zRam[kMaxVerts + 3];
uint32_t *s_xy = s_xySp;
int32_t *s_z = s_zSp;

/* the pack's colours after sr_courseTint (P09): GPU colour >> 3 per channel, 128 = the texel as it is, up to 248 */
inline uint32_t gpuColour(uint32_t w) { return ((w & 31) << 3) | ((w & 0x3e0) << 6) | ((w & 0x7c00) << 9); }
inline int sx(uint32_t xy) { return (int16_t)(xy & 0xffff); }
inline int sy(uint32_t xy) { return (int32_t)xy >> 16; }
/* D63: trailing zeros of m != 0 inline (MIPS I has no clz: __builtin_ctz is a libgcc call with a table load from RAM,
 * far from the loops in the I-cache) */
inline unsigned ctz32(uint32_t m) {
    unsigned k = 0;
    if (!(m & 0xffff)) m >>= 16, k += 16;
    if (!(m & 0xff)) m >>= 8, k += 8;
    if (!(m & 0xf)) m >>= 4, k += 4;
    if (!(m & 3)) m >>= 2, k += 2;
    return k + (~m & 1);
}
/* A texture reference as GP0 words (pack v4): uv0 | CLUT, uv1 | texpage, uv2 | uv3 << 16. TREF is word-aligned. */
inline const uint32_t *tw(const SrTexRef &t) { return reinterpret_cast<const uint32_t *>(&t); }
inline uint32_t uv(const SrTexRef &t, unsigned k) {
    const uint32_t *w = tw(t);
    return k == 0 ? w[0] & 0xffff : k == 1 ? w[1] & 0xffff : k == 2 ? w[2] & 0xffff : w[2] >> 16;
}

/* The game's cross product (render_track_internal.h TrackBackfaceCross): negative = back face. */
inline int32_t cross(uint32_t a, uint32_t b, uint32_t c) {
    return (sy(a) - sy(b)) * (sx(c) - sx(b)) - (sx(a) - sx(b)) * (sy(c) - sy(b));
}
/* The same on the GTE (NCLIP: the same six products, 8 cycles, no multiply stalls). Only where nothing else holds
 * the SXY FIFO (the hot and lean loops, after the transform; never inside the clip path, which runs RTPS). */
inline int32_t crossGte(uint32_t a, uint32_t b, uint32_t c) {
    psyqo::GTE::write<psyqo::GTE::Register::SXY0, psyqo::GTE::Unsafe>(a);
    psyqo::GTE::write<psyqo::GTE::Register::SXY1, psyqo::GTE::Unsafe>(b);
    psyqo::GTE::write<psyqo::GTE::Register::SXY2, psyqo::GTE::Safe>(c);
    psyqo::GTE::Kernels::nclip();
    return (int32_t)psyqo::GTE::readRaw<psyqo::GTE::Register::MAC0, psyqo::GTE::Safe>();
}

/* RTPT over n vertices (8-byte SrVertex: VXY = word 0, VZ = low half of word 1) -> s_xy, s_z. Reads up to two
 * vertices past the end (inside the pack or the arena; never stored past index kMaxVerts + 2 of its array). */
__attribute__((always_inline)) inline void transformTo(const SrVertex *v, unsigned n, uint32_t *xy, int32_t *z) {
    if (!n) return;
    /* D63: the next three vertices are read into CPU registers while RTPT runs (main RAM is idle then; nothing is
     * written to the GTE during the command) and moved in with mtc2; the stores wait for RTPT's results. Reads up to
     * two vertices past the end, as before (inside the pack). */
    const uint32_t *w = reinterpret_cast<const uint32_t *>(v);
    uint32_t a0 = w[0], a1 = w[1], a2 = w[2], a3 = w[3], a4 = w[4], a5 = w[5];
    for (unsigned i = 0; i < n; i += 3, xy += 3, z += 3) {
        __asm__ volatile(
            "mtc2 %0, $0\n\t"
            "mtc2 %1, $1\n\t"
            "mtc2 %2, $2\n\t"
            "mtc2 %3, $3\n\t"
            "mtc2 %4, $4\n\t"
            "mtc2 %5, $5\n\t"
            "nop\n\t"
            "nop\n\t"
            "cop2 0x0280030\n\t"
            :
            : "r"(a0), "r"(a1), "r"(a2), "r"(a3), "r"(a4), "r"(a5)
            : "memory");
        if (i + 3 < n) {
            w += 6;
            a0 = w[0], a1 = w[1], a2 = w[2], a3 = w[3], a4 = w[4], a5 = w[5];
        }
        __asm__ volatile(
            "swc2 $12, 0(%0)\n\t"
            "swc2 $13, 4(%0)\n\t"
            "swc2 $14, 8(%0)\n\t"
            "swc2 $17, 0(%1)\n\t"
            "swc2 $18, 4(%1)\n\t"
            "swc2 $19, 8(%1)\n\t"
            :
            : "r"(xy), "r"(z)
            : "memory");
    }
}
void transform(const SrVertex *v, unsigned n) {
    const bool sp = n <= kSpVerts;
    s_xy = sp ? s_xySp : s_xyRam;
    s_z = sp ? s_zSp : s_zRam;
    transformTo(v, n, s_xy, s_z);
}
/* P16 phase 1: the grid's corner depths in s_xySp past its 25 + 2 SXY words, so that s_zSp is free for the grid
 * pass's stack (render/spcall.h SR_SP_TOP_LOW) */
extern "C" { uint32_t g_srRamSp; }
int32_t *const s_zGrid = reinterpret_cast<int32_t *>(s_xySp + 32);

/* hot.S reads and writes fields by the offsets of render/hot_abi.h (checked below the struct) */
struct Ctx {
    int32_t far4;
    psyqo::Fragments::ChainEntry *ot;
    unsigned otLast;
    uint32_t *prims;
    unsigned used, words;
    int32_t bias;    /* added to every face's depth sum: kRoadBias for track parts, 0 for decorations */
    int32_t affineZ; /* perspective splits nearer than this: kAffineZ, 0 for the ground grid (affine only) */
    unsigned faces, flat, back, far, near, big, split, slowPrims, clipDrop, cells, gridTiles;
    const SrVertex *verts; /* the current object's vertices (colours; the clip path reloads its corners) */
    const int32_t *rot; /* the GTE's rotation now: the view (rows x 4, 4.12), or view x L for a rotating decoration */
    int32_t tr[3];      /* the GTE's translation now (quarter units) */
    /* distance fade (D8; the game's fog: opaque to 0.7 of the far distance, gone past 0.9), quarter units */
    unsigned fade;           /* 1 cull at the fog end, 2 + colour fade, 3 + semi-transparent band */
    int32_t fog0, fog1;      /* 0.7 and 0.9 of the far distance */
    int32_t fogK;            /* 256 * 4096 / (fog1 - fog0): (z - fog0) * fogK >> 8 is IR0, 0..4096 */
    int32_t fadeZ;           /* fog0 when colours fade (variants 2, 3), else past any depth: the hot loops' test */
    int32_t outZ;            /* fog0 for the band variant (its faded faces take the general path), else past any depth */
    int32_t flatZ;           /* reserve step (G1 ladder 1): faces wholly deeper are drawn flat-textured, else past any depth */
    int32_t bandZ;           /* the band's depth: faces deeper than this have it drawn over them */
    uint32_t hr, hg, hb;     /* the horizon tone, 0..255 per channel */
    int bandTop, bandBottom; /* screen rows covered by faces deeper than bandZ */
    unsigned fogged;         /* faces drawn with faded colours */
    unsigned easy;           /* faces drawn by the lean loops */
    const uint32_t *xy;      /* s_xy and s_z for the assembly loops */
    const int32_t *z;
    uint32_t tmp[4];         /* hot.S: a face's vertex offsets while its corners are in registers */
    unsigned impostors;      /* whole decorations drawn as their impostor (P05d); hot.S never reads it */
    int32_t easyZ;           /* the lean loops' depth bound: fog0, capped so their unclamped buckets stay in the table */
#if SR_PERF
    uint32_t slowLines;
#endif
};
#define SR_CX(f, o) static_assert(__builtin_offsetof(Ctx, f) == o, "hot_abi.h: " #f)
static_assert(kNearSz == HOT_NEARSZ && kEdgeSpan == 64, "hot.S: the near limit and the edge span");
SR_CX(far4, CX_FAR4);
SR_CX(ot, CX_OT);
SR_CX(otLast, CX_OTLAST);
SR_CX(prims, CX_PRIMS);
SR_CX(used, CX_USED);
SR_CX(bias, CX_BIAS);
SR_CX(affineZ, CX_AFFINEZ);
SR_CX(faces, CX_FACES);
SR_CX(flat, CX_FLAT);
SR_CX(back, CX_BACK);
SR_CX(far, CX_FAR);
SR_CX(gridTiles, CX_GRIDTILES);
SR_CX(verts, CX_VERTS);
SR_CX(fog0, CX_FOG0);
SR_CX(fog1, CX_FOG1);
SR_CX(fogK, CX_FOGK);
SR_CX(fadeZ, CX_FADEZ);
SR_CX(outZ, CX_OUTZ);
SR_CX(flatZ, CX_FLATZ);
SR_CX(fogged, CX_FOGGED);
SR_CX(xy, CX_XY);
SR_CX(z, CX_Z);
SR_CX(tmp, CX_TMP);
#undef SR_CX

/* A GPU colour faded towards the horizon tone at depth z (quarter units): linear over (fog0, fog1]. The GPU's
 * texture modulation multiplies (texel x colour / 128), so the far track takes the horizon's tint and brightness;
 * it cannot become the horizon's colour (the PC fades alpha, which a PS1 textured polygon cannot do cheaply). */
inline uint32_t fogColour(const Ctx &x, uint32_t c, int32_t z) {
    if (z <= x.fog0) return c;
    int32_t t = ((z - x.fog0) * x.fogK) >> 8; /* 0..4096 */
    if (t > 4096) t = 4096;
    /* the GTE's depth cue (DPCS, 8 cycles): RGB + (FC - RGB) x IR0 / 4096, FC = the horizon tone x 16 (draw()) */
    psyqo::GTE::write<Register::RGB, Unsafe>(c);
    psyqo::GTE::write<Register::IR0, psyqo::GTE::Safe>((uint32_t)t);
    psyqo::GTE::Kernels::dpcs();
    uint32_t out;
    psyqo::GTE::read<Register::RGB2>(&out);
    return out & 0xffffff;
}

/* The game's object test (render_track_sdl.c: past the far distance, behind the eye, projected sphere off the
 * screen), its projections cross-multiplied instead of divided (the same decision up to the game's rounding). */
bool objectVisible(const Camera &c, int32_t ox, int32_t oy, int32_t oz, int32_t radius) {
    const int32_t dx = ox - c.x, dy = oy - c.y, dz = oz - c.z;
    int32_t cz = (c.m[6] * dx + c.m[7] * dy + c.m[8] * dz) >> 12;
    if (cz - radius > c.far8) return false;
    if (cz < -radius) return false;
    if (cz < 1) cz = 1;
    const int32_t cx = (c.m[0] * dx + c.m[1] * dy + c.m[2] * dz) >> 12;
    /* 160 + 256 (cx -+ r) / cz beyond 160 + halfW - 1 or below 160 - halfW */
    const int32_t wcz = (160 * cz) >> s_xHalfShift;
    if (256 * (cx - radius) > wcz - cz || 256 * (cx + radius) < -wcz) return false;
    const int32_t cy = (c.m[3] * dx + c.m[4] * dy + c.m[5] * dz) >> 12;
    /* 120 - 256 (cy +- r) / cz beyond 120 + halfH - 1 or below 120 - halfH */
    const int32_t hcz = (120 * cz) >> s_yHalfShift;
    if (-256 * (cy + radius) > hcz - cz || 256 * (cy - radius) > hcz) return false;
    return true;
}

/* objectVisible with the camera-space products on the GTE (P05b: the C one's nine multiplies cost about 145 cycles
 * a call on the timing of record). The GTE holds the view (draw(): rows 4 m0 0 4 m2 / -4 m3..5 / 4 m6..8), so
 * MVMVA without shift or translation gives 4 x the C sums exactly (they fit 32 bits) and >> 14 is the C's >> 12.
 * Only while the GTE holds the view and m[1] = 0 (s_gteCull, set by draw()), and for offsets that fit 16 bits. */
bool s_gteCull = false;
bool cullGte(const Camera &c, int32_t ox, int32_t oy, int32_t oz, int32_t radius) {
    const int32_t dx = ox - c.x, dy = oy - c.y, dz = oz - c.z;
    if (!s_gteCull || (uint32_t)(dx + 0x8000) > 0xffff || (uint32_t)(dy + 0x8000) > 0xffff ||
        (uint32_t)(dz + 0x8000) > 0xffff)
        return objectVisible(c, ox, oy, oz, radius);
    psyqo::GTE::write<Register::VXY0, Unsafe>((uint32_t)(dx & 0xffff) | ((uint32_t)dy << 16));
    psyqo::GTE::write<Register::VZ0, psyqo::GTE::Safe>((uint32_t)dz);
    psyqo::GTE::Kernels::mvmva<psyqo::GTE::Kernels::MX::RT, psyqo::GTE::Kernels::MV::V0,
                               psyqo::GTE::Kernels::TV::Zero, psyqo::GTE::Kernels::SF::Unshifted>();
    int32_t cz = (int32_t)psyqo::GTE::readRaw<Register::MAC3, psyqo::GTE::Safe>() >> 14;
    if (cz - radius > c.far8) return false;
    if (cz < -radius) return false;
    if (cz < 1) cz = 1;
    const int32_t cx = (int32_t)psyqo::GTE::readRaw<Register::MAC1, psyqo::GTE::Safe>() >> 14;
    const int32_t wcz = (160 * cz) >> s_xHalfShift;
    if (256 * (cx - radius) > wcz - cz || 256 * (cx + radius) < -wcz) return false;
    const int32_t cy = (int32_t)(0u - psyqo::GTE::readRaw<Register::MAC2, psyqo::GTE::Safe>()) >> 14;
    const int32_t hcz = (120 * cz) >> s_yHalfShift;
    if (-256 * (cy + radius) > hcz - cz || 256 * (cy - radius) > hcz) return false;
    return true;
}
inline bool cullVisible(const Camera &c, int32_t ox, int32_t oy, int32_t oz, int32_t radius) {
#if SR_TEST
    const bool v = cullGte(c, ox, oy, oz, radius);
    if (SR_XCHECK && v != objectVisible(c, ox, oy, oz, radius)) sr::stop("world: GTE object test differs from the C one");
    return v;
#else
    return cullGte(c, ox, oy, oz, radius);
#endif
}

/* GTE translation for an object whose vertices are relative to `origin`: (R d) >> 12 times 4 (quarter units). */
void translate(const Camera &c, int32_t ox, int32_t oy, int32_t oz, int32_t *tr) {
    const int32_t dx = ox - c.x, dy = oy - c.y, dz = oz - c.z;
    tr[0] = (c.m[0] * dx + c.m[2] * dz) >> 10;
    tr[1] = (-(c.m[3] * dx + c.m[4] * dy + c.m[5] * dz)) >> 10;
    tr[2] = (c.m[6] * dx + c.m[7] * dy + c.m[8] * dz) >> 10;
    psyqo::GTE::write<Register::TRX, Unsafe>((uint32_t)tr[0]);
    psyqo::GTE::write<Register::TRY, Unsafe>((uint32_t)tr[1]);
    psyqo::GTE::write<Register::TRZ, Unsafe>((uint32_t)tr[2]);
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
    z = (z + x.bias) >> kOtShift;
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

/* Camera-space outcode against the near plane and the four planes through the eye and the screen edges
 * (x = -+160 z / 256, y = -+120 z / 256): a piece outside one plane at every corner is gone before any division.
 * Kept in the corner when it is made (P05b: the cells sharing a corner read it, the corners live in RAM). */
inline uint32_t frustum(int32_t x, int32_t y, int32_t z) {
    uint32_t o = 0;
    if (z < kClipZ) o |= kNear;
    if (256 * x < -(kScreenW / 2) * z) o |= kLeft;
    if (256 * x > (kScreenW / 2) * z) o |= kRight;
    if (256 * y < -(kScreenH / 2) * z) o |= kTop;
    if (256 * y > (kScreenH / 2) * z) o |= kBottom;
    return o;
}

/* A vertex of the clip path: camera space in quarter units (the GTE's rows), texture and colour times 16. */
struct CV {
    int32_t x, y, z, u, v, r, g, b;
    uint32_t sxy; /* screen position once projected (an original corner: the GTE's SXY), or 0 */
    uint32_t oc;  /* frustum outcode */
};

/* Camera-space position of a vertex: MVMVA (RT . V0 + TR, shifted) leaves (TR << 12 + R . v) >> 12 unsaturated in
 * MAC1-3, RTPS's own first step, so a corner of the clip path is bit for bit the corner its fast-path neighbour got
 * from the GTE (P05b: was the same sum in 64-bit arithmetic on the CPU, about 340 cycles a corner). The GTE holds the
 * object's rotation and translation (x.rot, x.tr). (Track parts are world positions under one translation, P05: a
 * vertex two parts share is the same there too.) */
inline void cvLoad(const Ctx &, CV &o, const SrVertex &v, uint32_t col, uint32_t uvw) {
    const uint32_t *w = reinterpret_cast<const uint32_t *>(&v);
    psyqo::GTE::write<Register::VXY0, Unsafe>(w[0]);
    psyqo::GTE::write<Register::VZ0, psyqo::GTE::Safe>(w[1]);
    psyqo::GTE::Kernels::rtv0tr();
    o.x = (int32_t)psyqo::GTE::readRaw<Register::MAC1, psyqo::GTE::Safe>();
    o.y = (int32_t)psyqo::GTE::readRaw<Register::MAC2, psyqo::GTE::Safe>();
    o.z = (int32_t)psyqo::GTE::readRaw<Register::MAC3, psyqo::GTE::Safe>();
    o.u = (uvw & 0xff) << 4;
    o.v = ((uvw >> 8) & 0xff) << 4;
    o.r = (col & 0xff) << 4;
    o.g = ((col >> 8) & 0xff) << 4;
    o.b = ((col >> 16) & 0xff) << 4;
    o.sxy = 0;
    o.oc = frustum(o.x, o.y, o.z);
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
    o.sxy = 0;
    o.oc = frustum(o.x, o.y, o.z);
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
    o.sxy = 0;
    o.oc = frustum(o.x, o.y, o.z);
}

inline int32_t clamp16(int32_t v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }
/* The GTE's projection done on the CPU without its 16-bit limits: the reciprocal rounded as RTPS rounds it
 * (H * 2^16 / SZ, to nearest), the product floored by the arithmetic shift, as SX / SY are. A shared edge of a
 * fast-path face and a split one then meets on the same pixels (truncating toward zero left one-pixel cracks). */
inline uint32_t project(CV &c) {
    if (c.sxy) return c.sxy;
    /* q < 2^17 (z >= kClipZ): a 32 x 32 -> 64 product, one MULT (P05c: was 64 x 64) */
    const int32_t q = (int32_t)(((((uint32_t)256 << 17) / (uint32_t)c.z) + 1) >> 1);
    const int32_t px = clamp16((int32_t)(((int64_t)c.x * q + ((int64_t)(kScreenW / 2) << 16)) >> 16));
    const int32_t py = clamp16((int32_t)(((int64_t)c.y * q + ((int64_t)(kScreenH / 2) << 16)) >> 16)); /* y row negated */
    c.sxy = (uint32_t)(px & 0xffff) | ((uint32_t)py << 16);
    return c.sxy;
}
inline uint32_t cvColour(const CV &c) { return (c.r >> 4) | ((c.g >> 4) << 8) | ((c.b >> 4) << 16); }
inline uint32_t cvUv(const CV &c) { return (c.u >> 4) | ((c.v >> 4) << 8); }

struct Face {
    uint8_t flags; /* pack flags: bit 0 retry, bit 1 no cull */
    uint32_t flat; /* GPU colour of a flat face, or 0 (a flat black face is drawn Gouraud: its corners are black too) */
    uint32_t clut, tpage;
};

/* Emit a projected polygon of 3 to 5 vertices in cyclic order (quad: GPU order 0, 1, 3, 2; five: quad + tri).
 * Each corner's colour (faded, D8) and UV are computed once (P05b: per packet word through lambdas, about 840 cycles
 * a primitive). */
void emitPoly(Ctx &x, const Face &f, CV *const *p, const uint32_t *xy, unsigned n) {
    if ((f.flags & 2) == 0 && cross(xy[0], xy[1], xy[2]) < 0) {
        if (n < 4 || (f.flags & 1) == 0 || cross(xy[0], xy[2], xy[3]) < 0) return;
    }
    if (x.used + 26 > x.words) {
        x.clipDrop++;
        return;
    }
    uint32_t col[5], uvs[5];
    int32_t z[5];
    for (unsigned k = 0; k < n; k++) {
        const CV &c = *p[k];
#if SR_TEST
        /* test build: g_srWorldTint = 1 draws the clip path's primitives flat red (which faces took it) */
        uint32_t c0 = g_srWorldTint == 1 ? 0x0000c0u : f.flat ? f.flat : cvColour(c);
#else
        uint32_t c0 = f.flat ? f.flat : cvColour(c);
#endif
        z[k] = c.z;
        col[k] = c.z > x.fadeZ ? fogColour(x, c0, c.z) : c0;
        uvs[k] = cvUv(c);
    }
    uint32_t *q = x.prims + x.used;
    if (n == 3) {
        q[1] = 0x34000000u | col[0];
        q[2] = xy[0];
        q[3] = uvs[0] | f.clut;
        q[4] = col[1];
        q[5] = xy[1];
        q[6] = uvs[1] | f.tpage;
        q[7] = col[2];
        q[8] = xy[2];
        q[9] = uvs[2];
        link(x, q, 9, z[0] + z[1] + 2 * z[2]);
        x.used += 10;
        x.slowPrims++;
        return;
    }
    q[1] = 0x3c000000u | col[0];
    q[2] = xy[0];
    q[3] = uvs[0] | f.clut;
    q[4] = col[1];
    q[5] = xy[1];
    q[6] = uvs[1] | f.tpage;
    q[7] = col[3];
    q[8] = xy[3];
    q[9] = uvs[3];
    q[10] = col[2];
    q[11] = xy[2];
    q[12] = uvs[2];
    link(x, q, 12, z[0] + z[1] + z[2] + z[3]);
    x.used += 13;
    x.slowPrims++;
    if (n == 5) { /* the triangle 0, 3, 4 */
        q += 13;
        q[1] = 0x34000000u | col[0];
        q[2] = xy[0];
        q[3] = uvs[0] | f.clut;
        q[4] = col[3];
        q[5] = xy[3];
        q[6] = uvs[3] | f.tpage;
        q[7] = col[4];
        q[8] = xy[4];
        q[9] = uvs[4];
        link(x, q, 9, z[0] + z[3] + 2 * z[4]);
        x.used += 10;
        x.slowPrims++;
    }
}

inline int iabs(int v) { return v < 0 ? -v : v; }

/* The screen half of the edge rule; the fast path asks it too, with the GTE's own SXY and SZ. */
inline bool screenSplit(uint32_t a, int32_t za, uint32_t b, int32_t zb, int32_t affineZ) {
    const int dx = iabs(sx(a) - sx(b)), dy = iabs(sy(a) - sy(b));
    if (dx > kEdgeMaxW || dy > kEdgeMaxH) return true;
    const int32_t zmin = za < zb ? za : zb, zd = za < zb ? zb - za : za - zb;
    return zmin < affineZ && dx + dy > kEdgeSpan && 2 * zd > zmin;
}

inline bool edgeSplit(CV &a, CV &b, int32_t affineZ) {
    const bool na = a.z < kClipZ, nb = b.z < kClipZ;
    if (na || nb) {
        if (na && nb) return false; /* wholly behind the near plane: clipped away with its piece */
        return iabs(a.x - b.x) + iabs(a.y - b.y) + iabs(a.z - b.z) > kNearSplit;
    }
    return screenSplit(project(a), a.z, project(b), b.z, affineZ);
}

void cell(Ctx &x, const Face &f, CV *const *p, unsigned n, unsigned depth);

/* A leaf: clip against the near plane if it crosses it (Sutherland-Hodgman, one plane), project, emit. */
void leaf(Ctx &x, const Face &f, CV *const *p, unsigned n, bool nearAny) {
    uint32_t xy[5];
    if (!nearAny) {
        for (unsigned k = 0; k < n; k++) xy[k] = project(*p[k]);
        const Bbox b = bbox(xy, n);
        if (offScreen(b)) return;
        if (tooBig(b)) {
            x.clipDrop++;
            return;
        }
        SR_CYC0();
        emitPoly(x, f, p, xy, n);
        SR_CYC(3);
        return;
    }
    CV o[5];
    CV *op[5];
    unsigned m = 0;
    for (unsigned k = 0; k < n; k++) {
        CV &a = *p[k], &b = *p[k + 1 == n ? 0 : k + 1];
        const bool ina = a.z >= kClipZ, inb = b.z >= kClipZ;
        if (ina) op[m++] = &a;
        if (ina != inb) {
            cvClip(o[m], ina ? a : b, ina ? b : a);
            op[m] = &o[m];
            m++;
        }
    }
    if (m < 3) return;
    for (unsigned k = 0; k < m; k++) xy[k] = project(*op[k]);
    const Bbox b = bbox(xy, m);
    if (offScreen(b)) return;
    if (tooBig(b)) {
        x.clipDrop++;
        return;
    }
    SR_CYC0();
    emitPoly(x, f, op, xy, m);
    SR_CYC(3);
}

void cell(Ctx &x, const Face &f, CV *const *p, unsigned n, unsigned depth) {
    x.cells++;
    uint32_t all = ~0u, any = 0;
    {
        SR_CYC0();
        for (unsigned k = 0; k < n; k++) {
            const uint32_t o = p[k]->oc;
            all &= o;
            any |= o;
        }
        SR_CYC(4);
    }
    if (all) return;
    bool e[4] = {};
    unsigned ns = 0;
    if (depth < kMaxDepth) {
        SR_CYC0();
        for (unsigned k = 0; k < n; k++) ns += e[k] = edgeSplit(*p[k], *p[k + 1 == n ? 0 : k + 1], x.affineZ);
        SR_CYC(5);
    }
    if (ns == 0) {
        SR_CYC0();
        leaf(x, f, p, n, any & kNear);
        SR_CYC(2);
        return;
    }
    if (n == 4) {
        if (ns < 4) {
            /* some edges split: two triangles over the diagonal 0-2 (decided by its own ends like any edge) */
            CV *t0[3] = {p[0], p[1], p[2]}, *t1[3] = {p[0], p[2], p[3]};
            cell(x, f, t0, 3, depth);
            cell(x, f, t1, 3, depth);
            return;
        }
        /* cyclic p0 p1 p2 p3: edge midpoints m01 m12 m23 m30 and the centre */
        CV m[5];
        cvMid(m[0], *p[0], *p[1]);
        cvMid(m[1], *p[1], *p[2]);
        cvMid(m[2], *p[2], *p[3]);
        cvMid(m[3], *p[3], *p[0]);
        cvMid(m[4], m[0], m[2]);
        CV *c0[4] = {p[0], &m[0], &m[4], &m[3]}, *c1[4] = {&m[0], p[1], &m[1], &m[4]},
           *c2[4] = {&m[4], &m[1], p[2], &m[2]}, *c3[4] = {&m[3], &m[4], &m[2], p[3]};
        cell(x, f, c0, 4, depth + 1);
        cell(x, f, c1, 4, depth + 1);
        cell(x, f, c2, 4, depth + 1);
        cell(x, f, c3, 4, depth + 1);
        return;
    }
    if (ns == 3) {
        CV m[3];
        cvMid(m[0], *p[0], *p[1]);
        cvMid(m[1], *p[1], *p[2]);
        cvMid(m[2], *p[2], *p[0]);
        CV *c0[3] = {p[0], &m[0], &m[2]}, *c1[3] = {&m[0], p[1], &m[1]}, *c2[3] = {&m[2], &m[1], p[2]},
           *c3[3] = {&m[0], &m[1], &m[2]};
        cell(x, f, c0, 3, depth + 1);
        cell(x, f, c1, 3, depth + 1);
        cell(x, f, c2, 3, depth + 1);
        cell(x, f, c3, 3, depth + 1);
        return;
    }
    if (ns == 1) {
        /* edge k split at m: (pk, m, pk+2) and (m, pk+1, pk+2) */
        const unsigned k = e[0] ? 0 : e[1] ? 1 : 2;
        CV *a = p[k], *b = p[(k + 1) % 3], *c = p[(k + 2) % 3];
        CV m;
        cvMid(m, *a, *b);
        CV *c0[3] = {a, &m, c}, *c1[3] = {&m, b, c};
        cell(x, f, c0, 3, depth + 1);
        cell(x, f, c1, 3, depth + 1);
        return;
    }
    /* two edges split; a-b is the whole one, m1 on b-c, m2 on c-a: (a, b, m1), (a, m1, m2), (m2, m1, c) */
    const unsigned k = !e[0] ? 0 : !e[1] ? 1 : 2;
    CV *a = p[k], *b = p[(k + 1) % 3], *c = p[(k + 2) % 3];
    CV m1, m2;
    cvMid(m1, *b, *c);
    cvMid(m2, *c, *a);
    CV *c0[3] = {a, b, &m1}, *c1[3] = {a, &m1, &m2}, *c2[3] = {&m2, &m1, c};
    cell(x, f, c0, 3, depth + 1);
    cell(x, f, c1, 3, depth + 1);
    cell(x, f, c2, 3, depth + 1);
}

#ifndef CLIP_ASM
#define CLIP_ASM WORLD_ASM
#endif
#if CLIP_ASM
/* render/clip.S (P16 round 7): cell(x, f, p, n, 0) in assembly; its offsets are checked here */
extern "C" void sr_clipCell(Ctx *x, const Face *f, CV *const *p, unsigned n);
static_assert(sizeof(CV) == 40 && __builtin_offsetof(CV, z) == 8 && __builtin_offsetof(CV, u) == 12 &&
                  __builtin_offsetof(CV, r) == 20 && __builtin_offsetof(CV, sxy) == 32 && __builtin_offsetof(CV, oc) == 36,
              "clip.S: CV offsets");
static_assert(__builtin_offsetof(Face, flat) == 4 && __builtin_offsetof(Face, clut) == 8 &&
                  __builtin_offsetof(Face, tpage) == 12,
              "clip.S: Face offsets");
static_assert(__builtin_offsetof(Ctx, words) == 20 && __builtin_offsetof(Ctx, slowPrims) == 60 &&
                  __builtin_offsetof(Ctx, clipDrop) == 64 && __builtin_offsetof(Ctx, cells) == 68,
              "clip.S: Ctx offsets");
static_assert(kClipZ == 128 && kMaxDepth == 7 && kNear == 16 && kNearSplit == 256 && kEdgeSpan == 64 &&
                  kEdgeMaxW == 511 && kEdgeMaxH == 255 && kOtShift == 6,
              "clip.S: the clip path's constants");
#endif

/* Entry from face(): corners from the object's local vertices (the GTE still holds its matrix). */
/* slots packed two per word (s01 = s0 | s1 << 16, s23 = s2 | s3 << 16): scalar arguments, so the caller's loop
 * keeps nothing on the stack for this rare call */
__attribute__((noinline)) void slowFace(Ctx &x, bool quad, uint32_t s01, uint32_t s23, uint32_t flat, uint8_t flags,
                                        const SrTexRef &t) {
    const unsigned s[4] = {s01 & 0xffff, s01 >> 16, s23 & 0xffff, s23 >> 16};
#if SR_PERF
    const uint16_t t0 = sr::lines();
    const uint16_t cs0 = cycles();
    g_srCyc[7] = g_srCyc[7] + 1;
#endif
    const Face f = {flags, flat, (uint32_t)t.clut << 16, (uint32_t)t.tpage << 16};
    const unsigned n = quad ? 4 : 3;
    CV c[4];
    CV *p[4] = {&c[0], &c[1], &c[2], &c[3]};
    for (unsigned k = 0; k < n; k++) {
        cvLoad(x, c[k], x.verts[s[k]], gpuColour(x.verts[s[k]].rgb), uv(t, k));
        /* and its screen position: the GTE's own SXY when exact (in front of the divide limit, not saturated) */
        const uint32_t g = s_xy[s[k]];
        const int32_t gx = (int16_t)(g & 0xffff), gy = (int16_t)(g >> 16);
        if (c[k].z > kClipZ && gx > -1024 && gx < 1023 && gy > -1024 && gy < 1023) c[k].sxy = g;
    }
#if SR_PERF
    g_srCyc[1] = g_srCyc[1] + (uint16_t)(cycles() - cs0);
#endif
#if CLIP_ASM
#if SR_TEST
    /* test build: g_srWorldTint = 1 draws the clip path's primitives flat red (emitPoly's c0) */
    const Face ft = {flags, 0x0000c0u, f.clut, f.tpage};
    sr_clipCell(&x, g_srWorldTint == 1 ? &ft : &f, p, n);
#else
    sr_clipCell(&x, &f, p, n);
#endif
#else
    cell(x, f, p, n, 0);
#endif
#if SR_PERF
    x.slowLines += (uint16_t)(sr::lines() - t0);
    g_srCyc[0] = g_srCyc[0] + (uint16_t)(cycles() - cs0);
#endif
}

/* ---- fast path ------------------------------------------------------------------------------------------- */

/* A fast-path face in the fade band (some vertex past fog0): colours faded per vertex (a flat face by its mean
 * depth), and its rows added to the band's when it sorts behind the band. Out of line: few faces take it. */
__attribute__((noinline)) void fadedFace(Ctx &x, bool quad, uint32_t s01, uint32_t s23, uint32_t flat,
                                         const SrTexRef &t) {
    const unsigned s0 = s01 & 0xffff, s1 = s01 >> 16, s2 = s23 & 0xffff, s3 = s23 >> 16;
    const uint32_t a = s_xy[s0], b = s_xy[s1], c = s_xy[s2], d = s_xy[s3];
    const int32_t z0 = s_z[s0], z1 = s_z[s1], z2 = s_z[s2], z3 = s_z[s3];
    uint32_t *q = x.prims + x.used;
    const SrVertex *vt = x.verts;
    const int32_t sum = quad ? z0 + z1 + z2 + z3 : z0 + z1 + 2 * z2;
    if (x.fade >= 3 && sum > 4 * x.bandZ) {
        const int ys[4] = {sy(a), sy(b), sy(c), sy(d)};
        for (int y : ys) {
            if (y < x.bandTop) x.bandTop = y;
            if (y > x.bandBottom) x.bandBottom = y;
        }
    }
    x.fogged++;
    if (quad && flat) {
        q[1] = 0x2c000000u | fogColour(x, flat, sum >> 2);
        q[2] = a;
        q[3] = tw(t)[0];
        q[4] = b;
        q[5] = tw(t)[1];
        q[6] = d;
        q[7] = (tw(t)[2] >> 16);
        q[8] = c;
        q[9] = (tw(t)[2] & 0xffff);
        link(x, q, 9, sum);
        x.used += 10;
        x.flat++;
    } else if (quad) {
        q[1] = 0x3c000000u | fogColour(x, gpuColour(vt[s0].rgb), z0);
        q[2] = a;
        q[3] = tw(t)[0];
        q[4] = fogColour(x, gpuColour(vt[s1].rgb), z1);
        q[5] = b;
        q[6] = tw(t)[1];
        q[7] = fogColour(x, gpuColour(vt[s3].rgb), z3);
        q[8] = d;
        q[9] = (tw(t)[2] >> 16);
        q[10] = fogColour(x, gpuColour(vt[s2].rgb), z2);
        q[11] = c;
        q[12] = (tw(t)[2] & 0xffff);
        link(x, q, 12, sum);
        x.used += 13;
    } else {
        q[1] = 0x34000000u | fogColour(x, gpuColour(vt[s0].rgb), z0);
        q[2] = a;
        q[3] = tw(t)[0];
        q[4] = fogColour(x, gpuColour(vt[s1].rgb), z1);
        q[5] = b;
        q[6] = tw(t)[1];
        q[7] = fogColour(x, gpuColour(vt[s2].rgb), z2);
        q[8] = c;
        q[9] = (tw(t)[2] & 0xffff);
        link(x, q, 9, sum);
        x.used += 10;
    }
    x.faces++;
}

/* One face: slots s0..s3 (indices into the object's vertices; a triangle passes s3 = s2 and quad = false). The
 * caller has checked that the primitive buffer has room for the object. */
__attribute__((always_inline)) inline void face(Ctx &x, bool quad, unsigned s0, unsigned s1, unsigned s2, unsigned s3,
                                                uint32_t flat, uint8_t flags, const SrTexRef &t) {
    const int32_t z0 = s_z[s0], z1 = s_z[s1], z2 = s_z[s2], z3 = s_z[s3];
    int32_t zmax = z0 > z1 ? z0 : z1, zmin = z0 < z1 ? z0 : z1;
    const int32_t zmax2 = z2 > z3 ? z2 : z3, zmin2 = z2 < z3 ? z2 : z3;
    if (zmax2 > zmax) zmax = zmax2;
    if (zmin2 < zmin) zmin = zmin2;
    /* the game's rules: a vertex past the far distance, or every vertex past the fog end (fully transparent) */
    if (zmax > x.far4 || zmin > x.fog1) {
        x.far++;
        return;
    }
    if (zmin < kNearSz) {
        if (zmax < kNearSz) return; /* behind the eye or inside the near plane: nothing to draw */
        x.near++;
        slowFace(x, quad, s0 | (s1 << 16), s2 | (s3 << 16), flat, flags, t);
        return;
    }
#if SR_TEST
    if (g_srWorldTint == 2) { /* test: every face through the clip path */
        slowFace(x, quad, s0 | (s1 << 16), s2 | (s3 << 16), flat, flags, t);
        return;
    }
#endif
    const uint32_t a = s_xy[s0], b = s_xy[s1], c = s_xy[s2], d = s_xy[s3];
    /* runtime flags = pack flags * 2 | quad: bit 1 (pack bit 0) retry, bit 2 (pack bit 1) no cull */
    if ((flags & 2) == 0 && cross(a, b, c) < 0) {
        if (!quad || (flags & 1) == 0 || cross(a, c, d) < 0) {
            x.back++;
            return;
        }
    }
    Bbox bb;
    {
        const int ax = sx(a), bx = sx(b), cx = sx(c), dx = sx(d), ay = sy(a), by = sy(b), cy = sy(c), dy = sy(d);
        const int x0 = ax < bx ? ax : bx, x1 = cx < dx ? cx : dx, x2 = ax > bx ? ax : bx, x3 = cx > dx ? cx : dx;
        const int y0 = ay < by ? ay : by, y1 = cy < dy ? cy : dy, y2 = ay > by ? ay : by, y3 = cy > dy ? cy : dy;
        bb.minx = x0 < x1 ? x0 : x1;
        bb.maxx = x2 > x3 ? x2 : x3;
        bb.miny = y0 < y1 ? y0 : y1;
        bb.maxy = y2 > y3 ? y2 : y3;
    }
    if (offScreen(bb)) return;
    /* the clip path's edge rule, asked only when it can answer yes (near, or wider than an edge may be) */
    const bool wide = bb.maxx - bb.minx > kEdgeMaxW || bb.maxy - bb.miny > kEdgeMaxH;
    if ((wide || zmin < x.affineZ) &&
        (screenSplit(a, z0, b, z1, x.affineZ) || screenSplit(b, z1, c, z2, x.affineZ) ||
         screenSplit(c, z2, d, z3, x.affineZ) || screenSplit(d, z3, a, z0, x.affineZ))) {
        if (wide) x.big++;
        else x.split++;
        slowFace(x, quad, s0 | (s1 << 16), s2 | (s3 << 16), flat, flags, t);
        return;
    }
    uint32_t *q = x.prims + x.used;
    const uint32_t clut = (uint32_t)t.clut << 16, tpage = (uint32_t)t.tpage << 16;
    const SrVertex *vt = x.verts;
    if (zmax > x.fog0 && x.fade >= 2) {
        fadedFace(x, quad, s0 | (s1 << 16), s2 | (s3 << 16), flat, t);
        return;
    }
    if (quad && flat) {
        /* GP0 2Ch: flat-shaded textured quad, GPU order slots 0, 1, 3, 2 */
        q[1] = 0x2c000000u | flat;
        q[2] = a;
        q[3] = tw(t)[0];
        q[4] = b;
        q[5] = tw(t)[1];
        q[6] = d;
        q[7] = (tw(t)[2] >> 16);
        q[8] = c;
        q[9] = (tw(t)[2] & 0xffff);
        link(x, q, 9, z0 + z1 + z2 + z3);
        x.used += 10;
        x.flat++;
    } else if (quad) {
        /* GP0 3Ch: Gouraud-shaded textured quad */
        q[1] = 0x3c000000u | gpuColour(vt[s0].rgb);
        q[2] = a;
        q[3] = tw(t)[0];
        q[4] = gpuColour(vt[s1].rgb);
        q[5] = b;
        q[6] = tw(t)[1];
        q[7] = gpuColour(vt[s3].rgb);
        q[8] = d;
        q[9] = (tw(t)[2] >> 16);
        q[10] = gpuColour(vt[s2].rgb);
        q[11] = c;
        q[12] = (tw(t)[2] & 0xffff);
        link(x, q, 12, z0 + z1 + z2 + z3);
        x.used += 13;
    } else {
        /* GP0 34h: Gouraud-shaded textured triangle */
        q[1] = 0x34000000u | gpuColour(vt[s0].rgb);
        q[2] = a;
        q[3] = tw(t)[0];
        q[4] = gpuColour(vt[s1].rgb);
        q[5] = b;
        q[6] = tw(t)[1];
        q[7] = gpuColour(vt[s2].rgb);
        q[8] = c;
        q[9] = (tw(t)[2] & 0xffff);
        link(x, q, 9, z0 + z1 + 2 * z2);
        x.used += 10;
    }
    x.faces++;
}

}  // namespace

/* The general face loops, out of line: with draw()'s state live around it the inlined face() spilled most of its
 * values to the stack (WP9: about 3 x the instructions). */
inline void linkAt(psyqo::Fragments::ChainEntry *ot, uint32_t *q, uint32_t words, int32_t z) {
    q[0] = (words << 24) | (ot[z].head & 0xffffff);
    ot[z].head = (uint32_t)q & 0xffffff;
}

#if SR_TEST
int32_t s_testOtLast; /* draw()'s otLast, for linkEasy's check */
extern "C" volatile int32_t g_srTestBadBucket[4]; /* the bucket, otLast, the caller's return address, the words */
volatile int32_t g_srTestBadBucket[4];
#endif
/* the lean loops' link: unclamped, easyZ bounds their depth. A bucket outside the table writes past it (P09: the rain
 * race's far clip took decorations past bucket 2047; the stray links reached the code and hung the console). */
inline void linkEasy(psyqo::Fragments::ChainEntry *ot, uint32_t *q, uint32_t words, int32_t z) {
#if SR_TEST
    if (z < 1 || z > s_testOtLast) {
        g_srTestBadBucket[0] = z, g_srTestBadBucket[1] = s_testOtLast, g_srTestBadBucket[3] = (int32_t)words;
        g_srTestBadBucket[2] = (int32_t)(uintptr_t)__builtin_return_address(0);
        sr::stop("world: a lean-path bucket outside the ordering table");
    }
#endif
    linkAt(ot, q, words, z);
}

/* The general face, out of line (slots packed two per word): the hot loops below hand it what they do not handle
 * (a vertex near the eye or nearer than the perspective limit, a face too large for the GPU, the band variant). */
__attribute__((noinline)) void faceOut(Ctx &x, bool quad, uint32_t s01, uint32_t s23, uint32_t flat, uint8_t flags,
                                       const SrTexRef &t) {
#if SR_PERF
    const uint16_t t0 = lines();
    const uint16_t c0 = cycles();
#endif
    face(x, quad, s01 & 0xffff, s01 >> 16, s23 & 0xffff, s23 >> 16, flat, flags, t);
#if SR_PERF
    g_srOutLines = g_srOutLines + (uint16_t)(lines() - t0);
    g_srCyc[6] = g_srCyc[6] + (uint16_t)(cycles() - c0);
#endif
}

/* The fade on the GTE (DPCS), from the loop's own registers; FC is set once per frame (draw()). */
inline uint32_t fadeGte(uint32_t c, int32_t z, int32_t fog0, int32_t fogK) {
    if (z <= fog0) return c;
    int32_t t = ((z - fog0) * fogK) >> 8;
    if (t > 4096) t = 4096;
    psyqo::GTE::write<Register::RGB, Unsafe>(c);
    psyqo::GTE::write<Register::IR0, psyqo::GTE::Safe>((uint32_t)t);
    psyqo::GTE::Kernels::dpcs();
    return psyqo::GTE::readRaw<Register::RGB2, psyqo::GTE::Safe>() & 0xffffff;
}

/* Hot face loops (WP9): the frame's limits in registers, the vertex arrays on the scratchpad, nothing spilled for
 * the common face. Same decisions as face(): far and fog-end skips, back faces, off-screen; what needs the clip
 * path or a split goes to faceOut. */
inline int32_t bucketOf(const Ctx &x, int32_t sum) {
    int32_t z = (sum + x.bias) >> kOtShift;
    if (z < 1) z = 1;
    if (z > (int32_t)x.otLast) z = x.otLast;
    return z;
}

/* off the screen (skip), or too large for the GPU (out) */
enum : unsigned { kOnScreen, kOffScreen, kTooWide };
inline unsigned screenTest(uint32_t a, uint32_t b, uint32_t c, uint32_t d) {
    /* branchless: off the screen when every corner is past one edge (sign bits of an AND / OR); "wide" is
     * conservative (a corner more than half the GPU's limit from corner a: x - ax in -255..256, y - ay in
     * -127..128, tested as one OR of the offsets; hot.S tests exactly the same), those faces take the general path */
    const int ax = sx(a), bx = sx(b), cx = sx(c), dx = sx(d), ay = sy(a), by = sy(b), cy = sy(c), dy = sy(d);
    const int off = (ax & bx & cx & dx) | (ay & by & cy & dy) |
                    ~((ax - kScreenW) | (bx - kScreenW) | (cx - kScreenW) | (dx - kScreenW)) |
                    ~((ay - kScreenH) | (by - kScreenH) | (cy - kScreenH) | (dy - kScreenH));
    if (off < 0) return kOffScreen;
    constexpr int hw = kEdgeMaxW / 2, hh = kEdgeMaxH / 2; /* 255, 127 */
    if (((unsigned)((bx - ax + hw) | (cx - ax + hw) | (dx - ax + hw)) > 2 * hw + 1) |
        ((unsigned)((by - ay + hh) | (cy - ay + hh) | (dy - ay + hh)) > 2 * hh + 1))
        return kTooWide;
    return kOnScreen;
}

/* P16 round 7 (tools/ps1/world_ab.sh AB_CLIP=2 AB_TINT=2): with the C face loops, tint 2 sends every face to faceOut
 * and none through the lean loops, so the clip path (render/clip.S or cell()) draws the whole world */
#if SR_TEST && !WORLD_ASM
#define SR_ALLCLIP (g_srWorldTint == 2)
#else
#define SR_ALLCLIP 0
#endif

#if WORLD_ASM
/* the assembly loops take s_xy / s_z through the context; g_srExp 3-5 (stops inside the loop) are C-only */
inline void stripFaces(Ctx &x, const SrStripFace *sf, unsigned n, const SrTexRef *tref) {
#if SR_PERF
    if (g_srExp == 1 || g_srExp == 7) return;
#endif
    x.xy = s_xy;
    x.z = s_z;
    sr_stripFaces(&x, sf, n, tref);
}
#else
__attribute__((noinline)) void stripFaces(Ctx &x, const SrStripFace *sf, unsigned n, const SrTexRef *tref) {
#if SR_PERF
    if (g_srExp == 1 || g_srExp == 7) return;
    const unsigned ex = g_srExp;
#endif
    uint32_t *q = x.prims + x.used;
    const SrVertex *vt = x.verts;
    const uint32_t *xy = s_xy;
    const int32_t *zz = s_z;
    for (unsigned b = 0, e = 2 * n; b < e; b += 2, sf++, xy += 2, zz += 2, vt += 2) {
        /* slots 0..3 = vertices b, b+1, b+3, b+2 */
        const int32_t z0 = zz[0], z1 = zz[1], z2 = zz[3], z3 = zz[2];
        int32_t zmax = z0 > z1 ? z0 : z1, zmin = z0 < z1 ? z0 : z1;
        const int32_t zmax2 = z2 > z3 ? z2 : z3, zmin2 = z2 < z3 ? z2 : z3;
        if (zmax2 > zmax) zmax = zmax2;
        if (zmin2 < zmin) zmin = zmin2;
        if (zmax > x.far4 || zmin > x.fog1) {
            x.far++;
            continue;
        }
#if SR_PERF
        if (ex == 3) continue;
#endif
        const unsigned fl = sf->flags;
        if (zmin < x.affineZ || zmax > x.outZ || SR_ALLCLIP) {
            x.used = q - x.prims;
            faceOut(x, true, b | ((b + 1) << 16), (b + 3) | ((b + 2) << 16), (fl & 0x80) ? gpuColour(sf->flat) : 0,
                    fl, tref[sf->tref]);
            q = x.prims + x.used;
            continue;
        }
        const uint32_t a = xy[0], bb = xy[1], c = xy[3], d = xy[2];
        if ((fl & 2) == 0 && crossGte(a, bb, c) < 0 && ((fl & 1) == 0 || crossGte(a, c, d) < 0)) {
            x.back++;
            continue;
        }
#if SR_PERF
        if (ex == 4) continue;
#endif
        const unsigned st = screenTest(a, bb, c, d);
        if (st == kOffScreen) continue;
#if SR_PERF
        if (ex == 5) continue;
#endif
        if (st == kTooWide) {
            x.used = q - x.prims;
            faceOut(x, true, b | ((b + 1) << 16), (b + 3) | ((b + 2) << 16), (fl & 0x80) ? gpuColour(sf->flat) : 0,
                    fl, tref[sf->tref]);
            q = x.prims + x.used;
            continue;
        }
        const uint32_t *t = tw(tref[sf->tref]);
        /* the scratchpad words again (one cycle each): keeping them live spills them to the stack in RAM */
        const volatile uint32_t *const vxy = xy;
        const volatile int32_t *const vz = zz;
        const int32_t sum = vz[0] + vz[1] + vz[2] + vz[3];
        const bool fade = zmax > x.fadeZ;
        x.fogged += fade;
        if ((fl & 0x80) || zmin > x.flatZ) {
            const uint32_t fc = gpuColour((fl & 0x80) ? sf->flat : vt[0].rgb);
            q[1] = 0x2c000000u | (fade ? fadeGte(fc, sum >> 2, x.fog0, x.fogK) : fc);
            q[2] = vxy[0];
            q[3] = t[0];
            q[4] = vxy[1];
            q[5] = t[1];
            q[6] = vxy[2];
            q[7] = t[2] >> 16;
            q[8] = vxy[3];
            q[9] = t[2] & 0xffff;
            linkAt(x.ot, q, 9, bucketOf(x, sum));
            q += 10;
            x.flat++;
        } else {
            uint32_t c0 = gpuColour(vt[0].rgb), c1 = gpuColour(vt[1].rgb), c2 = gpuColour(vt[3].rgb),
                     c3 = gpuColour(vt[2].rgb);
            if (fade) {
                c0 = fadeGte(c0, vz[0], x.fog0, x.fogK);
                c1 = fadeGte(c1, vz[1], x.fog0, x.fogK);
                c2 = fadeGte(c2, vz[3], x.fog0, x.fogK);
                c3 = fadeGte(c3, vz[2], x.fog0, x.fogK);
            }
            q[1] = 0x3c000000u | c0;
            q[2] = vxy[0];
            q[3] = t[0];
            q[4] = c1;
            q[5] = vxy[1];
            q[6] = t[1];
            q[7] = c3;
            q[8] = vxy[2];
            q[9] = t[2] >> 16;
            q[10] = c2;
            q[11] = vxy[3];
            q[12] = t[2] & 0xffff;
            linkAt(x.ot, q, 12, bucketOf(x, sum));
            q += 13;
        }
        x.faces++;
    }
    x.used = q - x.prims;
}
#endif

#if WORLD_ASM
inline void decoFaces(Ctx &x, const SrDecoFace *df, unsigned n, const SrTexRef *tref) {
#if SR_PERF
    if (g_srExp == 1 || g_srExp == 6) return;
#endif
    x.xy = s_xy;
    x.z = s_z;
    sr_decoFaces(&x, df, n, tref);
}
#else
__attribute__((noinline)) void decoFaces(Ctx &x, const SrDecoFace *df, unsigned n, const SrTexRef *tref) {
#if SR_PERF
    if (g_srExp == 1 || g_srExp == 6) return;
    const unsigned ex = g_srExp;
#endif
    uint32_t *q = x.prims + x.used;
    const SrVertex *const vt = x.verts;
    const uint32_t *const xy = s_xy;
    const int32_t *const zz = s_z;
    for (const SrDecoFace *e = df + n; df < e; df++) {
        const unsigned hi = df->hi, fl = df->flags;
        const bool quad = fl & 0x80;
        const unsigned s0 = df->i0 | ((hi & 1u) << 8), s1 = df->i1 | ((hi & 2u) << 7), s2 = df->i2 | ((hi & 4u) << 6);
        const unsigned s3 = quad ? df->i3 | ((hi & 8u) << 5) : s2;
        const int32_t z0 = zz[s0], z1 = zz[s1], z2 = zz[s2], z3 = zz[s3];
        int32_t zmax = z0 > z1 ? z0 : z1, zmin = z0 < z1 ? z0 : z1;
        const int32_t zmax2 = z2 > z3 ? z2 : z3, zmin2 = z2 < z3 ? z2 : z3;
        if (zmax2 > zmax) zmax = zmax2;
        if (zmin2 < zmin) zmin = zmin2;
        if (zmax > x.far4 || zmin > x.fog1) {
            x.far++;
            continue;
        }
#if SR_PERF
        if (ex == 3) continue;
#endif
        if (zmin < x.affineZ || zmax > x.outZ || SR_ALLCLIP) {
            x.used = q - x.prims;
            faceOut(x, quad, s0 | (s1 << 16), s2 | (s3 << 16), 0, fl & 0x7f, tref[df->tref]);
            q = x.prims + x.used;
            continue;
        }
        const uint32_t a = xy[s0], bb = xy[s1], c = xy[s2], d = xy[s3];
        if ((fl & 2) == 0 && crossGte(a, bb, c) < 0 && (!quad || (fl & 1) == 0 || crossGte(a, c, d) < 0)) {
            x.back++;
            continue;
        }
#if SR_PERF
        if (ex == 4) continue;
#endif
        const unsigned st = screenTest(a, bb, c, d);
        if (st == kOffScreen) continue;
#if SR_PERF
        if (ex == 5) continue;
#endif
        if (st == kTooWide) {
            x.used = q - x.prims;
            faceOut(x, quad, s0 | (s1 << 16), s2 | (s3 << 16), 0, fl & 0x7f, tref[df->tref]);
            q = x.prims + x.used;
            continue;
        }
        const uint32_t *t = tw(tref[df->tref]);
        const volatile uint32_t *const vxy = xy;
        const volatile int32_t *const vz = zz;
        const bool fade = zmax > x.fadeZ;
        x.fogged += fade;
        if (zmin > x.flatZ) { /* reserve step: flat-textured, the first corner's colour */
            uint32_t fc = gpuColour(vt[s0].rgb);
            if (fade) fc = fadeGte(fc, vz[s0], x.fog0, x.fogK);
            if (quad) {
                q[1] = 0x2c000000u | fc;
                q[2] = vxy[s0];
                q[3] = t[0];
                q[4] = vxy[s1];
                q[5] = t[1];
                q[6] = vxy[s3];
                q[7] = t[2] >> 16;
                q[8] = vxy[s2];
                q[9] = t[2] & 0xffff;
                linkAt(x.ot, q, 9, bucketOf(x, vz[s0] + vz[s1] + vz[s2] + vz[s3]));
                q += 10;
            } else {
                q[1] = 0x24000000u | fc;
                q[2] = vxy[s0];
                q[3] = t[0];
                q[4] = vxy[s1];
                q[5] = t[1];
                q[6] = vxy[s2];
                q[7] = t[2] & 0xffff;
                linkAt(x.ot, q, 7, bucketOf(x, vz[s0] + vz[s1] + 2 * vz[s2]));
                q += 8;
            }
            x.flat++;
            x.faces++;
            continue;
        }
        uint32_t c0 = gpuColour(vt[s0].rgb), c1 = gpuColour(vt[s1].rgb), c2 = gpuColour(vt[s2].rgb);
        if (quad) {
            uint32_t c3 = gpuColour(vt[s3].rgb);
            if (fade) {
                c0 = fadeGte(c0, vz[s0], x.fog0, x.fogK);
                c1 = fadeGte(c1, vz[s1], x.fog0, x.fogK);
                c2 = fadeGte(c2, vz[s2], x.fog0, x.fogK);
                c3 = fadeGte(c3, vz[s3], x.fog0, x.fogK);
            }
            q[1] = 0x3c000000u | c0;
            q[2] = vxy[s0];
            q[3] = t[0];
            q[4] = c1;
            q[5] = vxy[s1];
            q[6] = t[1];
            q[7] = c3;
            q[8] = vxy[s3];
            q[9] = t[2] >> 16;
            q[10] = c2;
            q[11] = vxy[s2];
            q[12] = t[2] & 0xffff;
            linkAt(x.ot, q, 12, bucketOf(x, vz[s0] + vz[s1] + vz[s2] + vz[s3]));
            q += 13;
        } else {
            if (fade) {
                c0 = fadeGte(c0, vz[s0], x.fog0, x.fogK);
                c1 = fadeGte(c1, vz[s1], x.fog0, x.fogK);
                c2 = fadeGte(c2, vz[s2], x.fog0, x.fogK);
            }
            q[1] = 0x34000000u | c0;
            q[2] = vxy[s0];
            q[3] = t[0];
            q[4] = c1;
            q[5] = vxy[s1];
            q[6] = t[1];
            q[7] = c2;
            q[8] = vxy[s2];
            q[9] = t[2] & 0xffff;
            linkAt(x.ot, q, 9, bucketOf(x, vz[s0] + vz[s1] + 2 * vz[s2]));
            q += 10;
        }
        x.faces++;
    }
    x.used = q - x.prims;
}
#endif

/* Hot loop for one 4 x 4 block of ground tiles (corners j * 5 + i on the scratchpad): flat-textured, double-sided,
 * affine, into the farthest bucket. Same decisions as face(); the near plane and faces too large for the GPU go to
 * faceOut. */
#if WORLD_ASM
inline void gridTiles(Ctx &x, const uint8_t *tm, const uint8_t *gvis, const SrTexRef *gtrf, uint32_t colour) {
    x.xy = s_xy;
    x.z = s_z;
    sr_gridTiles(&x, tm, gvis, gtrf, colour);
}
#else
__attribute__((noinline)) void gridTiles(Ctx &x, const uint8_t *tm, const uint8_t *gvis, const SrTexRef *gtrf,
                                         uint32_t colour) {
    uint32_t *q = x.prims + x.used;
    psyqo::Fragments::ChainEntry *const last = x.ot + x.otLast;
    unsigned n = 0;
    for (unsigned j = 0; j < 4; j++, tm += 256)
        for (unsigned i = 0; i < 4; i++) {
            const unsigned tile = tm[i];
            if (tile >= 120 || !gvis[tile]) continue;
            const unsigned a = j * 5 + i;
            const volatile int32_t *const vz = s_z + a;
            const int32_t z0 = vz[0], z1 = vz[1], z2 = vz[6], z3 = vz[5];
            int32_t zmax = z0 > z1 ? z0 : z1, zmin = z0 < z1 ? z0 : z1;
            const int32_t zmax2 = z2 > z3 ? z2 : z3, zmin2 = z2 < z3 ? z2 : z3;
            if (zmax2 > zmax) zmax = zmax2;
            if (zmin2 < zmin) zmin = zmin2;
            if (zmax > x.far4 || zmin > x.fog1) {
                x.far++;
                continue;
            }
            const volatile uint32_t *const vxy = s_xy + a;
            if (zmin < kNearSz || zmax > x.outZ || SR_ALLCLIP) {
                x.used = q - x.prims;
                const unsigned before = x.faces;
                faceOut(x, true, a | ((a + 1) << 16), (a + 6) | ((a + 5) << 16), colour, 2, gtrf[tile]);
                x.gridTiles += x.faces - before;
                q = x.prims + x.used;
                continue;
            }
            const unsigned st = screenTest(vxy[0], vxy[1], vxy[6], vxy[5]);
            if (st == kOffScreen) continue;
            if (st == kTooWide) {
                x.used = q - x.prims;
                const unsigned before = x.faces;
                faceOut(x, true, a | ((a + 1) << 16), (a + 6) | ((a + 5) << 16), colour, 2, gtrf[tile]);
                x.gridTiles += x.faces - before;
                q = x.prims + x.used;
                continue;
            }
            const uint32_t *t = tw(gtrf[tile]);
            uint32_t c = colour;
            if (zmax > x.fadeZ) {
                c = fadeGte(c, (vz[0] + vz[1] + vz[5] + vz[6]) >> 2, x.fog0, x.fogK);
                x.fogged++;
            }
            q[1] = 0x2c000000u | c;
            q[2] = vxy[0];
            q[3] = t[0];
            q[4] = vxy[1];
            q[5] = t[1];
            q[6] = vxy[5];
            q[7] = t[2] >> 16;
            q[8] = vxy[6];
            q[9] = t[2] & 0xffff;
            linkAt(last, q, 9, 0);
            q += 10;
            n++;
        }
    x.used = q - x.prims;
    x.faces += n;
    x.flat += n;
    x.gridTiles += n;
}
#endif

/* ---- lean path (WP9) ---------------------------------------------------------------------------------- */

/* An object whose bounding sphere (radius `r`, the cull centre) lies wholly beyond the perspective-split depth,
 * wholly nearer than the fade band and smaller on screen than 240 pixels: none of its faces can need the clip
 * path, the far or fog tests, the fade or the GPU-size test, so its faces take the lean loops below. Only the
 * back-face test and the packet remain. */
inline bool easyObject(const Camera &c, const Ctx &x, int32_t ox, int32_t oy, int32_t oz, int32_t r) {
    const int32_t dx = ox - c.x, dy = oy - c.y, dz = oz - c.z;
    const int32_t cz = (c.m[6] * dx + c.m[7] * dy + c.m[8] * dz) >> 12;
    const int32_t zn = cz - r;
    if (4 * zn < kAffineZ || 4 * (cz + r) > x.easyZ) return false;
    return 512 * r < 240 * zn;
}

/* The same for a ground-grid block, drawn affine (no perspective limit): `r` bounds the block, `tile` one tile's
 * diagonal. Every corner at least 200 world units in front (no near plane; corners stay inside the GPU's range),
 * the whole block nearer than the fade band, and one tile smaller on screen than 255 pixels. `cz` is the block
 * centre's camera depth (the cull camera's: it shares the eye and the rows). */
inline bool easyGridZ(const Ctx &x, int32_t cz, int32_t r, int32_t tile) {
    const int32_t zn = cz - r;
    if (zn < 200 || 4 * (cz + r) > x.fog0) return false;
    return tile < zn;
}

/* A track part's strip faces (slots 2f, 2f+1, 2f+3, 2f+2), all quads. The bucket needs no clamp here: the depth
 * sum is at most 4 x easyZ + kRoadBias, inside the ordering table (draw() caps easyZ; fog0 alone is not enough: it
 * follows the game's far clip, and a far clip past about 2,400 took it past the table's end). */
__attribute__((noinline)) void easyStrip(Ctx &x, const SrStripFace *sf, unsigned n, const SrTexRef *tref) {
    uint32_t *q = x.prims + x.used;
    psyqo::Fragments::ChainEntry *const ot = x.ot;
    const int32_t bias = x.bias;
    unsigned back = 0, flat = 0;
    const SrVertex *const vt = x.verts;
    const uint32_t *xy = s_xy;
    const int32_t *z = s_z;
    for (const SrStripFace *e = sf + n; sf < e; sf++, xy += 2, z += 2) {
        const uint32_t a = xy[0], b = xy[1], c = xy[3], d = xy[2];
        const unsigned fl = sf->flags;
        if ((fl & 2) == 0 && crossGte(a, b, c) < 0 && ((fl & 1) == 0 || crossGte(a, c, d) < 0)) {
            back++;
            continue;
        }
        const uint32_t *t = tw(tref[sf->tref]);
        const int32_t bucket = (z[0] + z[1] + z[2] + z[3] + bias) >> kOtShift;
        const uint32_t fc = (fl & 0x80) ? gpuColour(sf->flat) : 0;
        if (fc) {
            q[1] = 0x2c000000u | fc;
            q[2] = a;
            q[3] = t[0];
            q[4] = b;
            q[5] = t[1];
            q[6] = d;
            q[7] = t[2] >> 16;
            q[8] = c;
            q[9] = t[2] & 0xffff;
            linkEasy(ot, q, 9, bucket);
            q += 10;
            flat++;
        } else {
            const SrVertex *col = vt + (xy - s_xy);
            q[1] = 0x3c000000u | gpuColour(col[0].rgb);
            q[2] = a;
            q[3] = t[0];
            q[4] = gpuColour(col[1].rgb);
            q[5] = b;
            q[6] = t[1];
            q[7] = gpuColour(col[3].rgb);
            q[8] = d;
            q[9] = t[2] >> 16;
            q[10] = gpuColour(col[2].rgb);
            q[11] = c;
            q[12] = t[2] & 0xffff;
            linkEasy(ot, q, 12, bucket);
            q += 13;
        }
    }
    const unsigned drawn = n - back;
    x.used = q - x.prims;
    x.faces += drawn;
    x.easy += drawn;
    x.back += back;
    x.flat += flat;
}

/* A decoration's faces (9-bit indices, quads and triangles, never flat). */
__attribute__((noinline)) void easyDeco(Ctx &x, const SrDecoFace *df, unsigned n, const SrTexRef *tref) {
    uint32_t *q = x.prims + x.used;
    psyqo::Fragments::ChainEntry *const ot = x.ot;
    const int32_t bias = x.bias;
    unsigned back = 0;
    const SrVertex *const vt = x.verts;
    for (const SrDecoFace *e = df + n; df < e; df++) {
        const unsigned h = df->hi, fl = df->flags;
        const unsigned s0 = df->i0 | ((h & 1u) << 8), s1 = df->i1 | ((h & 2u) << 7), s2 = df->i2 | ((h & 4u) << 6);
        const uint32_t a = s_xy[s0], b = s_xy[s1], c = s_xy[s2];
        const uint32_t *t = tw(tref[df->tref]);
        if (fl & 0x80) {
            const unsigned s3 = df->i3 | ((h & 8u) << 5);
            const uint32_t d = s_xy[s3];
            if ((fl & 2) == 0 && crossGte(a, b, c) < 0 && ((fl & 1) == 0 || crossGte(a, c, d) < 0)) {
                back++;
                continue;
            }
            q[1] = 0x3c000000u | gpuColour(vt[s0].rgb);
            q[2] = a;
            q[3] = t[0];
            q[4] = gpuColour(vt[s1].rgb);
            q[5] = b;
            q[6] = t[1];
            q[7] = gpuColour(vt[s3].rgb);
            q[8] = d;
            q[9] = t[2] >> 16;
            q[10] = gpuColour(vt[s2].rgb);
            q[11] = c;
            q[12] = t[2] & 0xffff;
            linkEasy(ot, q, 12, (s_z[s0] + s_z[s1] + s_z[s2] + s_z[s3] + bias) >> kOtShift);
            q += 13;
        } else {
            if ((fl & 2) == 0 && crossGte(a, b, c) < 0) {
                back++;
                continue;
            }
            q[1] = 0x34000000u | gpuColour(vt[s0].rgb);
            q[2] = a;
            q[3] = t[0];
            q[4] = gpuColour(vt[s1].rgb);
            q[5] = b;
            q[6] = t[1];
            q[7] = gpuColour(vt[s2].rgb);
            q[8] = c;
            q[9] = t[2] & 0xffff;
            linkEasy(ot, q, 9, (s_z[s0] + s_z[s1] + 2 * s_z[s2] + bias) >> kOtShift);
            q += 10;
        }
    }
    const unsigned drawn = n - back;
    x.used = q - x.prims;
    x.faces += drawn;
    x.easy += drawn;
    x.back += back;
}

struct WorldCtx {
    Ctx c;
};

namespace {
__attribute__((section(".scratchpad"))) WorldCtx s_wctx;
}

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
    m_dcl = reinterpret_cast<const SrDecoCluster *>(sec(SRPK_ID('D', 'C', 'L', 'U')));
    m_tref = reinterpret_cast<const SrTexRef *>(sec(SRPK_ID('T', 'R', 'E', 'F')));
    m_grid = reinterpret_cast<const SrGridInfo *>(sec(SRPK_ID('G', 'R', 'I', 'D')));
    m_gvis = sec(SRPK_ID('G', 'V', 'I', 'S'));
    m_gtrf = reinterpret_cast<const SrTexRef *>(sec(SRPK_ID('G', 'T', 'R', 'F')));
    m_tmap = sec(SRPK_ID('T', 'M', 'A', 'P'));
    m_glod = reinterpret_cast<const SrGridLod *>(sec(SRPK_ID('G', 'L', 'O', 'D')));
    m_impi = reinterpret_cast<const SrImpInfo *>(sec(SRPK_ID('I', 'M', 'P', 'I')));
    m_impo = reinterpret_cast<const SrImpostor *>(sec(SRPK_ID('I', 'M', 'P', 'O')));
    m_impv = reinterpret_cast<const SrImpView *>(sec(SRPK_ID('I', 'M', 'P', 'V')));
    m_impx = sec(SRPK_ID('I', 'M', 'P', 'X'));
    if (!m_impi || !m_impo || !m_impv || !m_impx || !m_decos || !m_impi->count) m_impx = nullptr;
#if SR_TEST
    for (unsigned k = 0; m_impx && k < m_impi->count; k++) { /* drawImpostor indexes views with k & (nviews - 1) */
        const SrImpostor &im = m_impo[k];
        const unsigned n = im.nviews;
        if ((n != 1 && n != 4 && n != 8) || im.deco >= m_info->ndecs || m_impx[im.deco] != k || !im.depth)
            sr::stop("world: impostor record");
    }
#endif
    for (unsigned v = 0; v < 2; v++)
        for (unsigned k = 0; k < kMaxCellObjects / 32; k++) m_impOn[v][k] = 0;
#if SR_GAME
    /* Radiant Emerald (INFO flags bit 0): the game's load colours (three Random() draws a vertex, track_geometry.c) are
     * overwritten each frame for every vertex in front of the camera (P12 WP4, emeraldColours); the console makes its own
     * load colours the same way, and the table. Flat faces are drawn Gouraud there. */
    s_emOn = m_info && (m_info->flags & 1) && m_pv;
    if (s_emOn) {
        for (unsigned k = 0; k < 256; k++) {
            int c = ((g_sinTable[16 * k + 8] << 6) + 0x100020) >> 13;
            c = c < 0 ? 0 : c > 255 ? 255 : c;
            s_emSin[k] = (uint8_t)(c >> 3);
        }
        /* the load colours: three draws a vertex from the renderer's own generator (never the game's Random()) */
        uint32_t seed = 0x5352u;
        auto colour = [&seed]() {
            uint16_t c = 0;
            for (unsigned ch = 0; ch < 3; ch++) {
                seed = seed * 0x41C64E6Du + 0x3039u;
                c |= (uint16_t)(((seed >> 16) & 0x7FFF) >> 10) << (5 * ch);
            }
            return c;
        };
        auto *pv = const_cast<SrVertex *>(m_pv);
        for (unsigned i = 0; i < m_info->npvtx; i++) pv[i].rgb = colour();
        auto *dv = const_cast<SrVertex *>(m_dv);
        for (unsigned i = 0; dv && i < m_info->ndvtx; i++) dv[i].rgb = colour();
        auto *pf = const_cast<SrStripFace *>(m_pf);
        for (unsigned i = 0; pf && i < m_info->npfac; i++) pf[i].flags &= 0x7f, pf[i].flat = 0;
    }
#endif
    if (!m_gvis || !m_gtrf || !m_tmap) m_grid = nullptr;
    for (unsigned r = 0; r < 32; r++) {
        m_gridBlocks[r] = 0;
        for (unsigned b = 0; b < 32 && m_grid; b++)
            for (unsigned t = 0; t < 16; t++) {
                const unsigned tile = m_tmap[(r * 4 + t / 4) * 256 + b * 4 + t % 4];
                if (tile < 120 && m_gvis[tile]) {
                    m_gridBlocks[r] |= 1u << b;
                    break;
                }
            }
    }
    /* texture references are read as words (tw) */
    if (!m_info || !m_parts || !m_pv || !m_pf || !m_tref || (((uintptr_t)m_tref | (uintptr_t)m_gtrf) & 3)) {
        m_info = nullptr;
        return false;
    }
    /* draw() keeps one bit per object on its stack */
    if (m_info->nparts + (m_decos ? m_info->ndecs : 0) > kMaxCellObjects) {
        m_info = nullptr;
        return false;
    }
    buildCells();
    return true;
}

/* A far ground block (P05b, plan WP2: the Dreamcast port's LOD idea, render_grid_d3d.c) as one quad over its 4 x 4
 * tiles, textured from the LOD page (2 x 2 texels a tile: texels 8 bc .. 8 bc + 7, 8 br .. 8 br + 7, inclusive as
 * the tiles' references), corners in s_xy / s_z 0..3 = (x0, z0), (x1, z0), (x0, z1), (x1, z1). Skipped when wholly
 * past the fog end or off the screen; false when the tiles must draw it (a corner near the eye or past the band
 * depth, or too large for the GPU). Flat-textured in the grid colour, faded at the corners' mean depth. */
bool lodBlock(Ctx &x, unsigned bc, unsigned br, uint32_t colour, uint32_t clut, uint32_t page) {
    const int32_t z0 = s_z[0], z1 = s_z[1], z2 = s_z[2], z3 = s_z[3];
    int32_t zmax = z0 > z1 ? z0 : z1, zmin = z0 < z1 ? z0 : z1;
    const int32_t zmax2 = z2 > z3 ? z2 : z3, zmin2 = z2 < z3 ? z2 : z3;
    if (zmax2 > zmax) zmax = zmax2;
    if (zmin2 < zmin) zmin = zmin2;
    if (zmin > x.fog1) {
        x.far++;
        return true;
    }
    if (zmin < kNearSz || zmax > x.outZ) return false;
    const uint32_t *const xy = s_xy;
    const unsigned st = screenTest(xy[0], xy[1], xy[3], xy[2]);
    if (st == kOffScreen) return true;
    if (st == kTooWide) return false;
    uint32_t c = colour;
    if (zmax > x.fadeZ) {
        c = fadeGte(c, (z0 + z1 + z2 + z3) >> 2, x.fog0, x.fogK);
        x.fogged++;
    }
    const uint32_t u0 = 8 * bc, u1 = u0 + 7, v0 = (8 * br) << 8, v1 = v0 + (7 << 8);
    uint32_t *q = x.prims + x.used;
    q[1] = 0x2c000000u | c;
    q[2] = xy[0];
    q[3] = u0 | v0 | (clut + ((((br >> 3) << 2) + (bc >> 3)) << 16)); /* 4-bit page (P08): a CLUT per 64 x 64 cell */
    q[4] = xy[1];
    q[5] = u1 | v0 | page;
    q[6] = xy[2];
    q[7] = u0 | v1;
    q[8] = xy[3];
    q[9] = u1 | v1;
    linkAt(x.ot + x.otLast, q, 9, 0);
    x.used += 10;
    x.faces++;
    x.flat++;
    x.gridTiles++;
    return true;
}

/* The ground grid (RenderPlayfieldGridD3D): 128 x 128 tiles at y = 0, tile (r, c) drawn when its TMAP tile number
 * is visible on this course. Walked in 4 x 4-tile blocks: a block is skipped when it holds no drawn tile (bitmap
 * from bind) or fails the object test (centre, radius = half its diagonal); a block's 25 corners are transformed
 * once. A tile is skipped as the game skips it, when a corner is past the far distance; it goes through face()
 * like a track face (clip path near the eye), flat-textured in the game's grid colour, never culled, and into the
 * farthest bucket: the grid is drawn before the track and the decorations (the game draws it with a depth bias
 * of 64 behind them). Returns the blocks drawn. */
unsigned World::drawGrid(const Camera &cam, WorldCtx &w) {
    static SrVertex gv[25 + 2];
    const SrGridInfo &g = *m_grid;
    const uint32_t colour = gpuColour(g.rgb);
    const int32_t asx = g.sx < 0 ? -g.sx : g.sx, asz = g.sz < 0 ? -g.sz : g.sz;
    const int32_t radius = ((asx + asz) * 4 * 3 / 4) >> 4; /* > half the diagonal of 4 x 4 tiles */
    /* the lean test's bounds: half the block's diagonal (2 sqrt(a^2 + b^2) <= 2 max + min) and one tile's
     * diagonal (<= a + b), world units */
    const int32_t amax = asx > asz ? asx : asz, amin = asx > asz ? asz : asx;
    const int32_t tight = ((2 * amax + amin) >> 4) + 1;
    const int32_t tileDiag = ((asx + asz) >> 4) + 1;
    Ctx &x = w.c;
    x.bias = 1 << 28; /* clamps to the last bucket */
    x.affineZ = 0;    /* ground tiles are drawn affine: only the GPU-size and near-plane splits (P05) */
    x.verts = gv;
    unsigned blocks = 0;
    Camera cull = cam;
    cull.far8 = x.fog1 / 4 + 1;
#if SR_PERF
    uint32_t lap[3] = {};
    uint16_t mark = lines();
#define SR_GLAP(k)                         \
    do {                                   \
        const uint16_t now_ = lines();     \
        lap[k] += (uint16_t)(now_ - mark); \
        mark = now_;                       \
    } while (0)
#else
#define SR_GLAP(k) \
    do {           \
    } while (0)
#endif
    /* only blocks within the far distance of the camera: a window of rows and a column mask */
    const int32_t span = cam.far8 + radius;
    auto blockOf = [](int32_t v, int32_t o, int32_t step) { /* block index of world v (step in 1/16, signed) */
        return (int32_t)(((int64_t)v * 16 - o) / (step * 4));
    };
    int32_t c0 = blockOf(cam.x - (g.sx > 0 ? span : -span), g.x0, g.sx) - 1;
    int32_t c1 = blockOf(cam.x + (g.sx > 0 ? span : -span), g.x0, g.sx) + 1;
    int32_t r0 = blockOf(cam.z - (g.sz > 0 ? span : -span), g.z0, g.sz) - 1;
    int32_t r1 = blockOf(cam.z + (g.sz > 0 ? span : -span), g.z0, g.sz) + 1;
    if (c0 < 0) c0 = 0;
    if (r0 < 0) r0 = 0;
    if (c1 > 31) c1 = 31;
    if (r1 > 31) r1 = 31;
    if (c0 > c1 || r0 > r1) return 0;
    const uint32_t colMask = (c1 - c0 == 31 ? ~0u : ((1u << (c1 - c0 + 1)) - 1)) << c0;
    /* objectVisible's tests per block with each row's y and z products computed once: a block adds only its own
     * x products (the same 32-bit sums, so the same decisions) */
    unsigned lodPct = s_viewLodPct ? s_viewLodPct : kLodPct;
#if SR_TEST || SR_PERF
    if (g_srLodPct) lodPct = g_srLodPct;
#endif
    const int32_t lodW = m_glod && lodPct < 100 ? cam.far8 * (int32_t)lodPct / 100 : 0x7fffffff;
    static SrVertex lv[4 + 2];
    const uint32_t lodClut = m_glod ? (uint32_t)m_glod->clut << 16 : 0, lodPage = m_glod ? (uint32_t)m_glod->tpage << 16 : 0;
    const int16_t *const cm = cull.m;
    const int32_t dy = -cull.y;
    const int32_t farR = cull.far8 + radius;
    const unsigned xs = s_xHalfShift, ys = s_yHalfShift;
    for (unsigned br = (unsigned)r0; br <= (unsigned)r1; br++) {
        uint32_t row = m_gridBlocks[br] & colMask;
        const int32_t z0 = g.z0 + (int32_t)(br * 4) * g.sz;
        const int32_t dz = ((z0 + 2 * g.sz) >> 4) - cull.z;
        const int32_t rowX = cm[1] * dy + cm[2] * dz;
        const int32_t rowY = cm[4] * dy + cm[5] * dz;
        const int32_t rowZ = cm[7] * dy + cm[8] * dz;
        while (row) {
            const unsigned bc = ctz32(row);
            row &= row - 1;
            const int32_t x0 = g.x0 + (int32_t)(bc * 4) * g.sx;
            const int32_t dx = ((x0 + 2 * g.sx) >> 4) - cull.x;
            /* culled at the fog end, as the track (see draw()) */
            const int32_t bz = (cm[6] * dx + rowZ) >> 12;
            int32_t cz = bz;
            bool vis = cz <= farR && cz >= -radius;
            if (vis) {
                if (cz < 1) cz = 1;
                const int32_t cx = (cm[0] * dx + rowX) >> 12;
                const int32_t wcz = (160 * cz) >> xs;
                vis = !(256 * (cx - radius) > wcz - cz || 256 * (cx + radius) < -wcz);
                if (vis) {
                    const int32_t cy = (cm[3] * dx + rowY) >> 12;
                    const int32_t hcz = (120 * cz) >> ys;
                    vis = !(-256 * (cy + radius) > hcz - cz || 256 * (cy - radius) > hcz);
                }
            }
            SR_GLAP(0);
            if (!vis) continue;
            if (x.used + 16 * 13u > x.words) {
                g_srWorld[kWdDropped] = g_srWorld[kWdDropped] + 1;
                continue;
            }
            blocks++;
            if (bz - radius >= lodW) {
                /* far: the block's four corners, one quad from the LOD page (or the tiles when it cannot) */
                const int32_t xa = x0 >> 4, xb = (x0 + 4 * g.sx) >> 4, za = z0 >> 4, zb = (z0 + 4 * g.sz) >> 4;
                lv[0] = {(int16_t)xa, 0, (int16_t)za, g.rgb};
                lv[1] = {(int16_t)xb, 0, (int16_t)za, g.rgb};
                lv[2] = {(int16_t)xa, 0, (int16_t)zb, g.rgb};
                lv[3] = {(int16_t)xb, 0, (int16_t)zb, g.rgb};
                s_xy = s_xySp;
                s_z = s_zGrid;
                transformTo(lv, 4, s_xySp, s_zGrid);
                if (lodBlock(x, bc, br, colour, lodClut, lodPage)) {
                    SR_GLAP(2);
                    continue;
                }
                x.verts = gv;
            }
#if WORLD_ASM
            /* built in registers and transformed at once (hot.S): the same records and SXY / SZ as below */
            s_xy = s_xySp;
            s_z = s_zGrid;
            const SrGridCorners gc = {x0, z0, g.sx, g.sz, (uint32_t)g.rgb << 16, gv, s_xySp, s_zGrid};
            sr_gridCorners(&gc);
#else
            SrVertex *v = gv;
            int32_t zz = z0;
            for (unsigned j = 0; j < 5; j++, zz += g.sz) {
                int32_t xx = x0;
                for (unsigned i = 0; i < 5; i++, xx += g.sx, v++) {
                    v->x = (int16_t)(xx >> 4);
                    v->y = 0;
                    v->z = (int16_t)(zz >> 4);
                    v->rgb = g.rgb;
                }
            }
            s_xy = s_xySp;
            s_z = s_zGrid;
            transformTo(gv, 25, s_xySp, s_zGrid);
#endif
            SR_GLAP(1);
            const uint8_t *tm = m_tmap + (br * 4) * 256 + bc * 4;
            if (colour && easyGridZ(x, bz, tight, tileDiag)) {
                /* lean: every tile flat-textured into the last bucket, no per-tile test (the game draws the grid
                 * double-sided) */
#if WORLD_ASM
                x.xy = s_xy;
                x.z = s_z;
                sr_gridLean(&x, tm, m_gvis, m_gtrf, colour);
#else
                uint32_t *q = x.prims + x.used;
                psyqo::Fragments::ChainEntry *const last = x.ot + x.otLast;
                const uint32_t *const xy = s_xy;
                unsigned n = 0;
                for (unsigned j = 0; j < 4; j++, tm += 256)
                    for (unsigned i = 0; i < 4; i++) {
                        const unsigned tile = tm[i];
                        if (tile >= 120 || !m_gvis[tile]) continue;
                        const unsigned a = j * 5 + i;
                        const uint32_t *t = tw(m_gtrf[tile]);
                        q[1] = 0x2c000000u | colour;
                        q[2] = xy[a];
                        q[3] = t[0];
                        q[4] = xy[a + 1];
                        q[5] = t[1];
                        q[6] = xy[a + 5];
                        q[7] = t[2] >> 16;
                        q[8] = xy[a + 6];
                        q[9] = t[2] & 0xffff;
                        linkAt(last, q, 9, 0);
                        q += 10;
                        n++;
                    }
                x.used = q - x.prims;
                x.faces += n;
                x.flat += n;
                x.easy += n;
                x.gridTiles += n;
#endif
                SR_GLAP(2);
                continue;
            }
            gridTiles(x, tm, m_gvis, m_gtrf, colour);
            SR_GLAP(2);
        }
    }
#if SR_PERF
    g_srGridLines[0] = lap[0];
    g_srGridLines[1] = lap[1];
    g_srGridLines[2] = lap[2];
#endif
#undef SR_GLAP
    return blocks;
}

/* ---- backdrop: sky and water (ComputeParallaxAndPlayfieldState, RenderParallaxStripsD3D, FUN_0045ca28) ------ */

namespace {

constexpr int32_t kPanW = 1664;   /* g_parallaxWidth: 6.5 strips of 256 */
constexpr int kBand = 256;        /* g_projScaleXCurrent at 320 x 240: a strip's width; half for strip 6 */
constexpr int kSkyH = 128;        /* g_projScaleY / 2: the strips' height */
constexpr int kRowH = 16;         /* g_projScaleY / 16: a water row */
constexpr int kSub = 32;          /* g_projScaleXCurrent / 8: a water substrip */

/* The game's per-course panorama offset (ComputeParallaxAndPlayfieldState's switch), course 1..5 */
const uint8_t kPanMult[6] = {0, 0x60, 0x46, 0x6F, 0x66, 0x4D};

/* Water gradient s_waterColors (0x4FC5A8). FUN_0045ca28 sets no texture mode: the water inherits the frame's,
 * ADD_SIGNED on the desktop reference (texel + c - 1/2; P09 WP3, docs/ps1/look.md §3). The GPU cannot add from a
 * textured primitive, so each channel splits at 1/2: the part below it stays a modulation (GP0 colour min(c, 128):
 * texel x c / 128, exact for a mid texel, WP1's rule), the part above it is drawn as additive bands after the rows
 * (max(c - 128, 0)). Every channel of the gradient is linear between rows 0, 2, 4 and 8, so three Gouraud bands
 * carry it exactly. */
constexpr uint32_t ch(uint32_t argb, int k) { return (argb >> (16 - 8 * k)) & 0xff; }
constexpr uint32_t waterMod(uint32_t argb) {
    return (ch(argb, 0) < 128 ? ch(argb, 0) : 128) | ((ch(argb, 1) < 128 ? ch(argb, 1) : 128) << 8) |
           ((ch(argb, 2) < 128 ? ch(argb, 2) : 128) << 16);
}
constexpr uint32_t waterAdd(uint32_t argb) {
    return (ch(argb, 0) > 128 ? ch(argb, 0) - 128 : 0) | ((ch(argb, 1) > 128 ? ch(argb, 1) - 128 : 0) << 8) |
           ((ch(argb, 2) > 128 ? ch(argb, 2) - 128 : 0) << 16);
}
constexpr uint32_t kWaterArgb[9] = {0x3F5F7F, 0x4F6F8F, 0x5F7F9F, 0x6F8FAF, 0x7F9FBF,
                                    0x8FAFCF, 0x9FBFDF, 0xAFCFEF, 0xBFDFFF};
const uint32_t kWater[9] = {
    waterMod(kWaterArgb[0]), waterMod(kWaterArgb[1]), waterMod(kWaterArgb[2]), waterMod(kWaterArgb[3]),
    waterMod(kWaterArgb[4]), waterMod(kWaterArgb[5]), waterMod(kWaterArgb[6]), waterMod(kWaterArgb[7]),
    waterMod(kWaterArgb[8])};
constexpr int kWaterBand[4] = {0, 2, 4, 8}; /* rows where a channel's add starts: the bands' edges */
/* the fill: texel (0, 0) + the gradient's last entry - 1/2, per channel (ADD_SIGNED) */
inline uint32_t waterFill(uint32_t r, uint32_t g, uint32_t b) {
    auto f = [](uint32_t t, uint32_t c) { const int v = (int)t + (int)c - 128; return (uint32_t)(v > 255 ? 255 : v < 0 ? 0 : v); };
    return f(r, 0xBF) | (f(g, 0xDF) << 8) | (f(b, 0xFF) << 16);
}

/* Heading of the view in 4096ths of a turn from (cos h, sin h) in 4.12: the angle whose table sine matches */
int32_t heading(int32_t c, int32_t s) {
    const int32_t ac = c < 0 ? -c : c, as = s < 0 ? -s : s;
    auto asinIdx = [](int32_t v) { /* largest a in 0..1024 with kSin[a] >> 2 <= v */
        int lo = 0, hi = 1024;
        while (lo < hi) {
            const int mid = (lo + hi + 1) >> 1;
            if ((kSin[mid] >> 2) <= v) lo = mid;
            else hi = mid - 1;
        }
        return lo;
    };
    const int32_t a = as <= ac ? asinIdx(as) : 1024 - asinIdx(ac);
    if (c >= 0) return s >= 0 ? a : (4096 - a) & 4095;
    return s >= 0 ? 2048 - a : 2048 + a;
}

inline uint32_t xy(int x, int y) { return (uint32_t)(x & 0xffff) | ((uint32_t)(y & 0xffff) << 16); }

}  // namespace

void World::setSky(const uint8_t *pack) {
    uint32_t size = 0;
    const auto *info = reinterpret_cast<const SrSkyInfo *>(packSection(pack, SRPK_ID('I', 'N', 'F', 'O'), &size));
    const uint8_t *pix = packSection(pack, SRPK_ID('P', 'I', 'X', 'L'), &size);
    m_sky = info && pix && size >= 65536 + 512;
    if (!m_sky) return;
    m_skyTpage = (uint32_t)((info->x / 64) | ((info->y / 256) << 4) | (1 << 7)) << 16;
    m_skyClut = (uint32_t)((info->clut_x / 16) | (info->clut_y << 6)) << 16;
    uint16_t c;
    __builtin_memcpy(&c, pix + 65536 + 2 * pix[0], 2);
    const uint32_t r = (c & 31) << 3, g = ((c >> 5) & 31) << 3, b = ((c >> 10) & 31) << 3;
    m_skyColour = r | (g << 8) | (b << 16);
    /* the water fill: texel (0, 0) with the gradient's last entry, as the water's rows (kWater) */
    m_fillColour = waterFill(r, g, b);
    /* the horizon tone: the panorama's mean colour (every 4th texel of each row), what a faded far face shows
     * through on the PC (its bottom row alone is the dark coast and sea: the far track went dark, WP8) */
    uint32_t sr = 0, sg = 0, sb = 0;
    for (unsigned i = 0; i < 65536; i += 4) {
        __builtin_memcpy(&c, pix + 65536 + 2 * pix[i], 2);
        sr += c & 31;
        sg += (c >> 5) & 31;
        sb += (c >> 10) & 31;
    }
    m_horizon = ((sr * 8) >> 14) | (((sg * 8) >> 14) << 8) | (((sb * 8) >> 14) << 16);
}

#if SR_GAME
void World::setSkyStats(unsigned x, unsigned y, unsigned clutX, unsigned clutY, uint8_t texel0, const uint16_t *clut,
                        const uint16_t *hist) {
    m_sky = true;
    m_skyTpage = (uint32_t)((x / 64) | ((y / 256) << 4) | (1 << 7)) << 16;
    m_skyClut = (uint32_t)((clutX / 16) | (clutY << 6)) << 16;
    uint16_t c = clut[texel0];
    const uint32_t r = (c & 31) << 3, g = ((c >> 5) & 31) << 3, b = ((c >> 10) & 31) << 3;
    m_skyColour = r | (g << 8) | (b << 16);
    m_fillColour = waterFill(r, g, b);
    /* setSky's mean over every 4th texel, from the histogram of their indices */
    uint32_t sr = 0, sg = 0, sb = 0;
    for (unsigned i = 0; i < 256; i++) {
        c = clut[i];
        sr += (c & 31) * hist[i];
        sg += ((c >> 5) & 31) * hist[i];
        sb += ((c >> 10) & 31) * hist[i];
    }
    m_horizon = ((sr * 8) >> 14) | (((sg * 8) >> 14) << 8) | (((sb * 8) >> 14) << 16);
}
#endif

/* Sky and water reflection, the game's 2D backdrop, into the farthest bucket after the grid (so drawn before it):
 * the sky colour above the strips, the panorama strips (raw-textured quads, 2x the texels), the water's eight
 * rows of mirrored panorama in 32-pixel substrips with the game's ripple and blue gradient (Gouraud-textured), and
 * the flat fill below them. Horizon and scroll from the view matrix: BuildViewMatrix puts (cos h, 0, sin h) in the
 * x row and (cos e, sin e) in the y and z rows' middle, so horizon = 120 + 256 tan e and the panorama heading is
 * h. Returns the primitives. */
uint32_t World::gridOnSp(void *args) {
    struct GridArgs { World *self; const Camera *cam; WorldCtx *w; };
    GridArgs &a = *static_cast<GridArgs *>(args);
    return a.self->drawGrid(*a.cam, *a.w);
}

uint32_t World::backdropOnSp(void *args) {
    struct BackArgs { World *self; const Camera *cam; WorldCtx *w; };
    BackArgs &a = *static_cast<BackArgs *>(args);
    return a.self->drawBackdrop(*a.cam, *a.w);
}

unsigned World::drawBackdrop(const Camera &cam, WorldCtx &w) {
    Ctx &x = w.c;
    const int16_t *m = cam.m;
    if (m[4] <= 0) return 0;
    int32_t horizon = 120 + (256 * m[7]) / m[4];
    if (m_info->course == 5) horizon += 128 / 2; /* g_parallaxExtraX / 2 on Radiant Emerald */
    const int32_t h = heading(m[0], m[2]);
    int32_t scroll = (kPanW - 1) - ((h * kPanW) >> 12) + (kPanW * kPanMult[m_info->course % 6]) / 256;
    while (scroll >= kPanW) scroll -= kPanW;
    while (scroll < 0) scroll += kPanW;
    g_srWorld[kWdHorizon] = (uint32_t)(horizon + 0x8000);
    g_srWorld[kWdScroll] = (uint32_t)scroll;
    if (x.used + 1440 > x.words) { /* P09: + the water's add bands (30 words) */
        g_srWorld[kWdDropped] = g_srWorld[kWdDropped] + 1;
        return 0;
    }
    x.bias = 1 << 28;
    unsigned prims = 0;
    const int startX = -(scroll & 255), band0 = scroll >> 8;
    const int vMinX = 160 - s_halfW, vMaxX = 160 + s_halfW, vW = vMaxX - vMinX;
    const int vMinY = 120 - s_halfH, vMaxY = 120 + s_halfH;

    /* water: drawn after the sky, so linked before it (a bucket draws its last link first) */
    const bool water = m_info->course != 5 && horizon <= vMaxY - 1;
    if (water) {
        /* ripple tables (FUN_0045ca28): five scroll counters, eight octaves of four samples; noise index
         * 1 + 4 row + (sub & 3), row 0 reads zeros. Keep nx/ny on the scratchpad stack (backdropOnSp) for 1-cycle
         * loads; in 2P cache view 0's table in s_nx/s_ny for view 1. */
        static int16_t s_nx[37], s_ny[37];
        static bool s_waterBuilt;
        int16_t nx[37], ny[37];
        const bool isSplit = (s_xHalfShift | s_yHalfShift) != 0;
        if (s_viewIdx == 0 || !s_waterBuilt) {
            uint16_t *sc = m_waterScroll;
#if SR_TEST
            if (g_srWaterStill) sc[0] = sc[1] = sc[2] = sc[3] = sc[4] = 0;
#endif
            /* the game skips the step while paused or in snow (the lake is frozen: its ripple holds still); in 2P
             * advance once a frame (view 0 only) and reuse the identical ripple table in view 1 */
            if (s_viewIdx == 0
#if SR_GAME
                && g_isPaused == 0 && g_weatherType != 2
#endif
            ) {
                sc[0] = (sc[0] + 0x13) & 0xfff;
                sc[1] = (sc[1] - 0x22) & 0xfff;
                sc[2] = (sc[2] + 0x19) & 0xfff;
                sc[3] = (sc[3] - 0x2A) & 0xfff;
                sc[4] = (sc[4] + 0x1B) & 0xfff;
            }
            int32_t sA = sc[0], sB = sc[1], sC = sc[2], sD = sc[3], sE = sc[4];
            nx[0] = ny[0] = nx[1] = ny[1] = nx[2] = ny[2] = nx[3] = ny[3] = nx[4] = ny[4] = 0;
            for (int f = 0; f < 8; f++) {
                const int32_t amp = 128 * (2 + f) / 10;
                for (int sp = 0; sp < 4; sp++) {
                    sA = (sA + 0x190) & 0xfff;
                    sB = (sB - 0x385) & 0xfff;
                    sC = (sC + 0x58D) & 0xfff;
                    const int32_t v1 = kSin[((sA << 2) + (sB << 1) + sC * 3) & 0xfff] / 2048;
                    sD = (sD - 0x4B) & 0xfff;
                    sE = (sE + 0x1EA) & 0xfff;
                    const int32_t v2 = kSin[((sE << 2) + sD) & 0xfff] / 2048;
                    const int idx = (f + 1) * 4 + sp + 1;
                    ny[idx] = (int16_t)((v1 * amp) >> 8); /* x displacement (the game's noiseY) */
                    nx[idx] = (int16_t)((v2 * amp) >> 8); /* y displacement (noiseX) */
                }
            }
            if (__builtin_expect(isSplit, 0)) {
                __builtin_memcpy(s_nx, nx, sizeof(nx));
                __builtin_memcpy(s_ny, ny, sizeof(ny));
                s_waterBuilt = true;
            }
        } else {
            __builtin_memcpy(nx, s_nx, sizeof(nx));
            __builtin_memcpy(ny, s_ny, sizeof(ny));
        }
        /* bottom fill: from the lowest reach of row 7's bottom corners to the view's bottom */
        int fillTop = horizon + 8 * kRowH;
        int mn = nx[29];
        for (int k = 30; k <= 32; k++) mn = nx[k] < mn ? nx[k] : mn;
        fillTop += mn;
        if (fillTop < vMaxY) {
            const int top = fillTop < vMinY ? vMinY : fillTop;
            uint32_t *q = x.prims + x.used;
            q[1] = 0x60000000u | m_fillColour;
            q[2] = xy(vMinX, top);
            q[3] = xy(vW, vMaxY - top);
            link(x, q, 3, 0);
            x.used += 4;
            prims++;
        }
        /* the gradient's part above 1/2, added after the rows (linked before them) and before the fill (linked
         * after it): three Gouraud bands from the horizon to the fill's top, then their draw mode (additive) */
        {
            const int bottom = fillTop < horizon + 8 * kRowH ? fillTop : horizon + 8 * kRowH;
            for (int k = 0; k < 3; k++) {
                const int r0 = kWaterBand[k], r1 = kWaterBand[k + 1];
                int yT = horizon + r0 * kRowH, yB = horizon + r1 * kRowH;
                uint32_t cT = waterAdd(kWaterArgb[r0]), cB = waterAdd(kWaterArgb[r1]);
                if (yB > bottom) yB = bottom; /* the fill takes over there (its colour has the add already) */
                if (yB <= yT || yB <= vMinY || yT >= vMaxY || (cT | cB) == 0) continue;
                uint32_t *q = x.prims + x.used;
                q[1] = 0x3a000000u | cT;
                q[2] = xy(vMinX, yT);
                q[3] = cT;
                q[4] = xy(vMaxX, yT);
                q[5] = cB;
                q[6] = xy(vMinX, yB);
                q[7] = cB;
                q[8] = xy(vMaxX, yB);
                link(x, q, 8, 0);
                x.used += 9;
                prims++;
            }
            uint32_t *q = x.prims + x.used;
            q[1] = 0xe1000420u; /* ABR 1 (B + F), drawing to the display area allowed (the HUD's and flash's bits) */
            link(x, q, 1, 0);
            x.used += 2;
        }
        int nRows = s_viewWaterRows ? (int)s_viewWaterRows : (int)kWaterRowsDefault; /* D61: 6 */
#if SR_TEST || SR_PERF
        if (g_srWaterRows >= 2 && g_srWaterRows <= 8) nRows = (int)g_srWaterRows; /* 0 = the value above, 8 = the game's */
#endif
        for (int j = 0; j < nRows; j++) {
            /* row j of nRows covers the game's rows 8 j / nRows .. 8 (j + 1) / nRows (the same water, sampled at
             * fewer steps when nRows < 8: a P16 look option, docs/ps1/look.md §3) */
            const int row = 8 * j / nRows, rowE = 8 * (j + 1) / nRows;
            const int yT = horizon + row * kRowH, yB = horizon + rowE * kRowH;
            if (yB + 4 < vMinY || yT - 4 >= vMaxY) continue;
            const uint32_t cT = kWater[row], cB = kWater[rowE];
            const int rB = rowE < 8 ? rowE : 7;
            int bx = startX, bandIdx = band0;
            while (bx - kSub / 2 <= vMaxX) {
                const int p = bandIdx >> 1;                       /* panel */
                const int u0 = (bandIdx & 1) && bandIdx != 6 ? 128 : 0;
                /* mirrored rows: the horizon row samples the panel's bottom (v 63), row 7 its top (v 1) */
                const int vT = p * 64 + 64 - 8 * row - (row == 0), vB = p * 64 + 64 - 8 * rowE + (rowE == 8);
                const int subs = bandIdx == 6 ? 4 : 8;
                for (int sub = 0; sub < subs; sub++) {
                    const int iL = 1 + row * 4 + (sub & 3), iR = 1 + row * 4 + ((sub + 1) & 3);
                    const int jL = 1 + rB * 4 + (sub & 3), jR = 1 + rB * 4 + ((sub + 1) & 3);
                    const int xL = bx + sub * kSub, xR = xL + kSub;
                    const int xTL = xL + ny[iL], xTR = xR + ny[iR], xBL = xL + ny[jL], xBR = xR + ny[jR];
                    if (xTL > vMaxX && xBR > vMaxX) continue;
                    if (xTR < vMinX && xBL < vMinX) continue;
                    const int uL = u0 + sub * 16, uR = uL + 15;
                    uint32_t *q = x.prims + x.used;
                    q[1] = 0x3c000000u | cT;
                    q[2] = xy(xTL, yT + nx[iL]);
                    q[3] = (uint32_t)(uL | (vT << 8)) | m_skyClut;
                    q[4] = cT;
                    q[5] = xy(xTR, yT + nx[iR]);
                    q[6] = (uint32_t)(uR | (vT << 8)) | m_skyTpage;
                    q[7] = cB;
                    q[8] = xy(xBL, yB + nx[jL]);
                    q[9] = (uint32_t)(uL | (vB << 8));
                    q[10] = cB;
                    q[11] = xy(xBR, yB + nx[jR]);
                    q[12] = (uint32_t)(uR | (vB << 8));
                    link(x, q, 12, 0);
                    x.used += 13;
                    prims++;
                }
                bx += bandIdx == 6 ? kBand / 2 : kBand;
                bandIdx = bandIdx == 6 ? 0 : bandIdx + 1;
            }
        }
    }

    /* sky strips: from horizon - 128 to the horizon, panorama v 1..63 of the strip's panel */
    const int top = horizon - kSkyH;
    if (top <= vMaxY - 1 && horizon >= vMinY) {
        int bx = startX, bandIdx = band0;
        while (bx <= vMaxX) {
            const int wdt = bandIdx == 6 ? kBand / 2 : kBand;
            if (bx + wdt > vMinX) {
                const int p = bandIdx >> 1;
                const int u0 = (bandIdx & 1) && bandIdx != 6 ? 128 : 0, u1 = u0 + (bandIdx == 6 ? 63 : 127);
                const int v0 = p * 64 + 1, v1 = p * 64 + 63;
                uint32_t *q = x.prims + x.used;
                q[1] = 0x2d808080u; /* raw texture: the game modulates with white */
                q[2] = xy(bx, top);
                q[3] = (uint32_t)(u0 | (v0 << 8)) | m_skyClut;
                q[4] = xy(bx + wdt, top);
                q[5] = (uint32_t)(u1 | (v0 << 8)) | m_skyTpage;
                q[6] = xy(bx, horizon);
                q[7] = (uint32_t)(u0 | (v1 << 8));
                q[8] = xy(bx + wdt, horizon);
                q[9] = (uint32_t)(u1 | (v1 << 8));
                link(x, q, 9, 0);
                x.used += 10;
                prims++;
            }
            bx += wdt;
            bandIdx = bandIdx == 6 ? 0 : bandIdx + 1;
        }
    }
    /* the sky above the strips: texel (0, 0) stretched (the game's pass 1, to the horizon under the strips) */
    if (top > vMinY) {
        const int bottom = horizon < vMaxY ? horizon : vMaxY;
        if (bottom > vMinY) {
            uint32_t *q = x.prims + x.used;
            q[1] = 0x60000000u | m_skyColour;
            q[2] = xy(vMinX, vMinY);
            q[3] = xy(vW, bottom - vMinY);
            link(x, q, 3, 0);
            x.used += 4;
            prims++;
        }
    }
    return prims;
}

void World::objectSphere(unsigned k, int32_t *s) const {
    const unsigned np = m_info->nparts;
    if (k < np) {
        const SrPart &p = m_parts[k];
        s[0] = p.ox, s[1] = p.oy, s[2] = p.oz, s[3] = p.radius;
        return;
    }
    const SrDeco &d = m_decos[k - np];
    if (d.flags & 1) s[0] = d.kx, s[1] = d.ky, s[2] = d.kz;
    else s[0] = d.px, s[1] = d.py, s[2] = d.pz;
    s[3] = d.radius;
}

namespace {
uint32_t isqrt64(uint64_t v) { /* floor(sqrt(v)) */
    uint64_t r = 0, bit = (uint64_t)1 << 62;
    while (bit > v) bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return (uint32_t)r;
}

/* objectVisible for a cell's sphere, rejecting only what holds no visible member (World::buildCells): the screen
 * tests only when the whole sphere is at least one unit in front (members' depths then need no clamp). */
bool cellVisible(const Camera &c, const int32_t *s) {
    const int32_t r = s[3];
    const int32_t dx = s[0] - c.x, dy = s[1] - c.y, dz = s[2] - c.z;
    const int32_t cz = (c.m[6] * dx + c.m[7] * dy + c.m[8] * dz) >> 12;
    if (cz - r > c.far8) return false;
    if (cz < -r) return false;
    if (cz - r < 1) return true;
    const int32_t cx = (c.m[0] * dx + c.m[1] * dy + c.m[2] * dz) >> 12;
    const int32_t wcz = (160 * cz) >> s_xHalfShift;
    if (256 * (cx - r) > wcz - cz || 256 * (cx + r) < -wcz) return false;
    const int32_t cy = (c.m[3] * dx + c.m[4] * dy + c.m[5] * dz) >> 12;
    const int32_t hcz = (120 * cz) >> s_yHalfShift;
    if (-256 * (cy + r) > hcz - cz || 256 * (cy - r) > hcz) return false;
    return true;
}

inline void cullCentre(const SrPart &p, int32_t *c) { c[0] = p.ox, c[1] = p.oy, c[2] = p.oz; }
inline void cullCentre(const SrDeco &d, int32_t *c) {
    if (d.flags & 1) c[0] = d.kx, c[1] = d.ky, c[2] = d.kz;
    else c[0] = d.px, c[1] = d.py, c[2] = d.pz;
}

/* easyObject from the sphere's camera depth */
inline bool easyZ(int32_t cz, int32_t r, int32_t zmax) {
    const int32_t zn = cz - r;
    if (4 * zn < kAffineZ || 4 * (cz + r) > zmax) return false;
    return 512 * r < 240 * zn;
}

/* objectVisible over the set bits [lo, hi) of `bits` (bit k = obj[k - lo]), clearing the bits of the objects that
 * fail it or are hidden: one pass with the camera in registers and the products on the GTE as cullGte. A visible
 * object's bit in `easy` is easyObject's answer for radius x rHalf / 2 (2 for parts, 5 for decorations, as draw()
 * asks it); the cull camera shares the eye and rows with the view, so the depth is the same. */
template <class T>
[[gnu::noinline, gnu::section(".text.unlikely.cullBitsSplit")]] void cullBitsSplit(const Camera &cam, uint32_t *bits,
                                                                                   unsigned lo, unsigned hi,
                                                                                   const T *obj, uint32_t *easy,
                                                                                   int32_t zmax, int32_t rHalf) {
    if (lo >= hi) return;
    const int32_t ex = cam.x, ey = cam.y, ez = cam.z, far = cam.far8;
    const unsigned xs = s_xHalfShift, ys = s_yHalfShift;
    const bool gte = s_gteCull;
    for (unsigned w = lo >> 5; w <= (hi - 1) >> 5; w++) {
        const unsigned base = w << 5;
        uint32_t m = bits[w];
        if (base < lo) m &= ~0u << (lo - base);
        if (hi - base < 32) m &= (1u << (hi - base)) - 1;
        const uint32_t m0_ = (base < lo ? ~0u << (lo - base) : ~0u) & (hi - base < 32 ? (1u << (hi - base)) - 1 : ~0u);
        uint32_t keep = bits[w] & ~m, ez_ = 0;
        while (m) {
            const unsigned k = ctz32(m);
            m &= m - 1;
            const T &o = obj[base + k - lo];
            const int32_t r = o.radius;
            if (r == 0xffff) continue;
            int32_t c[3];
            cullCentre(o, c);
            const int32_t dx = c[0] - ex, dy = c[1] - ey, dz = c[2] - ez;
            bool vis;
            int32_t z0;
            if (!gte || (uint32_t)(dx + 0x8000) > 0xffff || (uint32_t)(dy + 0x8000) > 0xffff ||
                (uint32_t)(dz + 0x8000) > 0xffff) {
                vis = objectVisible(cam, c[0], c[1], c[2], r);
                z0 = (cam.m[6] * dx + cam.m[7] * dy + cam.m[8] * dz) >> 12;
            } else {
                psyqo::GTE::write<Register::VXY0, Unsafe>((uint32_t)(dx & 0xffff) | ((uint32_t)dy << 16));
                psyqo::GTE::write<Register::VZ0, psyqo::GTE::Safe>((uint32_t)dz);
                psyqo::GTE::Kernels::mvmva<psyqo::GTE::Kernels::MX::RT, psyqo::GTE::Kernels::MV::V0,
                                           psyqo::GTE::Kernels::TV::Zero, psyqo::GTE::Kernels::SF::Unshifted>();
                int32_t cz = (int32_t)psyqo::GTE::readRaw<Register::MAC3, psyqo::GTE::Safe>() >> 14;
                z0 = cz;
                vis = false;
                if (cz - r <= far && cz >= -r) {
                    if (cz < 1) cz = 1;
                    const int32_t cx = (int32_t)psyqo::GTE::readRaw<Register::MAC1, psyqo::GTE::Safe>() >> 14;
                    const int32_t wcz = (160 * cz) >> xs;
                    if (!(256 * (cx - r) > wcz - cz || 256 * (cx + r) < -wcz)) {
                        const int32_t cy = (int32_t)(0u - psyqo::GTE::readRaw<Register::MAC2, psyqo::GTE::Safe>()) >> 14;
                        const int32_t hcz = (120 * cz) >> ys;
                        vis = !(-256 * (cy + r) > hcz - cz || 256 * (cy - r) > hcz);
                    }
                }
#if SR_TEST
                if (SR_XCHECK && vis != objectVisible(cam, c[0], c[1], c[2], r)) sr::stop("world: GTE object test differs from the C one");
#endif
            }
            if (vis) {
                keep |= 1u << k;
                if (easyZ(z0, r * rHalf / 2, zmax)) ez_ |= 1u << k;
            }
        }
        bits[w] = keep;
        easy[w] = (easy[w] & ~m0_) | ez_;
    }
}
template <class T>
void cullBits(const Camera &cam, uint32_t *bits, unsigned lo, unsigned hi, const T *obj, uint32_t *easy,
              int32_t zmax, int32_t rHalf) {
    if (__builtin_expect((s_xHalfShift | s_yHalfShift) != 0, 0)) {
        cullBitsSplit(cam, bits, lo, hi, obj, easy, zmax, rHalf);
        return;
    }
    if (lo >= hi) return;
    const int32_t ex = cam.x, ey = cam.y, ez = cam.z, far = cam.far8;
    const bool gte = s_gteCull;
    for (unsigned w = lo >> 5; w <= (hi - 1) >> 5; w++) {
        const unsigned base = w << 5;
        uint32_t m = bits[w];
        if (base < lo) m &= ~0u << (lo - base);
        if (hi - base < 32) m &= (1u << (hi - base)) - 1;
        const uint32_t m0_ = (base < lo ? ~0u << (lo - base) : ~0u) & (hi - base < 32 ? (1u << (hi - base)) - 1 : ~0u);
        uint32_t keep = bits[w] & ~m, ez_ = 0;
        while (m) {
            const unsigned k = ctz32(m);
            m &= m - 1;
            const T &o = obj[base + k - lo];
            const int32_t r = o.radius;
            if (r == 0xffff) continue;
            int32_t c[3];
            cullCentre(o, c);
            const int32_t dx = c[0] - ex, dy = c[1] - ey, dz = c[2] - ez;
            bool vis;
            int32_t z0;
            if (!gte || (uint32_t)(dx + 0x8000) > 0xffff || (uint32_t)(dy + 0x8000) > 0xffff ||
                (uint32_t)(dz + 0x8000) > 0xffff) {
                vis = objectVisible(cam, c[0], c[1], c[2], r);
                z0 = (cam.m[6] * dx + cam.m[7] * dy + cam.m[8] * dz) >> 12;
            } else {
                psyqo::GTE::write<Register::VXY0, Unsafe>((uint32_t)(dx & 0xffff) | ((uint32_t)dy << 16));
                psyqo::GTE::write<Register::VZ0, psyqo::GTE::Safe>((uint32_t)dz);
                psyqo::GTE::Kernels::mvmva<psyqo::GTE::Kernels::MX::RT, psyqo::GTE::Kernels::MV::V0,
                                           psyqo::GTE::Kernels::TV::Zero, psyqo::GTE::Kernels::SF::Unshifted>();
                int32_t cz = (int32_t)psyqo::GTE::readRaw<Register::MAC3, psyqo::GTE::Safe>() >> 14;
                z0 = cz;
                vis = false;
                if (cz - r <= far && cz >= -r) {
                    if (cz < 1) cz = 1;
                    const int32_t cx = (int32_t)psyqo::GTE::readRaw<Register::MAC1, psyqo::GTE::Safe>() >> 14;
                    if (!(256 * (cx - r) > (kScreenW / 2 - 1) * cz || 256 * (cx + r) < -(kScreenW / 2) * cz)) {
                        const int32_t cy = (int32_t)(0u - psyqo::GTE::readRaw<Register::MAC2, psyqo::GTE::Safe>()) >> 14;
                        vis = !(-256 * (cy + r) > (kScreenH / 2 - 1) * cz || 256 * (cy - r) > (kScreenH / 2) * cz);
                    }
                }
#if SR_TEST
                if (SR_XCHECK && vis != objectVisible(cam, c[0], c[1], c[2], r)) sr::stop("world: GTE object test differs from the C one");
#endif
            }
            if (vis) {
                keep |= 1u << k;
                if (easyZ(z0, r * rHalf / 2, zmax)) ez_ |= 1u << k;
            }
        }
        bits[w] = keep;
        easy[w] = (easy[w] & ~m0_) | ez_;
    }
}
}  // namespace

/* The object tree's spheres (D63; P05b had an 8 x 8 grid): centre = the middle of the members' centres' box, radius =
 * the largest over the members of 301 / 256 x the member's offset from that centre + its radius + 4. objectVisible's
 * screen tests are linear forms 256 cx -+ 159 cz (and 256 cy -+ 119 / 120 cz) against 256 r, whose gradient is at
 * most 301 long, so a member's form differs from the node's by at most 301 x its offset, which the radius covers; the
 * far and behind tests by its offset alone; the floors of the >> 12 by under 2 x (256 + 160), covered by the 4.
 *
 * The tree: the objects in m_cellIdx, each node the half of its parent's range split at the middle rank along the
 * longer of x and z (a kd-tree with ranges re-derived by halving, so only the spheres are stored; node i has children
 * 2i + 1 and 2i + 2). The grid it replaces put 949 of Regal Ruin's 992 objects in 4 of its 64 cells. */
void World::buildCells() {
    m_cellsOn = false;
    const unsigned np = m_info->nparts, nd = m_decos ? m_info->ndecs : 0, n = np + nd;
    m_nrot = 0;
    for (unsigned k = 0; k < nd; k++)
        if ((m_decos[k].flags & 1) && m_decos[k].radius != 0xffff) {
            if (m_nrot == kMaxRot) sr::stop("world: more rotating decorations than kMaxRot");
            m_rot[m_nrot++] = (uint16_t)k;
        }
    m_objects = 0;
    int32_t s[4];
    for (unsigned k = 0; k < n; k++) {
        objectSphere(k, s);
        if (s[3] == 0xffff) continue;
        m_cellIdx[m_objects++] = (uint16_t)k;
    }
    if (m_objects == 0) return;
    const unsigned m = m_objects;
    unsigned depth = 0;
    while (depth < kTreeDepth && (m >> depth) > kTreeLeaf) depth++;
    m_treeDepth = depth;
    int32_t *key = static_cast<int32_t *>(psyqo_malloc(n * 4));
    if (!key) return; /* no tree: every object is a candidate (draw's other branch) */
    uint16_t *const ord = m_cellIdx;
    auto sortBy = [&](unsigned a, unsigned b, unsigned axis) { /* Shell sort of ord[a..b) by the axis, ties by index */
        for (unsigned i = a; i < b; i++) {
            objectSphere(ord[i], s);
            key[ord[i]] = s[axis];
        }
        static const unsigned gaps[] = {364, 121, 40, 13, 4, 1};
        for (unsigned g : gaps)
            for (unsigned i = a + g; i < b; i++) {
                const uint16_t t = ord[i];
                unsigned j = i;
                while (j >= a + g && (key[ord[j - g]] > key[t] || (key[ord[j - g]] == key[t] && ord[j - g] > t))) {
                    ord[j] = ord[j - g];
                    j -= g;
                }
                ord[j] = t;
            }
    };
    /* nodes level by level: a node's range is [a, b), its children's [a, (a + b) / 2) and [(a + b) / 2, b) */
    const unsigned nodes = (2u << depth) - 1;
    struct Range { uint16_t a, b; };
    Range *rg = static_cast<Range *>(psyqo_malloc(nodes * sizeof(Range)));
    if (!rg) {
        psyqo_free(key);
        return;
    }
    rg[0] = {0, (uint16_t)m};
    for (unsigned i = 0; i < nodes; i++) {
        const unsigned a = rg[i].a, b = rg[i].b;
        int32_t lo[3] = {0x7fffffff, 0x7fffffff, 0x7fffffff}, hi[3] = {-0x7fffffff, -0x7fffffff, -0x7fffffff};
        int32_t rmax = 0;
        for (unsigned k = a; k < b; k++) {
            objectSphere(ord[k], s);
            for (unsigned ax = 0; ax < 3; ax++) {
                if (s[ax] < lo[ax]) lo[ax] = s[ax];
                if (s[ax] > hi[ax]) hi[ax] = s[ax];
            }
            if (s[3] > rmax) rmax = s[3];
        }
        int32_t *sp = m_cellSphere[i];
        if (a == b) {
            sp[0] = sp[1] = sp[2] = 0, sp[3] = -1; /* empty: never visits */
        } else {
            uint64_t q = 0;
            for (unsigned ax = 0; ax < 3; ax++) {
                sp[ax] = lo[ax] + (hi[ax] - lo[ax]) / 2;
                const uint64_t h = (uint64_t)(hi[ax] - lo[ax]) / 2 + 1;
                q += h * h;
            }
            int32_t r = (int32_t)((301 * (uint64_t)isqrt64(q) + 511) / 256) + rmax + 4; /* the box bound (P05b's) */
            int32_t rt = 0;                                                            /* the per-member bound */
            for (unsigned k = a; k < b; k++) {
                objectSphere(ord[k], s);
                uint64_t qq = 0;
                for (unsigned ax = 0; ax < 3; ax++) {
                    const int64_t o = (int64_t)s[ax] - sp[ax];
                    const uint64_t h = (uint64_t)(o < 0 ? -o : o) + 1;
                    qq += h * h;
                }
                const int32_t rr = (int32_t)((301 * ((uint64_t)isqrt64(qq) + 1) + 511) / 256) + s[3] + 4;
                if (rr > rt) rt = rr;
            }
            sp[3] = rt < r ? rt : r;
        }
        if (2 * i + 2 < nodes) { /* split this range for the children, along the longer horizontal axis */
            const unsigned mid = (a + b) / 2;
            if (b - a > 1) sortBy(a, b, hi[0] - lo[0] >= hi[2] - lo[2] ? 0 : 2);
            rg[2 * i + 1] = {(uint16_t)a, (uint16_t)mid};
            rg[2 * i + 2] = {(uint16_t)mid, (uint16_t)b};
        }
    }
    psyqo_free(rg);
    psyqo_free(key);
    m_cellsOn = true;
}

/* The pieces of a large static decoration (DCLU): pivot + local, no rotation. A piece whose sphere is past the fog
 * end or off the screen draws nothing (exact: every vertex is inside it), so its vertices are not transformed. The
 * faces keep indices relative to the decoration: the vertex arrays are offset by the piece's first vertex. */
void World::drawPieces(const Camera &cull, const Camera &cam, WorldCtx &w, const SrDeco &d) {
    Ctx &x = w.c;
    const SrVertex *const dv = m_dv + d.vfirst;
    const SrDecoFace *const df = m_df + d.ffirst;
    x.verts = dv;
    const SrDecoCluster *cl = m_dcl + d.cfirst;
    for (const SrDecoCluster *e = cl + d.ccount; cl < e; cl++) {
        const int32_t cx = d.kx + cl->cx, cy = d.ky + cl->cy, cz = d.kz + cl->cz;
        if (!cullVisible(cull, cx, cy, cz, cl->radius)) continue;
        transform(dv + cl->vfirst, cl->vcount);
#if SR_GAME
        if (s_emOn) emeraldColours(dv + cl->vfirst, cl->vcount, s_z, d.kx, d.ky, d.kz); /* P12 WP4 */
#endif
        s_xy -= cl->vfirst;
        s_z -= cl->vfirst;
        if (easyObject(cam, x, cx, cy, cz, cl->radius) && !SR_ALLCLIP) {
            SR_FACEIN(3, cl->nfaces);
            SR_LOOP(3, easyDeco(x, df + cl->ffirst, cl->nfaces, m_tref));
        } else {
            SR_FACEIN(1, cl->nfaces);
            SR_LOOP(1, decoFaces(x, df + cl->ffirst, cl->nfaces, m_tref));
        }
    }
}

/* A far whole decoration as its impostor (P05d, plan D22): true when the decoration is done (drawn as one quad, or
 * wholly past the fog end, or off the screen), false when its mesh must be drawn. Past max(its size limit zx, the
 * frame's switch depth `impZ`) it switches to the picture; once switched it keeps it until `hyst` nearer. The quad:
 * the cull centre projected as the faces are (x = 160 + 256 cx / cz, y = 120 - 256 cy / cz), the view of the eye's
 * yaw sector (8 around the decoration, the converter's rule in impostor.py `sector`), a texel D / cz pixels; one
 * flat 2Ch packet in the neutral colour (the picture holds the vertex colours), faded as the faces are, at the
 * centre's depth. */
bool World::drawImpostor(const Camera &cam, WorldCtx &w, const SrDeco &d, unsigned i, int32_t impZ, int32_t hyst) {
    Ctx &x = w.c;
    const SrImpostor &im = m_impo[m_impx[i]];
    const int16_t *m = cam.m;
    const int32_t dx = d.px - cam.x, dy = d.py - cam.y, dz = d.pz - cam.z;
    const int32_t cz = (m[6] * dx + m[7] * dy + m[8] * dz) >> 12;
    const int32_t zs = (int32_t)im.zx > impZ ? (int32_t)im.zx : impZ;
    const uint32_t bit = 1u << (i & 31);
    uint32_t *const impOn = m_impOn[s_viewIdx];
    const bool was = impOn[i >> 5] & bit;
    if (cz < (was ? zs - hyst : zs)) {
        impOn[i >> 5] &= ~bit;
        return false;
    }
    impOn[i >> 5] |= bit;
    if (4 * cz > x.fog1) { /* past the fog end: every face of it would be skipped */
        x.far++;
        return true;
    }
    const int32_t cx = (m[0] * dx + m[2] * dz) >> 12;
    const int32_t cy = (m[3] * dx + m[4] * dy + m[5] * dz) >> 12;
    /* the eye's sector: the nearest of 8 directions, boundaries at tan 22.5 degrees (106 / 256) */
    const int32_t ex = -dx, ez = -dz;
    const int32_t ax = ex < 0 ? -ex : ex, az = ez < 0 ? -ez : ez;
    unsigned k;
    if (256 * ax <= 106 * az) k = ez > 0 ? 0 : 4;
    else if (256 * az <= 106 * ax) k = ex > 0 ? 2 : 6;
    else if (ex > 0) k = ez > 0 ? 1 : 3;
    else k = ez > 0 ? 7 : 5;
    const SrImpView &v = m_impv[im.vfirst + (k & (im.nviews - 1u))];
    const int32_t sx = 160 + 256 * cx / cz, sy = 120 - 256 * cy / cz;
    const int32_t s = ((int32_t)im.depth << 12) / cz; /* pixels a texel, 4.12 */
    const int32_t x0 = sx + ((v.ox * s) >> 12), y0 = sy + ((v.oy * s) >> 12);
    int32_t x1 = sx + (((v.ox + v.w) * s) >> 12), y1 = sy + (((v.oy + v.h) * s) >> 12);
    if (x1 <= x0) x1 = x0 + 1;
    if (y1 <= y0) y1 = y0 + 1;
    if (x1 <= 160 - s_halfW || x0 >= 160 + s_halfW || y1 <= 120 - s_halfH || y0 >= 120 + s_halfH) return true;
    if (x.used + 10 > x.words) return true;
    uint32_t c = 0x808080;
    if (4 * cz > x.fadeZ) {
        c = fadeGte(c, 4 * cz, x.fog0, x.fogK);
        x.fogged++;
    }
    const uint32_t u0 = v.u, u1 = v.u + v.w - 1, v0 = (uint32_t)v.v << 8, v1 = (uint32_t)(v.v + v.h - 1) << 8;
    uint32_t *q = x.prims + x.used;
    q[1] = 0x2c000000u | c;
    q[2] = xy(x0, y0);
    q[3] = u0 | v0 | ((uint32_t)im.clut << 16);
    q[4] = xy(x1, y0);
    q[5] = u1 | v0 | ((uint32_t)m_impi->tpage << 16);
    q[6] = xy(x0, y1);
    q[7] = u0 | v1;
    q[8] = xy(x1, y1);
    q[9] = u1 | v1;
    link(x, q, 9, 16 * cz); /* the sum of four corners' SZ, as the faces' buckets */
    x.used += 10;
    x.faces++;
    x.flat++;
    x.impostors++;
    return true;
}

unsigned World::draw(const Camera &cam, psyqo::Fragments::ChainEntry *ot, unsigned buckets, uint32_t *prims,
                     unsigned words, const ViewCfg *vc) {
    s_halfW = vc ? vc->halfW : kScreenW / 2;
    s_halfH = vc ? vc->halfH : kScreenH / 2;
    s_xHalfShift = (s_halfW == kScreenW / 4) ? 1u : 0u;
    s_yHalfShift = (s_halfH == kScreenH / 4) ? 1u : 0u;
    s_viewIdx = vc ? (vc->viewIdx & 1u) : 0u;
    s_viewLodPct = vc ? vc->lodPct : 0u;
    s_viewWaterRows = vc ? vc->waterRows : 0u;
    s_viewSkySimple = vc ? vc->skySimple : 0u;
    /* GTE: rotation (rows x, -y, z of the view matrix, times 4), projection */
    const int16_t *m = cam.m;
    const int32_t view[9] = {4 * m[0], 0, 4 * m[2], -4 * m[3], -4 * m[4], -4 * m[5], 4 * m[6], 4 * m[7], 4 * m[8]};
    setRotation(view);
    s_gteCull = m[1] == 0;
    psyqo::GTE::write<Register::OFX, Unsafe>(psyqo::FixedPoint<16>(160.0).raw());
    psyqo::GTE::write<Register::OFY, Unsafe>(psyqo::FixedPoint<16>(120.0).raw());
    psyqo::GTE::write<Register::H, Unsafe>(256);

    /* the frame's context on the scratchpad too: the face code reads it for every face (WP9) */
    __builtin_memset(&s_wctx, 0, sizeof(s_wctx));
#if SR_PERF
    for (unsigned k = 0; k < 4; k++) g_srFaceIn[k] = g_srLoopLines[k] = 0;
    g_srOutLines = 0;
    for (unsigned k = 0; k < 8; k++) g_srCyc[k] = 0;
    static bool cyc = false;
    if (!cyc) {
        *reinterpret_cast<volatile uint16_t *>(0xbf801124u) = 0; /* root counter 2: system clock, free running */
        cyc = true;
    }
#endif
    WorldCtx &w = s_wctx;
    Ctx &x = w.c;
    x.far4 = cam.far8 * 4;
    x.ot = ot;
    x.otLast = buckets - 2; /* P09: the last bucket is the backdrop's alone (render/weather.hh, the lightning's mask) */
    x.prims = prims;
    x.words = words;
    x.rot = view;
    x.fade = kFadeDefault;
#if SR_TEST || SR_PERF
    if (g_srWorldFade >= 1 && g_srWorldFade <= 3) x.fade = g_srWorldFade;
#endif
    x.fog0 = x.far4 / 10 * 7;
    {
        /* every vertex of an easy object is at most easyZ deep: four of them plus kRoadBias, >> kOtShift, stay
         * below otLast with 512 to spare for the GTE's rounding */
        const int32_t cap = ((int32_t)x.otLast << kOtShift) / 4 - kRoadBias / 4 - 512;
        x.easyZ = x.fog0 < cap ? x.fog0 : cap;
    }
#if SR_TEST
    s_testOtLast = (int32_t)x.otLast;
#endif
    x.fog1 = x.far4 / 10 * 9;
    x.fogK = (256 << 12) / (x.fog1 - x.fog0 > 0 ? x.fog1 - x.fog0 : 1);
    x.fadeZ = x.fade >= 2 ? x.fog0 : 0x7fffffff;
    x.outZ = x.fade >= 3 ? x.fog0 : 0x7fffffff;
    {
        unsigned flatPct = vc && vc->flatPct ? vc->flatPct : kFlatPct; /* D61: 70 */
#if SR_TEST || SR_PERF
        if (g_srFlatPct) flatPct = g_srFlatPct; /* 0 = the value above, 100 = off */
#endif
        x.flatZ = flatPct >= 100 ? 0x7fffffff : x.far4 / 100 * (int32_t)flatPct;
    }
    x.bandZ = (x.fog0 + x.fog1) / 2;
    x.hr = m_horizon & 0xff;
    x.hg = (m_horizon >> 8) & 0xff;
    x.hb = (m_horizon >> 16) & 0xff;
    psyqo::GTE::write<Register::RFC, Unsafe>(x.hr << 4);
    psyqo::GTE::write<Register::GFC, Unsafe>(x.hg << 4);
    psyqo::GTE::write<Register::BFC, Unsafe>(x.hb << 4);
    x.bandTop = 0x7fff;
    x.bandBottom = -0x7fff;
    unsigned objects = 0, drawn = 0, dropped = 0, rotated = 0;
    /* Objects are tested against the fog end, not the far distance: every face whose vertices are all past 0.9 of
     * the far distance is skipped by the game (fully transparent), so an object wholly past it draws nothing. */
    Camera cull = cam;
    cull.far8 = x.fog1 / 4 + 1;
#if SR_PERF
    uint32_t lap[4] = {};
    uint16_t start = lines();
    uint16_t mark = start;
#endif

#if SR_TEST && SR_GAME
    uint16_t smark = lines();
#endif
    /* track parts and the ground grid: world-position vertices under one translation */
    translate(cam, 0, 0, 0, x.tr);
#if SR_PERF
    const uint16_t g0 = lines();
    const uint16_t slow0 = x.slowLines;
#endif
    const unsigned slowBefore = x.near + x.big + x.split, cellsBefore = x.cells;
    /* P16 phase 1: the grid on the scratchpad stack below s_xySp (its corners are all in s_xySp, s_zGrid) */
    struct GridArgs { World *self; const Camera *cam; WorldCtx *w; } gridArgs{this, &cam, &w};
    sr_spGuardSet();
#if WORLD_ASM
    const unsigned gridBlocks = m_grid ? sr_spCallLow(gridOnSp, &gridArgs) : 0;
#else
    const unsigned gridBlocks = m_grid ? drawGrid(cam, w) : 0; /* the C reference calls the clip path itself */
    (void)gridArgs;
#endif
    sr_spGuardCheck("grid");
    x.otLast = buckets - 1;
    /* P16 phase 1: the backdrop's stack on the scratchpad (render/spcall.h): it uses no vertex array, only s_wctx */
    struct BackArgs { World *self; const Camera *cam; WorldCtx *w; } backArgs{this, &cam, &w};
    sr_spGuardSet();
#ifndef SR_SP_BACKDROP
#define SR_SP_BACKDROP 1
#endif
    const unsigned backPrims = !m_sky ? 0 : SR_SP_BACKDROP ? sr_spCall(backdropOnSp, &backArgs) : drawBackdrop(cam, w);
    sr_spGuardCheck("backdrop");
    x.otLast = buckets - 2;
    const unsigned gridSlow = x.near + x.big + x.split - slowBefore, gridCells = x.cells - cellsBefore;
#if SR_PERF
    g_srWorldLines[5] = (uint16_t)(lines() - g0);
    x.slowLines = slow0;
    mark = lines();
    start += g_srWorldLines[5]; /* [4] stays the rest of draw(); the grid is [5] */
#endif
    SR_STAGE(0);
    x.bias = kRoadBias;
    x.affineZ = kAffineZ;
    const unsigned nparts = m_info->nparts;
    const unsigned nall = nparts + (m_decos ? m_info->ndecs : 0);
    /* the objects of the cells that pass (buildCells), in index order */
    uint32_t cand[kMaxCellObjects / 32];
#if SR_TEST && SR_GAME
    g_srStage[7] = 0;
#endif
    if (m_cellsOn) {
        for (unsigned k = 0; k < (nall + 31) / 32; k++) cand[k] = 0;
        /* the object tree (buildCells), depth first: a node that fails the test holds no object that passes */
        struct Visit { uint16_t node, a, b; };
        Visit stack[kTreeDepth + 2];
        unsigned sp = 0;
        const unsigned firstLeaf = (1u << m_treeDepth) - 1;
        stack[sp++] = {0, 0, (uint16_t)m_objects};
        while (sp) {
            const Visit v = stack[--sp];
            const unsigned a = v.a, b = v.b;
            if (a == b) continue;
            const bool cv_ = cellVisible(cull, m_cellSphere[v.node]);
#if SR_TEST && SR_GAME
            if (cv_) g_srStage[7] = g_srStage[7] + 1;
#endif
            if (!cv_) {
#if SR_TEST
                for (unsigned k = a; SR_XCHECK && k < b; k++) { /* the bound must hold: no member of a rejected node passes */
                    int32_t s[4];
                    objectSphere(m_cellIdx[k], s);
                    if (objectVisible(cull, s[0], s[1], s[2], s[3])) sr::stop("world: cell cull rejected a visible object");
                }
#endif
                continue;
            }
            if (v.node >= firstLeaf) {
                for (unsigned k = a; k < b; k++) {
                    const unsigned o = m_cellIdx[k];
                    cand[o >> 5] |= 1u << (o & 31);
                }
                continue;
            }
            const unsigned mid = (a + b) / 2;
            stack[sp++] = {(uint16_t)(2 * v.node + 2), (uint16_t)mid, (uint16_t)b};
            stack[sp++] = {(uint16_t)(2 * v.node + 1), (uint16_t)a, (uint16_t)mid};
        }
    }
    else {
        for (unsigned k = 0; k < (nall + 31) / 32; k++) cand[k] = ~0u;
    }
    SR_STAGE(1);
#if SR_TEST && SR_GAME
    {
        unsigned nc = 0;
        for (unsigned k = 0; k < (nall + 31) / 32; k++) nc += __builtin_popcount(cand[k]);
        g_srStage[5] = nc;
    }
#endif
    uint32_t easy[kMaxCellObjects / 32] = {};
    cullBits(cull, cand, 0, nparts, m_parts, easy, x.easyZ, 2);
    if (m_decos) cullBits(cull, cand, nparts, nall, m_decos, easy, x.easyZ, 5);
#if SR_GAME
    /* P12 WP2: a rotating decoration the game has moved (its live pivot, obj[8..10], is not the pack's): visible and
     * lean as tested at the live pivot. The cells and cullBits saw the pack's (Reactive Factory's emeralds travel
     * the course: culled at the pack's pivot, one drawn by the lean loops from beside the eye took bucket 0). */
    if (g_objectStructArray && m_decos) {
        for (unsigned j = 0; j < m_nrot; j++) {
            const unsigned i = m_rot[j], o = nparts + i;
            const SrDeco &d = m_decos[i];
            const int *go = (const int *)g_objectStructArray + o * 17;
            const int32_t kx = go[8], ky = go[9], kz = go[10];
            if (kx == d.kx && ky == d.ky && kz == d.kz) continue;
            const uint32_t bit = 1u << (o & 31);
            cand[o >> 5] &= ~bit;
            easy[o >> 5] &= ~bit;
            if (!objectVisible(cull, kx, ky, kz, d.radius)) continue;
            cand[o >> 5] |= bit;
            if (easyObject(cam, x, kx, ky, kz, d.radius * 5 / 2)) easy[o >> 5] |= bit;
        }
    }
#endif
    SR_STAGE(2);
#if SR_TEST && SR_GAME
    {
        unsigned nv = 0;
        for (unsigned k = 0; k < (nall + 31) / 32; k++) nv += __builtin_popcount(cand[k]);
        g_srStage[6] = nv;
    }
#endif
    /* the next visible object from i */
    auto next = [&](unsigned i, unsigned end) -> unsigned {
        while (i < end) {
            const uint32_t bits = cand[i >> 5] >> (i & 31);
            if (bits) {
                i += ctz32(bits);
                return i < end ? i : end;
            }
            i = (i | 31) + 1;
        }
        return end;
    };
    objects = m_objects;
#if SR_GAME
    if (s_emOn) s_emOff[0] = g_emeraldSineOffX, s_emOff[1] = g_emeraldSineOffY, s_emOff[2] = g_emeraldSineOffZ;
#endif
    for (unsigned i = next(0, nparts); i < nparts; i = next(i + 1, nparts)) {
        const SrPart &p = m_parts[i];
        if (x.used + p.fcount * 13u > words) {
            dropped++;
            continue;
        }
        drawn++;
        x.verts = m_pv + p.vfirst;
        SR_LAP(0);
        transform(x.verts, p.vcount);
#if SR_GAME
        if (s_emOn) emeraldColours(x.verts, p.vcount, s_z); /* P12 WP4 */
#endif
        SR_LAP(1);
        const SrStripFace *sf = m_pf + p.ffirst;
        if ((easy[i >> 5] >> (i & 31) & 1) && !SR_ALLCLIP) {
            SR_FACEIN(2, p.fcount);
            SR_LOOP(2, easyStrip(x, sf, p.fcount, m_tref));
        } else {
            SR_FACEIN(0, p.fcount);
            SR_LOOP(0, stripFaces(x, sf, p.fcount, m_tref));
        }
        SR_LAP(2);
    }

    SR_STAGE(3);
    x.bias = 0;
    const unsigned ndecs = m_info->ndecs;
    /* impostors (P05d): past impPct of the far distance; never with the band variant (its faded faces take the
     * general path) */
    unsigned impPct = vc && vc->impPct ? vc->impPct : kImpPct;
#if SR_TEST || SR_PERF
    if (g_srImpPct) impPct = g_srImpPct;
#endif
    const bool imp = m_impx && impPct < 100 && x.fade < 3;
    const int32_t impZ = cam.far8 * (int32_t)impPct / 100, impHyst = cam.far8 * (int32_t)kImpHystPct / 100;
    for (unsigned i = m_decos ? next(nparts, nall) - nparts : 0; i < ndecs && m_decos;
         i = next(nparts + i + 1, nall) - nparts) {
        const SrDeco &d = m_decos[i];
        if (d.radius == 0xffff) continue;
        if (d.flags & 2) continue; /* P12 WP3: a gradient face, drawn from GRDF by the objects (game/objects.c) */
        /* the game culls a static decoration at its position (obj[0..2]), a rotating one at its pivot (obj[8..10]) */
        const bool rotating = d.flags & 1;
        int32_t kx = d.kx, ky = d.ky, kz = d.kz;
        int16_t rx = d.rx, ry = d.ry, rz = d.rz;
#if SR_GAME
        /* the game's live object (parts first, then decorations; the pack's axes are the game's): hidden at +0x2C = -1
         * (a token or item taken, a part switched off), a rotating one at its animated angles (+0x18..+0x1C) and
         * pivot (obj[8..10]) (camera_per_track.c AnimateTrackObjects_*) */
        if (g_objectStructArray) {
            const int *go = (const int *)g_objectStructArray + (nparts + i) * 17;
            if (*(const short *)((const char *)go + 0x2C) == -1) continue;
            if (rotating) {
                rx = *(const short *)((const char *)go + 0x18), ry = *(const short *)((const char *)go + 0x1A);
                rz = *(const short *)((const char *)go + 0x1C);
                kx = go[8], ky = go[9], kz = go[10];
            }
        }
#endif
        const unsigned nf = d.ntris + d.nquads;
        if (x.used + nf * 13u > words || (d.vcount > kMaxVerts && !d.ccount)) {
            dropped++;
            continue;
        }
        if (imp && m_impx[i] != 0xff) {
            SR_LAP(0);
            const bool done = drawImpostor(cam, w, d, i, impZ, impHyst);
            SR_LAP(2);
            if (done) {
                drawn++;
                continue;
            }
        }
        drawn++;
        translate(cam, kx, ky, kz, x.tr); /* vertices are relative to the pivot */
        if (d.ccount && m_dcl) { /* a large static decoration: each piece culled, transformed and drawn on its own */
            SR_LAP(0);
            drawPieces(cull, cam, w, d);
            SR_LAP(2);
            continue;
        }
        int32_t r[9];
        if (rotating) {
            composeEuler(r, view, rx, ry, rz);
            setRotation(r);
            x.rot = r;
            rotated++;
        }
        x.verts = m_dv + d.vfirst;
        SR_LAP(0);
        transform(x.verts, d.vcount);
#if SR_GAME
        if (s_emOn) emeraldColours(x.verts, d.vcount, s_z, d.kx, d.ky, d.kz); /* P12 WP4 */
#endif
        SR_LAP(1);
        const SrDecoFace *df = m_df + d.ffirst;
        /* the lean test with 2.5 x the radius: a few decorations reach past theirs (2.26 x on course 3) */
        if ((easy[(nparts + i) >> 5] >> ((nparts + i) & 31) & 1) && !SR_ALLCLIP) { /* easyObject, cullBits */
            SR_FACEIN(3, nf);
            SR_LOOP(3, easyDeco(x, df, nf, m_tref));
        } else {
            SR_FACEIN(1, nf);
            SR_LOOP(1, decoFaces(x, df, nf, m_tref));
        }
        if (rotating) {
            setRotation(view);
            x.rot = view;
        }
        SR_LAP(2);
    }

    /* the semi-transparent band (fade 3): one rectangle in the horizon tone, (B + F) / 2, over the rows of the faces
     * deeper than bandZ, linked at that depth so everything nearer draws over it. Its blend mode is the last
     * texpage's (every texture reference here has ABR 0). */
    unsigned bandRows = 0;
    if (x.fade >= 3 && x.bandTop <= x.bandBottom && x.used + 4 <= words) {
        const int vMinX = 160 - s_halfW, vW = 2 * s_halfW;
        const int vMinY = 120 - s_halfH, vMaxY = 120 + s_halfH;
        const int top = x.bandTop < vMinY ? vMinY : x.bandTop;
        const int bottom = x.bandBottom > vMaxY - 1 ? vMaxY - 1 : x.bandBottom;
        if (top <= bottom) {
            uint32_t *q = x.prims + x.used;
            q[1] = 0x62000000u | m_horizon;
            q[2] = xy(vMinX, top);
            q[3] = xy(vW, bottom - top + 1);
            x.bias = 0;
            link(x, q, 3, 4 * x.bandZ);
            x.used += 4;
            bandRows = (unsigned)(bottom - top + 1);
        }
    }

    SR_STAGE(4);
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
    g_srWorld[kWdGridBlocks] = gridBlocks;
    g_srWorld[kWdGridTiles] = x.gridTiles;
    g_srWorld[kWdGridSlow] = gridSlow;
    g_srWorld[kWdBackPrims] = backPrims;
    g_srWorld[kWdGridCells] = gridCells;
    g_srWorld[kWdFogged] = x.fogged;
    g_srWorld[kWdBandRows] = bandRows;
    g_srWorld[kWdFade] = x.fade;
    g_srWorld[kWdEasy] = x.easy;
    g_srWorld[kWdImpostors] = x.impostors;
    g_srWorld[kWdDropped] = g_srWorld[kWdDropped] + dropped;
    g_srWorld[kWdWords] = x.used;
    if (x.used > g_srWorld[kWdWordsMost]) g_srWorld[kWdWordsMost] = x.used;
    return x.faces;
}

}  // namespace sr

/* hot.S hands the faces it does not draw itself to the general face (C). */
extern "C" __attribute__((used)) void sr_faceOut(void *x, unsigned quad, uint32_t s01, uint32_t s23, uint32_t flat,
                                                 unsigned flags, const SrTexRef *t) {
    sr::faceOut(*static_cast<sr::Ctx *>(x), quad != 0, s01, s23, flat, (uint8_t)flags, *t);
}
