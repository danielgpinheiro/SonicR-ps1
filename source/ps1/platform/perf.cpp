/* Frame counters: see perf.hh. */
#include "platform/perf.hh"

#include <psyqo/alloc.h>

#include "platform/irq_guard.hh"
#include "platform/stack.hh"

volatile uint32_t g_srPerf[sr::kPfCount];

namespace sr {

void perfMemory() {
    /* The low-water scan walks the unused part of the stack (thousands of words): once every 32 calls. The guard
     * words are four reads, every call. */
    static uint32_t calls = 0;
    if ((calls++ & 31) == 0) g_srPerf[kPfStackFree] = PS1StackLowWater() - (uint32_t)(uintptr_t)g_ps1Stack;
    g_srPerf[kPfStackGuard] = PS1StackGuardBroken() ? 1 : 0;
    g_srPerf[kPfHeapUsed] = (uint32_t)((uintptr_t)psyqo_heap_end() - (uintptr_t)psyqo_heap_start());
    g_srPerf[kPfCdKicks] = g_ps1CdIrqKicks + g_ps1DmaIrqKicks;
}

}  // namespace sr
