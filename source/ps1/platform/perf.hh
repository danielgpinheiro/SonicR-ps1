/*
 * Frame counters: one fixed block of words in RAM (g_srPerf) that the headless runner reads through the linker map
 * and a PERF=1 build also prints on screen. Lines are horizontal-blank periods of root counter 1 (63.56 us on
 * NTSC, 263 a field), which psyqo already runs as its time base: this file only reads it.
 */
#pragma once

#include <stdint.h>

namespace sr {

enum PerfWord : unsigned {
    kPfFrames,      /* frames drawn */
    kPfVsyncs,      /* vertical blanks between the last two flips (2 = 30 fps) */
    kPfSlow,        /* frames that took more than 2 vertical blanks */
    kPfBuildLines,  /* lines from frame() start to the chain being queued */
    kPfBuildMost,
    kPfGpuTail,     /* PERF build: lines the GPU still needed for the previous chain after the flip */
    kPfGpuTailMost,
    kPfPrims,       /* primitives queued this frame */
    kPfChainWords,  /* words of primitive data queued this frame */
    kPfStackFree,   /* bytes of the main stack never written */
    kPfStackGuard,  /* 1 = the stack's guard words are overwritten */
    kPfHeapUsed,    /* bytes between the heap's start and its end */
    kPfCdKicks,     /* lost CD-ROM / DMA interrupt edges re-raised by the guard */
    kPfCount
};

/* Root counter 1. A single read can return a wrong value on hardware: read until two agree (psyqo does too). */
static inline uint16_t lines() {
    volatile uint16_t *const c = reinterpret_cast<volatile uint16_t *>(0xbf801110u);
    uint16_t a, b;
    do {
        a = *c;
        b = *c;
    } while (a != b);
    return a;
}

/* Root counter 2 on the system clock, free running (PERF builds set its mode on the first world frame; psyqo does not
 * use it): cycles mod 65536, for timing short stretches (under 30 lines). */
static inline uint16_t cycles() {
    /* one read: two reads of a counter that ticks every cycle never agree */
    return *reinterpret_cast<volatile uint16_t *>(0xbf801120u);
}

void perfMemory(); /* stack, heap and guard words into the block */

}  // namespace sr

extern volatile uint32_t g_srPerf[sr::kPfCount];
