/*
 * The psyqo side of the bridge to the shared game code (game/sr_console.h), P07.
 */
#include <stdint.h>

#include <psyqo/advancedpad.hh>
#include <psyqo/gpu.hh>

#include "game/draw_frame.hh"
#include "game/sr_console.h"
#include "game/front.h"
#include "pad_bits.h"
#include "platform/arena.hh"
#include "platform/debug_overlay.h"

extern volatile uint32_t g_srPad;  /* main.cpp: pad 1, bit n = AdvancedPad::Button n pressed, bit 31 connected */
extern volatile uint32_t g_srPad2; /* main.cpp: pad 2 (P15b WP1), same format */

extern "C" uint8_t *sr_consoleCourseArena(uint32_t *bytes)
{
    sr::Arena &a = sr::g_arena[sr::kArCourse];
    a.reset();
    if (bytes) *bytes = a.room();
    return a.alloc(a.room());
}

extern "C" void sr_consoleStop(const char *message) { sr::stop(message); }

extern psyqo::GPU *g_ps1GPU; /* main.cpp */

/* P08: a course load's texels into VRAM (game/sr_course.c streams the texture and sky packs). The fiber never calls a
 * psyqo wait (AGENTS.md, P07): psyqo's blocking uploadToVRAM pumps the scene's callbacks from inside the game's
 * stack, and waitChainIdle waits on a chain the scene sent. Since the scene draws frames during loads (P08 WP6),
 * that hung the attract run at its second course load (vertical-blank IRQ masked, the scene stalled). So the fiber
 * hands the copy to the scene (gameVramService, main context, before each resume and at the start of a frame) and
 * waits for it like a CD read. */
namespace {
struct VramJob {
    const void *data;
    int16_t x, y, w, h;
};
VramJob s_vram;
volatile bool s_vramPending = false;
}  // namespace

extern "C" void sr_consoleVramUpload(const void *data, int x, int y, int w, int h)
{
    g_srFrontFrozen = 1; /* P11: the pages under the last menu frame change: show it as it was (render/front.hh) */
    SR_DBG(sr_dbgVramMark(x, y, w, h)); /* P12e: the debug overlay's VRAM map */
    s_vram = {data, int16_t(x), int16_t(y), int16_t(w), int16_t(h)};
    s_vramPending = true;
    while (s_vramPending) sr_consoleFileWait();
}

void sr::gameVramService(psyqo::GPU &gpu)
{
    if (!s_vramPending) return;
    gpu.waitChainIdle(); /* the previous frame's chain may still be going to the GPU: one GPU DMA at a time */
    gpu.waitReady();
    gpu.uploadToVRAM(static_cast<const uint16_t *>(s_vram.data),
                     {.pos = {{.x = s_vram.x, .y = s_vram.y}}, .size = {{.w = s_vram.w, .h = s_vram.h}}});
    s_vramPending = false;
}

/* docs/ps1/controls.md: D-pad steers, Cross jumps, Square accelerates (and backs out of menus, as the PC's key),
 * L1 / R1 drift, Triangle changes the camera, Start starts / pauses. P15b WP1: port 0 = pad 1, port 1 = pad 2. */
extern "C" uint16_t sr_consolePadBits(int port)
{
    using B = psyqo::AdvancedPad::Button;
    static const struct {
        B button;
        uint16_t bits;
    } kMap[] = {
        {B::Up, PAD_UP},         {B::Down, PAD_DOWN},       {B::Left, PAD_LEFT}, {B::Right, PAD_RIGHT},
        {B::Cross, PAD_JUMP},    {B::Square, PAD_ACCEL},    {B::L1, PAD_DRIFTL}, {B::R1, PAD_DRIFTR},
        {B::Triangle, PAD_CAMERA}, {B::Start, PAD_START},
    };
    uint32_t pad = port == 0 ? g_srPad : port == 1 ? g_srPad2 : 0;
    uint16_t bits = 0;
    if (!(pad & 0x80000000u)) return 0;
    for (const auto &m : kMap) {
        if (pad & (1u << (unsigned)m.button)) bits |= m.bits;
    }
    return bits;
}

extern "C" int sr_consolePadConnected(int port)
{
    uint32_t pad = port == 0 ? g_srPad : port == 1 ? g_srPad2 : 0;
    return (pad & 0x80000000u) ? 1 : 0;
}

/* P11 WP5: Circle, which no game action uses: the PC's ESC key (platform_ps1.c fill_keys) */
extern "C" int sr_consolePadCircle(void)
{
    const uint32_t p1 = g_srPad, p2 = g_srPad2;
    const uint32_t m = 1u << (unsigned)psyqo::AdvancedPad::Button::Circle;
    return (((p1 & 0x80000000u) && (p1 & m)) || ((p2 & 0x80000000u) && (p2 & m))) ? 1 : 0;
}

/* P11 WP4: vertical blanks so far, live (not frame()'s latched count), for the test kind's load timings */
extern "C" uint32_t sr_consoleLiveFrames(void) { return g_ps1GPU->getLiveFrameCount(); }
