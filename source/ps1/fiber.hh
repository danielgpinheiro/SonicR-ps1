/*
 * The game's fiber (P07 WP2): the shared game code's main() runs on its own .bss stack as a coroutine of psyqo's
 * frame loop (the WL4 / TMC ports' design, ports/WL4-ps1/port/ps1/wl4_fiber.*).
 *
 * psyqo owns the frame: the scene's frame() resumes the game, which runs until its next frame wait
 * (platform_frame -> sr_consoleYield) or CD wait (sr_consoleFileWait) and switches back; frame() then draws, waits
 * for the second vertical blank and returns. The game never calls psyqo; psyqo enters the game only by resuming it.
 */
#pragma once
#include <stdint.h>

namespace sr {

constexpr uint32_t kFiberStackBytes = 8 * 1024; /* P08 (plan D31): 5.1 KiB measured in P07 (fiberStackFree); the renderer runs on the main stack */

enum FiberState : uint32_t { kFiberIdle, kFiberRunning, kFiberYielded, kFiberWaitingFile, kFiberDone };

void fiberStart(int (*entry)(int, char **), int argc, char **argv); /* first resume runs entry(argc, argv) */
FiberState fiberResume();             /* run the game to its next yield; returns why it came back */
uint32_t fiberStackFree();            /* bytes of the game stack never written (paint scan) */
bool fiberGuardBroken();              /* the bottom guard words were overwritten */
int fiberExitStatus();                /* entry's return value once kFiberDone */

}  // namespace sr

extern volatile uint32_t g_srFiber[4]; /* resumes, yields, file waits, stack bytes free (low-water) */
