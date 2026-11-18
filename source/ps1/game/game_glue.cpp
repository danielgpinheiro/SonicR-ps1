/*
 * The psyqo side of the bridge to the shared game code (game/sr_console.h), P07.
 */
#include <stdint.h>

#include <psyqo/advancedpad.hh>
#include <psyqo/gpu.hh>

#include "game/sr_console.h"
#include "pad_bits.h"
#include "platform/arena.hh"

extern volatile uint32_t g_srPad; /* main.cpp: pad 1, bit n = AdvancedPad::Button n pressed, bit 31 connected */

extern "C" uint8_t *sr_consoleCourseArena(uint32_t *bytes)
{
    sr::Arena &a = sr::g_arena[sr::kArCourse];
    a.reset();
    if (bytes) *bytes = a.room();
    return a.alloc(a.room());
}

extern "C" void sr_consoleStop(const char *message) { sr::stop(message); }

extern psyqo::GPU *g_ps1GPU; /* main.cpp */

/* P08: a course load's texels into VRAM (game/sr_course.c streams the texture and sky packs). The previous frame's
 * chain may still be going to the GPU: one GPU DMA at a time, and the copy blocks until it is done. */
extern "C" void sr_consoleVramUpload(const void *data, int x, int y, int w, int h)
{
    g_ps1GPU->waitChainIdle();
    g_ps1GPU->waitReady();
    g_ps1GPU->uploadToVRAM(static_cast<const uint16_t *>(data),
                           {.pos = {{.x = int16_t(x), .y = int16_t(y)}}, .size = {{.w = int16_t(w), .h = int16_t(h)}}});
}

/* docs/ps1/controls.md: D-pad steers, Cross jumps, Square accelerates (and backs out of menus, as the PC's key),
 * L1 / R1 drift, Triangle changes the camera, Start starts / pauses. */
extern "C" uint16_t sr_consolePadBits(void)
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
    uint32_t pad = g_srPad;
    uint16_t bits = 0;
    if (!(pad & 0x80000000u)) return 0;
    for (const auto &m : kMap) {
        if (pad & (1u << (unsigned)m.button)) bits |= m.bits;
    }
    return bits;
}
