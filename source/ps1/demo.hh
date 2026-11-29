/* The P03 demo scene: see demo.cpp. */
#pragma once

#include <stdint.h>

#include "srbuild.h"

#include <psyqo/font.hh>
#include <psyqo/fragments.hh>
#include <psyqo/ordering-table.hh>
#include <psyqo/primitives/misc.hh>
#include <psyqo/scene.hh>
#include <psyqo/trigonometry.hh>

#include "platform/pad.hh"
#include "render/world.hh"

namespace sr {

/* Boot tests: one bit each in g_srPass / g_srFail, one cell each on screen. */
/* kTestPack: set only when the disc carries the load test's packs (tools/ps1/mkdisc.sh, build/ps1/<kind>/packs.txt). */
enum Test : unsigned { kTestArena, kTestCdCrc, kTestCdSeek, kTestStack, kTestCube, kTestPack, kTestCount };

constexpr unsigned kOtBuckets = 2048;
constexpr unsigned kPrimWords = 24576; /* per buffer: about 1,900 quads (P05 sizes it) */

/* A Gouraud-shaded textured quad as the GPU reads it (GP0 3Ch, 12 words): the world renderer's primitive. */
struct QuadGT {
    uint32_t colorA; /* command in the top byte */
    uint32_t xyA;
    uint32_t uvA; /* CLUT in the top halfword */
    uint32_t colorB;
    uint32_t xyB;
    uint32_t uvB; /* texture page in the top halfword */
    uint32_t colorC;
    uint32_t xyC;
    uint32_t uvC;
    uint32_t colorD;
    uint32_t xyD;
    uint32_t uvD;
};
static_assert(sizeof(QuadGT) == 48);

struct Cell {
    uint32_t color; /* GP0 60h: a rectangle of one colour */
    uint32_t xy;
    uint32_t wh;
};

class DemoScene final : public psyqo::Scene {
    void start(StartReason reason) override;
    void frame() override;
    void uploadTexture();

  public:
    psyqo::Font<8> *m_font = nullptr;
    PS1Pad *m_pad = nullptr;
    void setSky(const uint8_t *skyPack) { m_world.setSky(skyPack); } /* P05: from the load test */
    const uint8_t *m_course = nullptr; /* the course pack the boot left resident (checked), or null */
    const uint8_t *m_camPath = nullptr; /* CAM1.BIN (tools/ps1/campath.py) in the screen arena, or null */

  private:
    psyqo::Trig<> m_trig;
    psyqo::OrderingTable<kOtBuckets> m_ot[2];
    psyqo::Fragments::SimpleFragment<psyqo::Prim::FastFill> m_clear[2];
    psyqo::Fragments::SimpleFragment<QuadGT> m_face[2][6];
    psyqo::Fragments::SimpleFragment<Cell> m_cell[2][kTestCount];
#if SR_TEST && SR_GAME
    psyqo::Fragments::SimpleFragment<Cell> m_tag[2][7]; /* P08 shot tag (gametest) */
    uint32_t m_holdFrames = 0;
#endif
    psyqo::Angle m_angleX = 0, m_angleY = 0;
    World m_world;
    bool m_texReady = false;
    uint32_t m_lastFlip = 0;
    uint32_t m_lapTick = 0; /* the lap path's next pose */
#if SR_GAME
    bool m_raceFrame = false; /* P08 game kinds: this frame draws the race from the game's state */
    uint32_t m_lag = 0; /* P16 (D64) Frameskip: vertical blanks the game is behind */
    uint32_t m_logicLines = 0; /* P08 WP7: lines the fiber ran this frame (test kinds) */
    uint32_t m_sinkLines = 0;  /* D63: of them, lines in the test sink (trace CRCs) */
    uint32_t m_fileWaits = 0; /* g_srFiber[2] at the last frame */
    uint32_t m_loadStart = 0; /* P08 WP6: the vertical blank a run of CD waits began at (0: no run) */
#endif
    bool m_lapRecord = false; /* the last frame was recorded: its GPU tail goes in at the next frame's start */
};

}  // namespace sr

extern volatile uint32_t g_srFrame, g_srBootDone, g_srPass, g_srFail, g_srPad, g_srPad2;
/* P05 bench: the pose of gen/poses.h drawn (index into srPoses1; the runner pokes it) and the far distance in % */
extern volatile uint32_t g_srPose, g_srFarPct;
/* Lap sweep (P05 WP9): g_srPose = kPoseLap plays CAM1.BIN, one pose per frame. TEST / PERF builds record each frame
 * of the first pass: g_srLap[i] = build lines | GPU tail << 16 (the tail is the frame's own: PERF waits it out at
 * the next frame's start); g_srLapCount the frames recorded, g_srLapMost the most world words. */
constexpr uint32_t kPoseLap = 0xffff;
constexpr unsigned kLapFrames = SR_GAME ? 1 : 1200; /* the P05 bench's lap records; unused in the game kinds (P08 WP7: -19 KiB) */
extern volatile uint32_t g_srLapCount;
#if SR_TEST || SR_PERF
extern volatile uint32_t g_srLap[kLapFrames];
#endif
#if SR_PERF
/* ... and the world's sections per frame (g_srWorldLines): [i][0] = faces | clip << 16, [i][1] = object tests +
 * transforms | grid and backdrop << 16 */
extern volatile uint32_t g_srLapSec[kLapFrames][3];
#endif
