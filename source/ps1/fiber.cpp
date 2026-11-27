/*
 * The game's fiber (P07 WP2): see fiber.hh.
 */
#include "fiber.hh"
#include "save/card.hh"

#include "platform/perf.hh"
#include "srbuild.h"

/* scanlines spent in the game's fiber, all resumes (root counter 1): gametest prices each race tick with it */
extern "C" volatile uint32_t g_srFiberLines;
extern "C" volatile uint32_t g_srPcGate; /* game/pc_sampler.cpp (gametest), else the one below */
#if !SR_TEST
volatile uint32_t g_srPcGate;
#endif
volatile uint32_t g_srFiberLines;

#include "game/sr_console.h"

extern "C" void sr_fiberSwap(uint32_t *save, const uint32_t *load); /* fiber_switch.S */

volatile uint32_t g_srFiber[4];

extern "C" void sr_frontOverlay();

namespace {

constexpr uint32_t kPaint = 0x5AFE57ACu;
constexpr unsigned kGuardWords = 8;
uint32_t s_stack[sr::kFiberStackBytes / 4] __attribute__((aligned(8)));
uint32_t s_psyqo[12], s_game[12];
int (*s_entry)(int, char **);
int s_argc;
char **s_argv;
int s_exit;
sr::FiberState s_state = sr::kFiberIdle;

[[noreturn]] void gameEntry()
{
    __wrap_sr_cardBoot();
    s_exit = s_entry(s_argc, s_argv);
    s_state = sr::kFiberDone;
    sr_fiberSwap(s_game, s_psyqo);
    for (;;) {
    }
}

void back(sr::FiberState why)
{
    s_state = why;
    sr_fiberSwap(s_game, s_psyqo);
    s_state = sr::kFiberRunning;
}

}  // namespace

void sr::fiberStart(int (*entry)(int, char **), int argc, char **argv)
{
    s_entry = entry;
    s_argc = argc;
    s_argv = argv;
    for (auto &w : s_stack) w = kPaint;
    s_game[0] = (uint32_t)(uintptr_t)&gameEntry;                              /* ra */
    s_game[1] = (uint32_t)(uintptr_t)(s_stack + sizeof(s_stack) / 4 - 4);    /* sp: o32 argument space */
    uint32_t gp;
    __asm__ volatile("move %0, $gp" : "=r"(gp));
    s_game[11] = gp;                                                         /* the program's gp */
    s_state = kFiberYielded;
}

sr::FiberState sr::fiberResume()
{
    if (s_state == kFiberDone || s_state == kFiberIdle) return s_state;
    g_srFiber[0]++;
    s_state = kFiberRunning;
    const uint16_t l0 = lines();
    g_srPcGate |= 1;
    sr_fiberSwap(s_psyqo, s_game);
    g_srPcGate &= ~1u;
    g_srFiberLines += (uint16_t)(lines() - l0);
    /* the painted-stack scan reads up to 16 KiB: once every 64 resumes (it was 12 % of the CPU on the title
     * screen), and whenever the game asks (fiberStackFree) */
    static unsigned s_scan;
    if ((++s_scan & 63) == 0) g_srFiber[3] = fiberStackFree();
    return s_state;
}

uint32_t sr::fiberStackFree()
{
    unsigned n = 0;
    while (n < sizeof(s_stack) / 4 && s_stack[n] == kPaint) ++n;
    return n * 4;
}

bool sr::fiberGuardBroken()
{
    for (unsigned i = 0; i < kGuardWords; i++) {
        if (s_stack[i] != kPaint) return true;
    }
    return false;
}

int sr::fiberExitStatus() { return s_exit; }

extern "C" void sr_consoleYield(void)
{
    g_srFiber[1]++;
    back(sr::kFiberYielded);
}

extern "C" void sr_consoleFileWait(void)
{
    g_srFiber[2]++;
    back(sr::kFiberWaitingFile);
}
