/*
 * The P03 demo scene: what every later phase's frame is made of, in its smallest form.
 *
 *   - 30 Hz: a frame is two vertical blanks, as the game's own step (plan §2.3); frame() waits for the second one.
 *   - a cube of six Gouraud-shaded, 4-bit textured quads through the GTE (RTPT, NCLIP, RTPS, AVSZ4) into a
 *     1,024-bucket ordering table cleared by platform/ot.hh;
 *   - a row of status cells, one per boot test (green pass, red fail, grey pending);
 *   - the build stamp, the pad word, and with PERF=1 the frame counters;
 *   - the counter block g_srPerf (platform/perf.hh) filled every frame.
 */
#include "demo.hh"

#include "srbuild.h"

#include <psyqo/alloc.h>
#include <psyqo/fixed-point.hh>
#include <psyqo/gpu.hh>
#include <psyqo/gte-kernels.hh>
#include <psyqo/gte-registers.hh>
#include <psyqo/hardware/gpu.hh>
#include <psyqo/soft-math.hh>

#include "pack.hh"
#if SR_GAME
#include "save/card.hh"
#include "save/storage.h"
#include "game/draw_frame.hh"
#include "render/racers.hh"
#include "render/spcall.h"
#include "render/objects.hh"
#include "render/hud.hh"
#include "render/front.hh"
#include "render/view.hh"
#include "render/weather.hh"
#if SR_GAME
#include "ui/loading.hh"
#endif
extern "C" unsigned sr_courseTexAnim(uint32_t *words, unsigned room); /* P12b: game/sr_course.c */
extern "C" void sr_courseDoors(void);                                  /* P12c: game/sr_course.c */
extern "C" int g_numHumans, g_viewportIndex, g_trackId;                /* P15b: split-screen mode & D68 course table */
#include "audio/sr_sound.h"
#include "render/envmap.hh"
#if SR_TEST
volatile uint32_t g_srEnvCost[3]; /* P09 WP4: drawEnvR's frames, lines summed, worst (CPU, 64 us lines) */
#endif
#endif
#include "fiber.hh"
#include "platform/arena.hh"
#include "platform/ot.hh"
#include "platform/perf.hh"
#include "platform/debug_overlay.h"
#if SR_TEST
#include "platform/vramread.hh"
extern volatile uint32_t g_srTestStop;
#endif
#if SR_TEST && SR_GAME
extern volatile uint32_t g_srShotHold; /* game/testmode.c */
constexpr unsigned kShotSlots = 16, kHoldFrames = 12;
/* the camera each held shot drew with: x y z, view rows x / y / z (4.12), the game's far clip, far % */
extern "C" int g_farClipDepth;
extern "C" int g_fadeLevel;
#define g_srShotFar g_farClipDepth
volatile int32_t g_srShotCam[kShotSlots][14];
#endif
#if SR_GAME && SR_TEST
/* P08 WP6 (test kinds; the scene's own m_loadStart drives the LOADING indicator in every game kind): the game's
 * loads. A run = consecutive scene frames in which the fiber waited on the CD (the game yields
 * between its reads, so a frame that read anything counts): [k][0] its first vertical blank, [k][1] its length in
 * vertical blanks; the last kLoadRuns runs, the count
 * in g_srLoadCount, the first race frame's vertical blank in g_srRaceFirst */
constexpr unsigned kLoadRuns = 16;
volatile uint32_t g_srLoadRuns[kLoadRuns][2], g_srLoadCount, g_srRaceFirst;
#endif
#if SR_TEST && SR_GAME
/* P08 WP7 (tools/ps1/ps1_perf.sh): the paced run's race frames, 3 words each, lines (64 us) clamped:
 *   [0] logic 10 bits | world 11 << 10 | racers 11 << 21
 *   [1] objects 10 | HUD 10 << 10 | GPU tail 12 << 20 (the frame's chain, waited out at the next frame's start)
 *   [2] vertical blanks 4 | primitive words / 16 11 << 4 | racer faces dropped 9 << 15 | world objects dropped 8 << 24
 * allocated from the heap in the paced run only (kPerfRecs * 12 bytes) */
extern volatile uint32_t g_srPaced; /* game/testmode.c */
extern "C" volatile uint32_t g_srFiberLines; /* fiber.cpp */
constexpr unsigned kPerfRecs = 3600, kPerfRecs2p = 5600;
volatile uint32_t *g_srPerfRec, g_srPerfRecCount;
uint32_t s_perfCap = 0;
/* D63: sums over the paced run's racing frames (ps1_perf.py prints the means): [0..4] World::draw's stages
 * (g_srStage), [5] the test sink's lines inside the logic window (the trace's CRCs: test work the release never
 * does), [6] the frames summed */
extern "C" volatile uint32_t g_srStage[8];   /* render/world.cpp */
extern "C" volatile uint32_t g_srSinkLines;  /* game/testmode.c */
volatile uint32_t g_srPerfSums[11]; /* + [7] cullBits' candidates, [8] visible objects, [9] cells passed, [10] the course's objects */
/* P16 WP0 step 1 (the 30 fps gate): one bit per record, set on the frames that draw the start grid or the post-race
 * camera (g_introCountdown / g_postRaceCameraMode), so ps1_perf.py reports the racing frames alone and that
 * transient as a named exception. Test kinds only: the release image has none of this. */
volatile uint32_t g_srPerfGridMask[(kPerfRecs2p + 31) / 32];
extern "C" int g_introCountdown, g_postRaceCameraMode;
/* P15b WP4 measurement knobs (SR_LOOK fields 8..10, 0 = default): precip step, near-only shadows, flat sky */
volatile uint32_t g_srPrecipStep, g_srNearShadows, g_srSkySimple;
#endif
#if SR_TEST && SR_GAME
/* per shot: g_fadeLevel, iris quads, HUD quads, prim words left after the HUD, the world's words, its drops */
volatile int32_t g_srShotHud[kShotSlots][8]; /* + words after the racers, racer faces not drawn: buffer full */
#endif

extern volatile uint32_t g_srGame;
volatile uint32_t g_srPose = 0;
volatile uint32_t g_srLapCount = 0;
#if SR_TEST || SR_PERF
volatile uint32_t g_srLap[kLapFrames];
#endif
#if SR_PERF
volatile uint32_t g_srLapSec[kLapFrames][3];
extern volatile uint32_t g_srGridLines[3];
extern volatile uint32_t g_srWorldLines[6];
extern volatile uint32_t g_srFaceIn[4];
extern volatile uint32_t g_srLoopLines[4];
extern volatile uint32_t g_srOutLines;
extern volatile uint32_t g_srCyc[8];
/* PERF: the world counters summed over the lap (g_srWorld[0..kWdCount), then g_srFaceIn[0..3]) */
volatile uint32_t g_srLapSum[sr::kWdCount + 17]; /* + g_srCyc[0..7] */ /* + g_srLoopLines[0..3] */
#endif
volatile uint32_t g_srFarPct = 60; /* plan D17: the game's level 2 */
#if SR_GAME
/* P16 (plan D64): Options > Graphics > Frameskip, On by default since 2026-11-29 (the user; never the target of
 * record): when a race frame came late (3+ vertical blanks), the next frame runs one more game tick before it draws,
 * so the game keeps its speed; at most one tick is skipped a frame, never across a load. Saved in SONICR.INF word 33
 * (save.c: 2 = Off). The test kinds start Off, so the record and the traces measure every frame drawn
 * (ps1_trace.sh SR_FSKIP=1 turns it on there). */
extern "C" {
#if SR_TEST
int g_srFrameskip = 0;
#else
int g_srFrameskip = 1;
#endif
}
#if SR_TEST
/* P16 round 7 (step D2, tools/ps1/racers_ab.sh): the racers' primitive words of every race frame folded into one
 * word (with the frames, the words and the face counters), the same in the assembly and the C reference builds */
volatile uint32_t g_srRacerAb[6];
volatile uint32_t g_srObjAb[3]; /* the same for the objects' words: hash (links relative to the buffer), frames, words */
#endif
volatile uint32_t g_srSkipped = 0; /* game ticks whose frame was not drawn (Frameskip) */
extern volatile uint32_t g_srDrawReady; /* game/draw_frame.cpp */
#endif

namespace sr {

#if SR_GAME
namespace {
/* P16 phase 1: the racers' pass (sr_racersFrame + drawRacers), run on the scratchpad stack by sr_spCall */
struct RacersPass {
    psyqo::Fragments::ChainEntry *ot;
    unsigned buckets;
    uint32_t *prims;
    unsigned prim3d;
    unsigned used;
    int32_t far8;
    const ViewCfg *view;
};
uint32_t racersPass(void *v)
{
    RacersPass &p = *static_cast<RacersPass *>(v);
    static SrRacerDraw racers[SR_RACERS];
    const int nr = p.view ? sr_racersFrameView(racers, p.far8, p.view->halfW, p.view->halfH, p.view->racerMid,
                                               p.view->racerMidCut)
                          : sr_racersFrame(racers, p.far8);
    if (nr > 0 && p.used < p.prim3d)
        p.used += drawRacers(racers, nr, p.ot, p.buckets, p.prims + p.used, p.prim3d - p.used, p.far8 * 4);
    return 0;
}
/* P08 WP4 rings, ring chasers, collect effects, pickup shadows, footprints; same stack (P16 phase 1) */
uint32_t objectsPass(void *v)
{
    RacersPass &p = *static_cast<RacersPass *>(v);
    static SrQuad bills[384]; /* P09: + the 128 precipitation particles */
    SrObjStats st;
    const int nb = p.view ? sr_objectsFrameView(bills, 384, p.far8, &st, p.view->viewIdx, p.view->halfW,
                                                p.view->halfH, p.view->precipStep, p.view->nearShadows)
                          : sr_objectsFrame(bills, 384, p.far8, &st);
    if (nb > 0 && p.used < p.prim3d)
        p.used += drawQuads(bills, nb, st, p.ot, p.buckets, p.prims + p.used, p.prim3d - p.used);
    return 0;
}
}  // namespace
#endif

namespace {

using namespace psyqo::trig_literals;

/* The world's GP0 packets, one buffer per frame in flight (the game kinds since P08: the racers' PC-form stores left
 * the no-draw build, plan D31) */
#if SR_GAME
/* P08: the world's measured lap peak is 13,315 words at 60 % far (docs/ps1/p05-report.md) and the racers use up to
 * 13 a face. WP7 measured race_course1's worst frame (the start grid in the intro) at the 3D share of 20,480 words
 * full with 227 racer faces left over (2,951 words at most): 20,480 + 2,944 words hold it */
constexpr unsigned kPrimBuffers = 2, kPrimWordsHere = 20480 + 2944;
#else
constexpr unsigned kPrimBuffers = 2, kPrimWordsHere = kPrimWords;
#endif
uint32_t s_prims[kPrimBuffers][kPrimWordsHere];
/* the HUD's and the iris's share, kept from the 3D passes (96 quads of 10 words + 32 iris quads of 6) */
constexpr unsigned kHudWords = 1216, kPrim3d = kPrimWordsHere - kHudWords;

/* The texture: 64x64 texels, 4 bits each (16 halfwords a row), at VRAM (640, 0); its 16 colours at (640, 64). */
/* The system slot (row 0, x 960; tools/ps1/srconv/tex.py SYSTEM_RECT): the font is at (960,0) 64x48, this texture
 * under it, its CLUT beside it. Course packs never use the slot. */
constexpr int kTexX = 960, kTexY = 64, kTexSize = 64;
constexpr int kClutX = 976, kClutY = 64;
constexpr uint32_t kTpage = (kTexX / 64) | ((kTexY / 256) << 4); /* 4-bit colour, blend mode unused */
constexpr uint32_t kClut = (kClutY << 6) | (kClutX / 16);

/* Cube (nugget's cube example): 8 vertices at +-0.05, 6 quads wound clockwise from outside. */
constexpr int kFaceVerts[6][4] = {{0, 1, 2, 3}, {6, 7, 4, 5}, {4, 5, 0, 1}, {7, 6, 3, 2}, {6, 4, 2, 0}, {5, 7, 1, 3}};
constexpr psyqo::Vec3 kCubeVertex[8] = {
    {.x = -0.05, .y = -0.05, .z = -0.05}, {.x = 0.05, .y = -0.05, .z = -0.05}, {.x = -0.05, .y = 0.05, .z = -0.05},
    {.x = 0.05, .y = 0.05, .z = -0.05},   {.x = -0.05, .y = -0.05, .z = 0.05}, {.x = 0.05, .y = -0.05, .z = 0.05},
    {.x = -0.05, .y = 0.05, .z = 0.05},   {.x = 0.05, .y = 0.05, .z = 0.05},
};
/* A colour per vertex (BGR in the low 24 bits; 0x80 = the texel unchanged): the shading is visibly per vertex. */
constexpr uint32_t kVertexColor[8] = {0x808080, 0x2020ff, 0x20ff20, 0x20ffff, 0xff2020, 0xff20ff, 0xffff20, 0xffffff};
/* v << 8 | u for the quad's corners A, B, C, D; v counts from the top of the texture page (kTexY = 64) */
constexpr uint32_t kUv[4] = {0x4000, 0x403f, 0x7f00, 0x7f3f};

}  // namespace

void DemoScene::uploadTexture() {
    static uint16_t texels[(kTexSize / 4) * kTexSize];
    for (int y = 0; y < kTexSize; y++)
        for (int x = 0; x < kTexSize; x += 4) {
            uint16_t word = 0;
            for (int k = 0; k < 4; k++) {
                /* 8x8 checks of two colours per quadrant, and a one-texel frame in colour 15 */
                const int px = x + k;
                int index = 1 + (((px >> 3) ^ (y >> 3)) & 1) + 2 * ((px >> 5) + 2 * (y >> 5));
                if (px == 0 || y == 0 || px == kTexSize - 1 || y == kTexSize - 1) index = 15;
                word |= (uint16_t)(index << (4 * k));
            }
            texels[y * (kTexSize / 4) + x / 4] = word;
        }
    static const uint16_t clut[16] = {
        0x0000, 0xffff, 0xb18c, 0xfe1f, 0x994c, 0x83ff, 0x81ac, 0xffe0, 0xb180, 0xfc1f, 0x980c, 0x83e0, 0x8180, 0, 0,
        0x8000 | 0x7fff, /* every used entry has the mask bit set: never the transparent colour */
    };
    gpu().uploadToVRAM(texels, {.pos = {{.x = kTexX, .y = kTexY}}, .size = {{.w = kTexSize / 4, .h = kTexSize}}});
    gpu().uploadToVRAM(clut, {.pos = {{.x = kClutX, .y = kClutY}}, .size = {{.w = 16, .h = 1}}});
}

void DemoScene::start(StartReason) {
    srOtClear(m_ot[0].m_table, kOtBuckets);
    srOtClear(m_ot[1].m_table, kOtBuckets);
    psyqo::GTE::clear<psyqo::GTE::Register::TRX, psyqo::GTE::Unsafe>();
    psyqo::GTE::clear<psyqo::GTE::Register::TRY, psyqo::GTE::Unsafe>();
    psyqo::GTE::write<psyqo::GTE::Register::TRZ, psyqo::GTE::Unsafe>(1024); /* a cube about 120 pixels across */
    psyqo::GTE::write<psyqo::GTE::Register::OFX, psyqo::GTE::Unsafe>(psyqo::FixedPoint<16>(160.0).raw());
    psyqo::GTE::write<psyqo::GTE::Register::OFY, psyqo::GTE::Unsafe>(psyqo::FixedPoint<16>(124.0).raw());
    psyqo::GTE::write<psyqo::GTE::Register::H, psyqo::GTE::Unsafe>(300);
    psyqo::GTE::write<psyqo::GTE::Register::ZSF3, psyqo::GTE::Unsafe>(kOtBuckets / 3);
    psyqo::GTE::write<psyqo::GTE::Register::ZSF4, psyqo::GTE::Unsafe>(kOtBuckets / 4);
}

#if SR_TEST && SR_GAME
namespace {
inline uint32_t clampBits(uint32_t v, unsigned bits) { return v < (1u << bits) ? v : (1u << bits) - 1; }
int s_perfLast = -1; /* the record of the previous race frame (its GPU tail and vertical blanks come next frame) */
}  // namespace
#endif

void DemoScene::frame() {
    const uint16_t h0 = lines();
    const uint32_t flip = gpu().getFrameCount();
#if SR_TEST && SR_GAME
    if (g_srPaced == 1 || g_srPaced == 2) {
        /* the previous frame's chain: wait it out (cost-of-record measurement; serial CPU + GPU) */
        gpu().waitChainIdle();
        while ((psyqo::Hardware::GPU::Ctrl & 0x04000000u) == 0) {
        }
        const uint32_t tail = (uint16_t)(lines() - h0);
        if (s_perfLast >= 0) {
            volatile uint32_t *r = g_srPerfRec + 3 * s_perfLast;
            r[1] = r[1] | clampBits(tail, 12) << 20;
            r[2] = r[2] | clampBits(flip - m_lastFlip, 4);
            s_perfLast = -1;
        }
    } else if (g_srPaced == 3 && s_perfLast >= 0) {
        /* P15b WP3 real-time measurement: CPU and GPU overlap as in release; record actual elapsed vblanks */
        volatile uint32_t *r = g_srPerfRec + 3 * s_perfLast;
        r[2] = r[2] | clampBits(flip - m_lastFlip, 4);
        s_perfLast = -1;
    }
#endif
    const uint32_t vsyncs = flip - m_lastFlip;
    m_lastFlip = flip;
    g_srPerf[kPfVsyncs] = vsyncs;
    if (g_srFrame > 1 && vsyncs > 2) g_srPerf[kPfSlow] = g_srPerf[kPfSlow] + 1;
#if SR_TEST
    if (g_srTestStop) stop("test: the allocation-failure path");
    if (!vramPoll(gpu())) return; /* a VRAM readback owns this frame */
#endif
    packService(gpu()); /* a texture / sky pack the boot loaded: into VRAM before anything is chained */
#if SR_GAME
    cardFrame();
    sr_sndFrame(); /* P10: the key offs the game asked for (audio/sound.cpp) */
    sr_cdaFrame(); /* P10: the music starts or comes back after reads (audio/cdda.cpp) */
    gameVramService(gpu()); /* a course load's copy the fiber asked for (game_glue.cpp) */
#endif
    /* P07: one game frame on its fiber (fiber.hh); it comes back at its frame wait */
#if SR_GAME
#if SR_TEST
    uint32_t ticksThisFrame = 1;
    /* P08 pictures: a held shot draws the same race frame again, the game paused (testmode.c, ps1_shots.sh) */
    if (g_srShotHold && (m_raceFrame || (g_srFront && g_srFrontCount > 0))) { /* P11: a menu frame too */
        if (++m_holdFrames >= kHoldFrames) {
            g_srShotHold = 0;
            m_holdFrames = 0;
        }
    } else
#endif
    if (g_srGame == 1) {
        /* a CD wait (game/cdfile.cpp) comes back here at once: run the callbacks and resume until the game reaches
         * its frame wait, or this frame's first vertical blank has passed. The live counter: getFrameCount() is
         * latched once a frame (psyqo gpu.hh), so with it a load (and gametest's whole run) stayed in one frame */
#if SR_TEST
        const uint32_t logic0 = g_srFiberLines, sink0 = g_srSinkLines;
#endif
        FiberState st = fiberResume();
        while (st == kFiberWaitingFile && gpu().getLiveFrameCount() == flip) {
            gpu().pumpCallbacks();
            gameVramService(gpu());
            st = fiberResume();
        }
#if SR_TEST
        /* gametest runs its ticks back to back (the oracle's virtual clock paces the game, not the vertical blank):
         * game frames until this frame's two vertical blanks have passed */
        while ((st == kFiberWaitingFile || st == kFiberYielded) && gpu().getLiveFrameCount() - flip < 2 && !g_srShotHold &&
               !g_srPaced) {
            gpu().pumpCallbacks();
            gameVramService(gpu());
            st = fiberResume();
        }
#endif
#if SR_TEST
        m_logicLines = g_srFiberLines - logic0;
        m_sinkLines = g_srSinkLines - sink0;
#endif
        /* P16 (D64) & P15b (D66) Frameskip: the game's time is two vertical blanks a tick. m_lag counts the blanks the
         * shown game is behind (the last race frame's blanks less the two its tick was worth); when this tick made a
         * race frame, no CD wait is in this frame or a run of them, and the lag reaches a whole tick, one more tick
         * runs now and its frame is the one drawn (at most one skipped a frame, keeping 30 Hz logic at >= 20 fps drawn).
         * D66: in two-player split screen, frameskip is always on in release and SR_REALTIME=1 (g_srPaced == 3). */
        const bool raceTick = st == kFiberYielded && g_srDrawReady && !m_loadStart && g_srFiber[2] == m_fileWaits
#if SR_TEST
                              && !g_srShotHold
#endif
            ;
#if SR_TEST
        const bool fskip = (g_srPaced == 1 || g_srPaced == 2)
                               ? false
                               : (g_srPaced == 3 ? (g_srFrameskip != 0 || g_numHumans > 1) : (g_srFrameskip != 0));
#else
        const bool fskip = (g_srFrameskip != 0) || (g_numHumans > 1);
#endif
        if (!fskip || !raceTick) {
            m_lag = 0;
        } else if (m_raceFrame) {
            m_lag += vsyncs > 2 ? vsyncs - 2 : 0;
            if (m_lag > 3) m_lag = 3;
        }
        if (fskip && raceTick && m_lag >= 2) {
            m_lag -= 2;
            g_srSkipped = g_srSkipped + 1;
#if SR_TEST
            ticksThisFrame = 2;
            const uint32_t logic1 = g_srFiberLines, sink1 = g_srSinkLines;
#endif
            st = fiberResume();
            while (st == kFiberWaitingFile && gpu().getLiveFrameCount() - flip < 2) {
                gpu().pumpCallbacks();
                gameVramService(gpu());
                st = fiberResume();
            }
#if SR_TEST
            m_logicLines += g_srFiberLines - logic1;
            m_sinkLines += g_srSinkLines - sink1;
#endif
        }
        if (st == kFiberDone) g_srGame = 2;
        const uint32_t waits = g_srFiber[2];
        if (waits != m_fileWaits) {
            m_fileWaits = waits;
            if (!m_loadStart) m_loadStart = flip ? flip : 1;
        } else if (m_loadStart) {
#if SR_TEST
            volatile uint32_t *r = g_srLoadRuns[g_srLoadCount % kLoadRuns];
            r[0] = m_loadStart, r[1] = gpu().getLiveFrameCount() - m_loadStart;
            g_srLoadCount = g_srLoadCount + 1;
#endif
            m_loadStart = 0;
        }
        if (fiberGuardBroken()) stop("game stack overflow");
        m_raceFrame = gameFrameReady() && gameWorldBind(m_world);
#if SR_TEST
        if (m_raceFrame && !g_srRaceFirst) g_srRaceFirst = gpu().getLiveFrameCount();
        if (g_srShotHold && !m_raceFrame && !(g_srFront && g_srFrontCount)) g_srShotHold = 0; /* no race or menu frame to hold */
#endif
    }
#endif
#if SR_PERF
    /* The previous frame's chain went to the GPU at the flip: wait it out and count the lines (measurement build
     * only: the release build draws while the next frame is built). GPUSTAT bit 26 = ready for a command. */
    gpu().waitChainIdle();
    while ((psyqo::Hardware::GPU::Ctrl & 0x04000000u) == 0) {
    }
    const uint32_t tail = (uint16_t)(lines() - h0);
    g_srPerf[kPfGpuTail] = tail;
    if (tail > g_srPerf[kPfGpuTailMost]) g_srPerf[kPfGpuTailMost] = tail;
    /* the lap table's last frame gets its GPU tail now */
    if (m_lapRecord && g_srLapCount > 0) g_srLap[g_srLapCount - 1] = g_srLap[g_srLapCount - 1] | (tail << 16);
    m_lapRecord = false;
#endif
    const uint16_t h1 = lines();
    if (!m_texReady) {
        if (!SR_GAME) uploadTexture(); /* the game kinds: the HUD atlas holds (960, 48..255) (P08 WP5) */
        m_texReady = true;
    }
    const int parity = gpu().getParity();
    auto &ot = m_ot[parity];
    uint32_t prims = 0, words = 0;

    if (!SR_GAME && m_course && !m_world.bound()) m_world.bind(m_course); /* P07 game kinds: no bench */
#if SR_GAME
    const bool world = m_raceFrame && sr_cardNotice == CardQuiet;
#else
    const bool world = m_world.bound();
#endif

    auto &clear = m_clear[parity];
    gpu().getNextClear(clear.primitive, world ? psyqo::Color{{.r = 40, .g = 56, .b = 72}}
                                        : SR_GAME ? psyqo::Color{{.r = 0, .g = 0, .b = 0}} /* P11: the menus' black */
                                                  : psyqo::Color{{.r = 0x10, .g = 0x18, .b = 0x30}});
    /* P11: a menu frame (the front end's list, or its frozen picture) */
#if SR_GAME
    const bool menu = !world && (g_srFrontCount > 0 || g_srFrontFrozen || g_srFrontBuilding || g_srFrontModelsBuilding || g_srFrontPodiumBuilding);
#else
    const bool menu = false;
#endif
    /* Pad 1 and Pad 2 as words: bit 31 = connected, bits 0..15 = buttons (P15b WP1). */
#if SR_GAME
    m_pad->setPollPort2(sr_frontVs != 0);
#endif
    uint32_t padWord = 0;
    if (m_pad->isPadConnected(PS1Pad::Pad::Pad1a)) {
        padWord = 0x80000000u;
        for (unsigned b = 0; b < 16; b++)
            if (m_pad->isButtonPressed(PS1Pad::Pad::Pad1a, (PS1Pad::Button)b)) padWord |= 1u << b;
    }
    g_srPad = padWord;
    uint32_t pad2Word = 0;
    if (m_pad->isPadConnected(PS1Pad::Pad::Pad2a)) {
        pad2Word = 0x80000000u;
        for (unsigned b = 0; b < 16; b++)
            if (m_pad->isButtonPressed(PS1Pad::Pad::Pad2a, (PS1Pad::Button)b)) pad2Word |= 1u << b;
    }
    g_srPad2 = pad2Word;
    gpu().chain(clear);
#if SR_GAME
    if (sr_cardNotice != CardQuiet) {
        __wrap_sr_cardDraw(s_prims[parity], kPrimWordsHere, ot.m_table[1].head);
        gpu().chain(ot);
        g_srFrame = g_srFrame + 1;
        return;
    }
#endif

#if SR_TEST && SR_GAME
    /* P08 shot tag: a white cell, then the shot number in 6 cells (white = 1), 8x8 at (4 + 10 i, 20) */
    if ((world || menu) && SR_GAME && g_srShotHold) {
        for (unsigned i = 0; i < 7; i++) {
            auto &cell = m_tag[parity][i];
            const bool on = i == 0 || ((g_srShotHold >> (i - 1)) & 1);
            cell.primitive.color = 0x60000000u | (on ? 0xffffffu : 0x000000u);
            cell.primitive.xy = (20u << 16) | (4u + i * 10u);
            cell.primitive.wh = (8u << 16) | 8u;
            ot.insert(cell, 0);
            prims++;
            words += 3;
        }
    }
#endif
#if !SR_GAME || SR_TEST || SR_PERF || SR_DEBUG_OVERLAY
    /* Status cells: one per boot test, 16x10, along the top (not over a race frame; omitted in clean game release). */
    for (unsigned i = 0; i < kTestCount && !(SR_GAME && world) && !menu; i++) {
        auto &cell = m_cell[parity][i];
        const uint32_t bit = 1u << i;
        uint32_t c = 0x505050;
        if (g_srFail & bit) c = 0x1010e0;
        else if (g_srPass & bit) c = 0x10d010;
        cell.primitive.color = 0x60000000u | c;
        cell.primitive.xy = (8u << 16) | (8u + i * 20u);
        cell.primitive.wh = (10u << 16) | 16u;
        ot.insert(cell, 0);
        prims++;
        words += 3;
    }
#endif



    if (world) {
        /* P05 bench: Resort Island from an oracle pose, or the lap path (one pose per frame) */
        Camera cam;
        uint32_t lapCount = 0;
        if (g_srPose == kPoseLap && m_camPath) {
            __builtin_memcpy(&lapCount, m_camPath + 4, 4);
            const unsigned k = m_lapTick < lapCount ? m_lapTick : 0;
            SrPose p;
            __builtin_memcpy(&p, m_camPath + 16 + 32 * k, 32); /* x y z, m[9], farClip: SrPose's first 32 bytes */
            cameraFromPose(cam, p, g_srFarPct);
            g_srWorld[kWdPose] = kPoseLap;
            m_lapTick = k + 1;
        } else {
            const unsigned n = srPoseCount[1];
            const unsigned k = g_srPose < n ? g_srPose : 0;
            g_srWorld[kWdPose] = k;
            cameraFromPose(cam, srPoses1[k], g_srFarPct);
        }
#if SR_GAME
        unsigned faces = 0;
        const uint32_t worldDrops = g_srWorld[kWdDropped];
        const uint32_t racerDrops0 = g_srRacerStats[3];
        uint32_t worldWords = 0, racerWords = 0;
        uint32_t worldLines = 0, racerLines = 0, objLines = 0, hudLines = 0;
#if SR_TEST
        uint32_t stageSum[8] = {};
#endif
        sr_courseDoors(); /* P12c (plan D44): the ring doors' faces follow the game's state */
        if (g_numHumans > 1) {
            /* P15b WP2: two-player split screen (both vertical and horizontal). Shares m_ot[parity] (two consecutive
             * ranges, 0 extra OT RAM) and s_prims[parity] (per-view caps, 0 extra prim RAM; D67). GP0 E3h/E4h clips
             * each view and E5h shifts centered-at-(160,120) 3D geometry so hot.S / clip.S / racers_hot.S stay untouched. */
            const int fbY = parity == 0 ? 256 : 0; /* psyqo GPU::getNextScissor / getNextClear (progressive) */
            psyqo::Fragments::ChainEntry *const vpOt[2] = {ot.m_table + 1026, ot.m_table + 3};
            const unsigned vpBuckets[2] = {1023u, 1022u};
            psyqo::Fragments::ChainEntry *const vpFront[2] = {&ot.m_table[1025], &ot.m_table[2]};
            constexpr unsigned kOverlayReserve = 640u;
            const unsigned avail = kPrimWordsHere - kOverlayReserve;
            unsigned used = 0;
            const SplitLook &lk = kSplitLook[(g_trackId >= 1 && g_trackId <= 5) ? g_trackId : 0];
            for (unsigned vp = 0; vp < 2; vp++) {
                ViewCfg vc = {};
                vc.farPct = lk.farPct;
                vc.flatPct = lk.flatPct;
                vc.lodPct = lk.lodPct;
                vc.impPct = lk.impPct;
                vc.waterRows = lk.waterRows;
                vc.skySimple = lk.skySimple;
                vc.racerMid = lk.racerMid;
                vc.racerMidCut = lk.racerMidCut;
                vc.precipStep = lk.precipStep;
                vc.nearShadows = lk.nearShadows;
                if (g_viewportIndex == 0 && g_trackId != 5) {
                    /* Horizontal split (full 320px width) is ~50 lines heavier than vertical; tighten far & levers so
                     * both orientations pass WP3 without penalizing vertical split. */
                    vc.farPct = vc.farPct > 30 ? (uint8_t)(vc.farPct - 8) : (uint8_t)(vc.farPct > 24 ? vc.farPct - 4 : vc.farPct);
                    vc.flatPct = 25;
                    vc.lodPct = 10;
                    if (vc.impPct) vc.impPct = 20;
                    vc.waterRows = 2;
                    vc.nearShadows = 2;
                }
#if SR_TEST
                if (g_srFarPct != 60) vc.farPct = (uint8_t)g_srFarPct;
                if (g_srPrecipStep) vc.precipStep = (uint8_t)g_srPrecipStep;
                if (g_srNearShadows) vc.nearShadows = (uint8_t)g_srNearShadows;
                if (g_srSkySimple) vc.skySimple = (uint8_t)g_srSkySimple;
#endif
                const unsigned farPct = vc.farPct ? vc.farPct : g_srFarPct;
                gameView(vp, cam, vc, farPct);
#if SR_TEST
                if (vp == 0 && g_srShotHold && g_srShotHold <= kShotSlots) {
                    volatile int32_t *c = g_srShotCam[g_srShotHold - 1];
                    c[0] = cam.x, c[1] = cam.y, c[2] = cam.z, c[12] = g_srShotFar, c[13] = farPct;
                    for (unsigned i = 0; i < 9; i++) c[3 + i] = cam.m[i];
                }
#endif
                const uint16_t th0 = lines();
                const int hudItems = sr_hudView((int)vp);
                hudLines += (uint16_t)(lines() - th0);
                const unsigned hudNeed = hudItems > 0 ? hudWords() : 0u;
                const unsigned viewCap = vp == 0 ? (avail / 2) : (avail - used);
                const unsigned vpReserve = (vp == 0 && g_srEnvR.active ? kHudWords : hudNeed) + 24u;
                const unsigned prim3d = viewCap > vpReserve ? viewCap - vpReserve : 0u;
                uint32_t *const vPrims = s_prims[parity] + used;
                const uint16_t t0 = lines();
                faces += m_world.draw(cam, vpOt[vp], vpBuckets[vp], vPrims, prim3d, &vc);
                unsigned vUsed = g_srWorld[kWdWords];
                worldWords += vUsed;
                const uint16_t t1 = lines();
                worldLines += (uint16_t)(t1 - t0);
#if SR_TEST
                for (unsigned j = 0; j < 8; j++) stageSum[j] += g_srStage[j];
#endif
                {
                    RacersPass rp{vpOt[vp], vpBuckets[vp], vPrims, prim3d, vUsed, cam.far8, &vc};
                    sr_spGuardSet();
                    sr_spCall(racersPass, &rp);
                    sr_spGuardCheck("racers");
                    vUsed = rp.used;
                }
                racerWords += vUsed;
                const uint16_t t2 = lines();
                racerLines += (uint16_t)(t2 - t1);
                {
                    RacersPass op{vpOt[vp], vpBuckets[vp], vPrims, prim3d, vUsed, cam.far8, &vc};
                    sr_spGuardSet();
                    sr_spCall(objectsPass, &op);
                    sr_spGuardCheck("objects");
                    vUsed = op.used;
                }
                const uint16_t t3 = lines();
                objLines += (uint16_t)(t3 - t2);
                /* Front bucket (last linked = first executed): flash (3D offset) -> E5h(0, fbY) -> demo "R" -> HUD */
                if (hudItems > 0 && vUsed < viewCap)
                    vUsed += drawHud(*vpFront[vp], vPrims + vUsed, viewCap - vUsed);
                if (vp == 0 && g_srEnvR.active && vUsed < viewCap) {
#if SR_TEST
                    const uint16_t e0 = lines();
                    const unsigned before = vUsed;
#endif
                    vUsed += drawEnvR(*vpFront[vp], vPrims + vUsed, viewCap - vUsed);
#if SR_TEST
                    if (vUsed != before) {
                        const uint32_t d = (uint16_t)(lines() - e0);
                        g_srEnvCost[0] = g_srEnvCost[0] + 1, g_srEnvCost[1] = g_srEnvCost[1] + d;
                        if (d > g_srEnvCost[2]) g_srEnvCost[2] = d;
                    }
#endif
                }
                if (vUsed < viewCap)
                    vUsed += emitDrawOffset(*vpFront[vp], vPrims + vUsed, viewCap - vUsed, 0, fbY);
                if (vUsed < viewCap)
                    vUsed += drawWorldFlash(vpOt[vp], vpBuckets[vp], *vpFront[vp], vPrims + vUsed, viewCap - vUsed,
                                            160 - vc.halfW, 120 - vc.halfH, 2 * vc.halfW, 2 * vc.halfH);
                /* View 3D drawing area and offset: linked last into VP's backdrop bucket -> executes first of the view */
                if (vUsed < viewCap)
                    vUsed += emitDrawArea(vpOt[vp][vpBuckets[vp] - 1], vPrims + vUsed, viewCap - vUsed,
                                          vc.vx0, fbY + vc.vy0, vc.vx1, fbY + vc.vy1, vc.dx, fbY + vc.dy);
                hudLines += (uint16_t)(lines() - t3);
                used += vUsed;
            }
            /* Full-screen overlays in m_table[1] (drawn last): restore full-screen E3/E4/E5 -> split border -> pause/iris -> shot tag */
            const uint16_t tov0 = lines();
            const int ovItems = sr_hudOverlay();
            if (ovItems > 0 && used < kPrimWordsHere)
                used += drawHud(ot.m_table[1], s_prims[parity] + used, kPrimWordsHere - used);
            if (used < kPrimWordsHere) {
                if (g_viewportIndex == 1)
                    used += emitBlackRect(ot.m_table[1], s_prims[parity] + used, kPrimWordsHere - used, 159, 0, 2, 240);
                else
                    used += emitBlackRect(ot.m_table[1], s_prims[parity] + used, kPrimWordsHere - used, 0, 119, 320, 2);
            }
            if (used < kPrimWordsHere)
                used += emitDrawArea(ot.m_table[1], s_prims[parity] + used, kPrimWordsHere - used,
                                     0, fbY, 319, fbY + 239, 0, fbY);
            hudLines += (uint16_t)(lines() - tov0);
            g_srWorld[kWdWords] = used;
            if (used > g_srWorld[kWdWordsMost]) g_srWorld[kWdWordsMost] = used;
        } else {
            /* Single player: untouched P16 path (D60 / D61 / D63; world_ab.sh & racers_ab.sh IDENTICAL) */
            gameCamera(cam, g_srFarPct);
#if SR_TEST
            if (g_srShotHold && g_srShotHold <= kShotSlots) {
                volatile int32_t *c = g_srShotCam[g_srShotHold - 1];
                c[0] = cam.x, c[1] = cam.y, c[2] = cam.z, c[12] = g_srShotFar, c[13] = g_srFarPct;
                for (unsigned i = 0; i < 9; i++) c[3 + i] = cam.m[i];
            }
#endif
            const uint16_t th0 = lines();
            const int hudItems = sr_hudFrame();
            hudLines = (uint16_t)(lines() - th0);
            const unsigned hudNeed = hudItems > 0 ? hudWords() : 0u;
            const unsigned prim3d = g_srEnvR.active || hudNeed + 12u >= kHudWords ? kPrim3d : kPrimWordsHere - hudNeed - 12u;
            const uint16_t t0 = lines();
            faces = m_world.draw(cam, ot.m_table + 1, kOtBuckets, s_prims[parity], prim3d);
            worldWords = g_srWorld[kWdWords];
            const uint16_t t1 = lines();
            worldLines = (uint16_t)(t1 - t0);
#if SR_TEST
            for (unsigned j = 0; j < 8; j++) stageSum[j] = g_srStage[j];
#endif
            {
                RacersPass rp{ot.m_table + 1, kOtBuckets, s_prims[parity], prim3d, worldWords, cam.far8, nullptr};
                sr_spGuardSet();
                sr_spCall(racersPass, &rp);
                sr_spGuardCheck("racers");
                g_srWorld[kWdWords] = rp.used;
            }
            racerWords = g_srWorld[kWdWords];
            const uint16_t t2 = lines();
            racerLines = (uint16_t)(t2 - t1);
#if SR_TEST
            if (g_srPaced == 2) { /* racers_ab.sh's paced run (inside the objects' window: never in a timed one) */
                const uint32_t *pw = s_prims[parity];
                const uint32_t lo = (uint32_t)pw & 0xffffff, hi = (uint32_t)(pw + kPrimWordsHere) & 0xffffff;
                uint32_t h = g_srRacerAb[0], h2 = g_srRacerAb[4];
                unsigned next = worldWords;
                for (unsigned i = worldWords; i < racerWords; i++) {
                    uint32_t w = pw[i];
                    h = (h ^ w) * 16777619u;
                    if (i == next) {
                        const uint32_t l = w & 0xffffff;
                        next = i + 1 + (w >> 24);
                        w = (w & 0xff000000u) | (l >= lo && l < hi ? l - lo : 0xffffffu);
                    }
                    h2 = (h2 ^ w) * 16777619u;
                }
                h = (h ^ g_srRacerStats[1]) * 16777619u;
                g_srRacerAb[0] = h, g_srRacerAb[1] = g_srRacerAb[1] + 1, g_srRacerAb[2] = g_srRacerAb[2] + (racerWords - worldWords);
                g_srRacerAb[3] = g_srRacerAb[3] + g_srRacerStats[1];
                g_srRacerAb[4] = h2, g_srRacerAb[5] = g_srRacerAb[5] + worldWords;
            }
#endif
            {
                RacersPass op{ot.m_table + 1, kOtBuckets, s_prims[parity], prim3d, racerWords, cam.far8, nullptr};
                sr_spGuardSet();
                sr_spCall(objectsPass, &op);
                sr_spGuardCheck("objects");
                g_srWorld[kWdWords] = op.used;
            }
            const uint16_t t3 = lines();
            objLines = (uint16_t)(t3 - t2);
#if SR_TEST
            if (g_srPaced == 2) { /* racers_ab.sh: the objects' words (outside every timed window) */
                const uint32_t *pw = s_prims[parity];
                const uint32_t lo = (uint32_t)pw & 0xffffff, hi = (uint32_t)(pw + kPrimWordsHere) & 0xffffff;
                const unsigned end = g_srWorld[kWdWords];
                uint32_t h = g_srObjAb[0];
                unsigned next = racerWords;
                for (unsigned i = racerWords; i < end; i++) {
                    uint32_t w = pw[i];
                    if (i == next) {
                        const uint32_t l = w & 0xffffff;
                        next = i + 1 + (w >> 24);
                        w = (w & 0xff000000u) | (l >= lo && l < hi ? l - lo : 0xffffffu);
                    }
                    h = (h ^ w) * 16777619u;
                }
                g_srObjAb[0] = h, g_srObjAb[1] = g_srObjAb[1] + 1, g_srObjAb[2] = g_srObjAb[2] + (end - racerWords);
            }
#endif
            if (hudItems > 0) {
                const unsigned at = g_srWorld[kWdWords];
                if (at < kPrimWordsHere)
                    g_srWorld[kWdWords] = at + drawHud(ot.m_table[1], s_prims[parity] + at, kPrimWordsHere - at);
            }
            {
                const unsigned at = g_srWorld[kWdWords];
#if SR_TEST
                const uint16_t e0 = lines();
#endif
                if (at < kPrimWordsHere)
                    g_srWorld[kWdWords] = at + drawEnvR(ot.m_table[1], s_prims[parity] + at, kPrimWordsHere - at);
#if SR_TEST
                if (g_srWorld[kWdWords] != at) {
                    const uint32_t d = (uint16_t)(lines() - e0);
                    g_srEnvCost[0] = g_srEnvCost[0] + 1, g_srEnvCost[1] = g_srEnvCost[1] + d;
                    if (d > g_srEnvCost[2]) g_srEnvCost[2] = d;
                }
#endif
            }
            {
                const unsigned at = g_srWorld[kWdWords];
                if (at < kPrimWordsHere)
                    g_srWorld[kWdWords] = at + drawWorldFlash(ot.m_table + 1, kOtBuckets, ot.m_table[1],
                                                              s_prims[parity] + at, kPrimWordsHere - at);
            }
            hudLines += (uint16_t)(lines() - t3);
        }
        {
            /* P12b WP0 (plan D42): the texture animations' frame copies, linked last into the farthest bucket so the
             * GPU runs them first, before anything samples the cells (in 2P, also before VP0's E3/E4/E5 and flash). */
            static uint32_t s_anim[2][3 + 4 * 16];
            uint32_t *q = s_anim[parity];
            const unsigned n = sr_courseTexAnim(q + 2, 4 * 16);
            if (n) {
                q[1] = 0xe6000000u;
                q[2 + n] = 0x01000000u;
                q[0] = (uint32_t)(n + 2) << 24 | (ot.m_table[kOtBuckets].head & 0xffffff);
                ot.m_table[kOtBuckets].head = (uint32_t)q & 0xffffff;
            }
        }
#if SR_TEST
        if (g_srShotHold && g_srShotHold <= kShotSlots) {
            volatile int32_t *h = g_srShotHud[g_srShotHold - 1];
            h[0] = g_fadeLevel, h[1] = g_srIrisCount, h[2] = g_srHudCount, h[3] = (int32_t)kPrimWordsHere - (int32_t)g_srWorld[kWdWords];
            h[4] = (int32_t)worldWords, h[5] = (int32_t)g_srWorld[kWdDropped];
            h[6] = (int32_t)racerWords, h[7] = (int32_t)g_srRacerStats[3];
        }
        if (g_srPaced) {
            if (!g_srPerfRec) {
                s_perfCap = g_numHumans > 1 ? kPerfRecs2p : kPerfRecs;
                g_srPerfRec = static_cast<volatile uint32_t *>(psyqo_malloc(s_perfCap * 12));
                for (volatile uint32_t &w : g_srPerfGridMask) w = 0;
            }
            if (g_srPerfRec && g_srPerfRecCount < s_perfCap) {
                volatile uint32_t *r = g_srPerfRec + 3 * g_srPerfRecCount;
                /* D63: logic without the test work (trace copy and CRCs, timed in game/testmode.c): the release's */
                const uint32_t logicRel = m_logicLines > m_sinkLines ? m_logicLines - m_sinkLines : 0;
                r[0] = clampBits(logicRel, 10) | clampBits(worldLines, 11) << 10 |
                       clampBits(racerLines, 11) << 21;
                r[1] = clampBits(objLines, 10) | clampBits(hudLines, 10) << 10 |
                       (g_srPaced == 3 ? (clampBits(ticksThisFrame, 2) << 20) : 0u);
                r[2] = clampBits(g_srWorld[kWdWords] / 16, 11) << 4 | clampBits(g_srRacerStats[3] - racerDrops0, 9) << 15 |
                       clampBits(g_srWorld[kWdDropped] - worldDrops, 8) << 24;
                const uint32_t k = g_srPerfRecCount, bit = 1u << (k & 31);
                if (g_introCountdown != 0 || g_postRaceCameraMode != 0) g_srPerfGridMask[k >> 5] |= bit;
                else {
                    g_srPerfGridMask[k >> 5] &= ~bit;
                    for (unsigned j = 0; j < 5; j++) g_srPerfSums[j] = g_srPerfSums[j] + stageSum[j];
                    g_srPerfSums[5] = g_srPerfSums[5] + m_sinkLines;
                    g_srPerfSums[6] = g_srPerfSums[6] + 1;
                    g_srPerfSums[7] = g_srPerfSums[7] + stageSum[5];
                    g_srPerfSums[8] = g_srPerfSums[8] + stageSum[6];
                    g_srPerfSums[9] = g_srPerfSums[9] + stageSum[7];
                    g_srPerfSums[10] = g_srWorld[kWdObjects];
                }
                s_perfLast = (int)g_srPerfRecCount;
                g_srPerfRecCount = g_srPerfRecCount + 1;
            }
        }
#endif
        g_srDrawFrames = g_srDrawFrames + 1;
#else
        const unsigned faces = m_world.draw(cam, ot.m_table + 1, kOtBuckets, s_prims[parity], kPrimWords);
#endif
        prims += faces;
        words += g_srWorld[kWdWords];
        if (faces > 0) g_srPass = g_srPass | (1u << kTestCube);
        gpu().chain(ot);
    } else if (SR_GAME) {
        /* P08 WP6: the game kinds' other frames: P11's menu frames (render/front.hh; while a VRAM upload changes the
         * pages, the picture shown before), and a load that has lasted a quarter of a second shows LOADING and its
         * seconds (the workspace's load indicator) */
#if SR_GAME
        const bool frozen = g_srFrontFrozen || g_srFrontBuilding || g_srFrontModelsBuilding || g_srFrontPodiumBuilding;
        words += frozen ? drawFrozen(ot.m_table[1], s_prims[parity], kPrimWordsHere, parity)
                        : drawFront(ot.m_table + 1, kOtBuckets, s_prims[parity], kPrimWordsHere);
        /* P15b WP1: on the VS lobby with only one pad plugged in, tell the player two controllers are needed */
        if (sr_frontVs && !(g_srPad2 & 0x80000000u) && words < kPrimWordsHere - kLoadIconStashWords) {
            words += __wrap_sr_cardVsDraw(s_prims[parity] + words, kPrimWordsHere - kLoadIconStashWords - words,
                                          ot.m_table[1].head);
        }
#if !SR_TEST
        /* Title screen version stamp ("v <commit>", RSDK convention) */
        if (sr_frontTitle && g_srFrontCount > 0 && !frozen && words < kPrimWordsHere - kLoadIconStashWords) {
            words += __wrap_sr_cardTitleDraw(s_prims[parity] + words, kPrimWordsHere - kLoadIconStashWords - words,
                                             ot.m_table[1].head);
        }
#endif
        /* P12b WP3: the loading icon, at the tail of bucket 1 (drawn after the picture); the clean picture under it is kept in
         * buffer 0's tail, which frozen and black frames never reach */
        const uint32_t loadT = m_loadStart ? gpu().getLiveFrameCount() - m_loadStart : 0;
        words += loadIconFrame(ot.m_table[1], ot.m_table[0], s_prims[parity] + words, kPrimWordsHere - kLoadIconStashWords - words,
                               parity, loadT, frozen ? kLoadFrozen : g_srFrontCount > 0 ? kLoadMenu : kLoadBlack,
                               g_srFrame, s_prims[0] + kPrimWordsHere - kLoadIconStashWords);
#endif
        gpu().chain(ot);
    } else {
    /* Cube. */
    psyqo::GTE::write<psyqo::GTE::Register::OFX, psyqo::GTE::Unsafe>(psyqo::FixedPoint<16>(160.0).raw());
    psyqo::GTE::write<psyqo::GTE::Register::OFY, psyqo::GTE::Unsafe>(psyqo::FixedPoint<16>(124.0).raw());
    psyqo::GTE::write<psyqo::GTE::Register::H, psyqo::GTE::Unsafe>(300);
    psyqo::GTE::clear<psyqo::GTE::Register::TRX, psyqo::GTE::Unsafe>();
    psyqo::GTE::clear<psyqo::GTE::Register::TRY, psyqo::GTE::Unsafe>();
    psyqo::GTE::write<psyqo::GTE::Register::TRZ, psyqo::GTE::Unsafe>(1024);
    psyqo::Matrix33 rot = psyqo::SoftMath::generateRotationMatrix33(m_angleX, psyqo::SoftMath::Axis::X, m_trig);
    const psyqo::Matrix33 rotY = psyqo::SoftMath::generateRotationMatrix33(m_angleY, psyqo::SoftMath::Axis::Y, m_trig);
    psyqo::SoftMath::multiplyMatrix33(rotY, rot, &rot);
    psyqo::GTE::writeUnsafe<psyqo::GTE::PseudoRegister::Rotation>(rot);
    m_angleX += 0.010_pi;
    m_angleY += 0.014_pi;
    int drawn = 0;
    for (int f = 0; f < 6; f++) {
        uint32_t p[4];
        psyqo::GTE::writeUnsafe<psyqo::GTE::PseudoRegister::V0>(kCubeVertex[kFaceVerts[f][0]]);
        psyqo::GTE::writeUnsafe<psyqo::GTE::PseudoRegister::V1>(kCubeVertex[kFaceVerts[f][1]]);
        psyqo::GTE::writeSafe<psyqo::GTE::PseudoRegister::V2>(kCubeVertex[kFaceVerts[f][2]]);
        psyqo::GTE::Kernels::rtpt();
        psyqo::GTE::Kernels::nclip();
        int32_t mac0 = 0;
        psyqo::GTE::read<psyqo::GTE::Register::MAC0>(reinterpret_cast<uint32_t *>(&mac0));
        if (mac0 <= 0) continue;
        /* RTPT leaves the three projected points in SXY0-2; RTPS of the fourth pushes them, so read them first. */
        psyqo::GTE::read<psyqo::GTE::Register::SXY0>(&p[0]);
        psyqo::GTE::read<psyqo::GTE::Register::SXY1>(&p[1]);
        psyqo::GTE::read<psyqo::GTE::Register::SXY2>(&p[2]);
        psyqo::GTE::writeSafe<psyqo::GTE::PseudoRegister::V0>(kCubeVertex[kFaceVerts[f][3]]);
        psyqo::GTE::Kernels::rtps();
        psyqo::GTE::Kernels::avsz4();
        int32_t z = 0;
        psyqo::GTE::read<psyqo::GTE::Register::OTZ>(reinterpret_cast<uint32_t *>(&z));
        if (z < 2 || z >= (int32_t)kOtBuckets) continue;
        psyqo::GTE::read<psyqo::GTE::Register::SXY2>(&p[3]);
        QuadGT &q = m_face[parity][drawn++].primitive;
        q.colorA = 0x3c000000u | kVertexColor[kFaceVerts[f][0]];
        q.colorB = kVertexColor[kFaceVerts[f][1]];
        q.colorC = kVertexColor[kFaceVerts[f][2]];
        q.colorD = kVertexColor[kFaceVerts[f][3]];
        q.xyA = p[0];
        q.xyB = p[1];
        q.xyC = p[2];
        q.xyD = p[3];
        q.uvA = kUv[0] | (kClut << 16);
        q.uvB = kUv[1] | (kTpage << 16);
        q.uvC = kUv[2];
        q.uvD = kUv[3];
        ot.insert(m_face[parity][drawn - 1], z);
        prims++;
        words += 12;
    }
    if (drawn > 0) g_srPass = g_srPass | (1u << kTestCube);
    gpu().chain(ot);
    }

#if !SR_GAME || SR_TEST || SR_PERF || SR_DEBUG_OVERLAY
    const psyqo::Color grey = {{.r = 0xc0, .g = 0xc0, .b = 0xc0}};
#if SR_GAME
    const bool stampOff = world || sr_frontVs || sr_frontTitle; /* VS notice or title version stamp owns the bottom */
#else
    const bool stampOff = false;
#endif
    if (!(SR_GAME && stampOff)) { /* the build stamp and pad word: not over a race frame (P08) or clean game release */
        m_font->chainprintf(gpu(), {{.x = 8, .y = 208}}, grey, "%s", SR_STAMP);
        if (!menu) m_font->chainprintf(gpu(), {{.x = 8, .y = 224}}, grey, "pad %08x", (unsigned)padWord);
    }
#if SR_PERF
    m_font->chainprintf(gpu(), {{.x = 120, .y = 8}}, grey, "cpu %u gpu %u prims %u", (unsigned)g_srPerf[kPfBuildLines],
                        (unsigned)g_srPerf[kPfGpuTail], (unsigned)g_srPerf[kPfPrims]);
#endif
#endif
#if SR_DEBUG_OVERLAY
    debugOverlayFrame(gpu(), (unsigned)parity); /* P12e: the debug overlay, over everything else of the frame */
#endif

    g_srPerf[kPfPrims] = prims + 1; /* + the clear */
    g_srPerf[kPfChainWords] = words + 3;
    const uint32_t build = (uint16_t)(lines() - h1);
    perfMemory(); /* after the build time is taken: its stack scan is the harness's cost, not the frame's */
    if (g_srPerf[kPfStackGuard]) g_srFail = g_srFail | (1u << kTestStack);
    g_srPerf[kPfBuildLines] = build;
    if (build > g_srPerf[kPfBuildMost] && g_srFrame > 1) g_srPerf[kPfBuildMost] = build;
    g_srPerf[kPfFrames] = g_srPerf[kPfFrames] + 1;
    g_srFrame = g_srFrame + 1;
#if SR_TEST || SR_PERF
    /* lap sweep: the first pass of the path, one record per frame */
    if (g_srPose == kPoseLap && m_camPath && m_lapTick > g_srLapCount && g_srLapCount < kLapFrames) {
        g_srLap[g_srLapCount] = build & 0xffff;
#if SR_PERF
        g_srLapSec[g_srLapCount][0] = (g_srWorldLines[2] & 0xffff) | (g_srWorldLines[3] << 16);
        g_srLapSec[g_srLapCount][1] = ((g_srWorldLines[0] + g_srWorldLines[1]) & 0xffff) | (g_srWorldLines[5] << 16);
        g_srLapSec[g_srLapCount][2] = (g_srGridLines[0] & 0x3ff) | ((g_srGridLines[1] & 0x3ff) << 10) |
                                      ((g_srGridLines[2] & 0x3ff) << 20);
        for (unsigned k = 0; k < sr::kWdCount; k++) g_srLapSum[k] = g_srLapSum[k] + g_srWorld[k];
        for (unsigned k = 0; k < 4; k++) g_srLapSum[sr::kWdCount + k] = g_srLapSum[sr::kWdCount + k] + g_srFaceIn[k];
        for (unsigned k = 0; k < 4; k++) g_srLapSum[sr::kWdCount + 4 + k] = g_srLapSum[sr::kWdCount + 4 + k] + g_srLoopLines[k];
        g_srLapSum[sr::kWdCount + 8] = g_srLapSum[sr::kWdCount + 8] + g_srOutLines;
        for (unsigned k = 0; k < 8; k++) g_srLapSum[sr::kWdCount + 9 + k] = g_srLapSum[sr::kWdCount + 9 + k] + g_srCyc[k];
#endif
        g_srLapCount = g_srLapCount + 1;
        m_lapRecord = true;
    }
#endif

    /* 30 Hz: psyqo flips at the first vertical blank after frame() returns, so return after the first one. */
    while (gpu().getLiveFrameCount() - flip < 2) gpu().pumpCallbacks();
}

}  // namespace sr
