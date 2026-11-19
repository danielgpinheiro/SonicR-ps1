/*
 * PC sampler for gametest (P07, the RSDKv4 port's ps1/pc_sampler.cpp as a histogram): root counter 0 counts system
 * clocks and raises its IRQ at a target that changes pseudo-randomly each time (6,000-14,191 cycles); the handler
 * (BIOS IRQ chain, priority 0) adds the interrupted PC (COP0 EPC) to a histogram of 128-byte buckets from 0x80010000,
 * only while the game's fiber runs a race tick (g_srPcGate), read from the RAM dump at the end of the run (tools/ps1/ps1_trace.sh --prof maps the buckets to functions).
 * Armed only when the run carries SRTEST/PROF.TXT (testmode.c); costs about 2 % of the CPU and changes no logic.
 */
#include <stdint.h>

#include "common/hardware/counters.h"
#include "common/psxlibc/handlers.h"
#include "common/syscalls/syscalls.h"
#include "psyqo/alloc.h"

extern "C" {
/* (pc - 0x80010000) >> 7, saturating (128-byte buckets since P08: 8 KiB), from the heap when the sampler is armed
 * (P08 WP7: a run without --prof keeps the 8 KiB) */
volatile uint16_t *g_srPcHist;
volatile uint32_t g_srPcSamples, g_srPcOutside;
volatile uint32_t g_srPcGate; /* bit 0: in the game's fiber (fiber.cpp), bit 1: in a race (testmode.c); both = sample */
/* the gate value sampled: 3 = the race logic (default), 2 = the scene during a race (drawing; P08 WP7) */
volatile uint32_t g_srPcWant = 3;
void sr_pcSamplerInstall(void);
}

namespace {
uint32_t s_rng = 0x1234567;
int pcSampler()
{
    volatile uint32_t *istat = reinterpret_cast<volatile uint32_t *>(0xBF801070);
    if (!(*istat & 0x10)) return 0;
    *istat = ~0x10u; /* I_STAT bit 4 = timer 0: 0 acknowledges, 1 leaves the other bits alone */
    uint32_t epc;
    __asm__ volatile("mfc0 %0, $14" : "=r"(epc));
    const uint32_t b = (epc - 0x80010000u) >> 7;
    if (g_srPcGate != g_srPcWant || !g_srPcHist) {
    } else if (b < 4096) {
        if (g_srPcHist[b] != 0xffff) g_srPcHist[b] = g_srPcHist[b] + 1;
    } else {
        g_srPcOutside = g_srPcOutside + 1;
    }
    g_srPcSamples = g_srPcSamples + 1;
    s_rng = s_rng * 1103515245u + 12345u;
    COUNTERS[0].target = 6000 + ((s_rng >> 16) & 0x1FFF);
    return 0; /* the chain goes on */
}
HandlerInfo s_pcSampler = {nullptr, nullptr, pcSampler, 0};
}  // namespace

void sr_pcSamplerInstall(void)
{
    g_srPcHist = static_cast<volatile uint16_t *>(psyqo_malloc(4096 * 2));
    if (!g_srPcHist) return;
    __builtin_memset(const_cast<uint16_t *>(g_srPcHist), 0, 4096 * 2);
    syscall_sysEnqIntRP(0, &s_pcSampler);
    COUNTERS[0].target = 8000;
    COUNTERS[0].mode = (1 << 3) | (1 << 4) | (1 << 6); /* reset at target, IRQ at target, repeatedly; system clock */
    *reinterpret_cast<volatile uint32_t *>(0xBF801074) |= 0x10; /* I_MASK: timer 0 */
}
