/* The P03 demo scene: see demo.cpp. */
#pragma once

#include <stdint.h>

#include <psyqo/font.hh>
#include <psyqo/fragments.hh>
#include <psyqo/ordering-table.hh>
#include <psyqo/primitives/misc.hh>
#include <psyqo/scene.hh>
#include <psyqo/trigonometry.hh>

#include "platform/pad.hh"

namespace sr {

/* Boot tests: one bit each in g_srPass / g_srFail, one cell each on screen. */
/* kTestPack: set only when the disc carries the load test's packs (tools/ps1/mkdisc.sh, build/ps1/<kind>/packs.txt). */
enum Test : unsigned { kTestArena, kTestCdCrc, kTestCdSeek, kTestStack, kTestCube, kTestPack, kTestCount };

constexpr unsigned kOtBuckets = 1024;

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

  private:
    psyqo::Trig<> m_trig;
    psyqo::OrderingTable<kOtBuckets> m_ot[2];
    psyqo::Fragments::SimpleFragment<psyqo::Prim::FastFill> m_clear[2];
    psyqo::Fragments::SimpleFragment<QuadGT> m_face[2][6];
    psyqo::Fragments::SimpleFragment<Cell> m_cell[2][kTestCount];
    psyqo::Angle m_angleX = 0, m_angleY = 0;
    bool m_texReady = false;
    uint32_t m_lastFlip = 0;
};

}  // namespace sr

extern volatile uint32_t g_srFrame, g_srBootDone, g_srPass, g_srFail, g_srPad;
