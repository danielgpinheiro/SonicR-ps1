/*
 * P16 phase 1: run a pass with its stack on the scratchpad (refs/sm64-psx scratchpad_call.h). A main-RAM load costs
 * about 7 cycles and a scratchpad load 1, and the C passes reload their spilled values and saved registers from the
 * stack. The world's vertex arrays (s_zSp / s_xySp in render/world.cpp, 0x1F8000BC-0x1F8003F4) are dead once
 * World::draw returns, so a pass that runs after it may use them as its stack; s_wctx (0x1F800000-0x1F8000BC) stays
 * untouched. Exceptions do not use the interrupted stack (psyqo's vector.s switches to its own at 0x1000).
 * Never for a pass that hands the address of a local to the GPU's DMA (DMA cannot read the scratchpad), nor for one
 * that calls World::draw.
 */
#pragma once

#include <stdint.h>

/* the stack's top (8-byte aligned; its 16 argument home words above it end at the scratchpad's end) and its floor
 * (the start of s_zSp) */
#define SR_SP_TOP 0x1F8003F0u
#define SR_SP_FLOOR 0x1F8000BCu

/* fn(arg) with $sp = SR_SP_TOP; returns fn's result */
static inline uint32_t sr_spCall(uint32_t (*fn)(void *), void *arg)
{
    register uint32_t r __asm__("$v0");
    register void *a __asm__("$a0") = arg;
    __asm__ volatile(
        "move $s0, $sp\n"
        "li $sp, %[top]\n"
        "jalr %[fn]\n"
        "move $sp, $s0\n"
        : "=r"(r), "+r"(a)
        : [fn] "r"(fn), [top] "i"(SR_SP_TOP)
        : "$ra", "$v1", "$a1", "$a2", "$a3", "$t0", "$t1", "$t2", "$t3", "$t4", "$t5", "$t6", "$t7", "$t8", "$t9", "$s0",
          "$at", "hi", "lo", "memory");
    return r;
}

/* the same with $sp = SR_SP_TOP_LOW, 16 bytes below the end of s_zSp (396 bytes): for a pass that keeps data in
 * s_xySp. The 16 bytes above a top are the argument home words a callee may store its a0-a3 in (the caller's frame
 * in the ABI): with the top at 0x1F800258 drawGrid's home words overwrote its own corners in s_xySp. */
#define SR_SP_TOP_LOW 0x1F800248u
extern "C" uint32_t g_srRamSp; /* render/world.cpp: the RAM stack pointer at the last sr_spCallLow (hot.S reads it) */
static inline uint32_t sr_spCallLow(uint32_t (*fn)(void *), void *arg)
{
    register uint32_t r __asm__("$v0");
    register void *a __asm__("$a0") = arg;
    __asm__ volatile(
        "lui $t0, %%hi(g_srRamSp)\n"
        "sw $sp, %%lo(g_srRamSp)($t0)\n"
        "move $s0, $sp\n"
        "li $sp, %[top]\n"
        "jalr %[fn]\n"
        "move $sp, $s0\n"
        : "=r"(r), "+r"(a)
        : [fn] "r"(fn), [top] "i"(SR_SP_TOP_LOW)
        : "$ra", "$v1", "$a1", "$a2", "$a3", "$t0", "$t1", "$t2", "$t3", "$t4", "$t5", "$t6", "$t7", "$t8", "$t9", "$s0",
          "$at", "hi", "lo", "memory");
    return r;
}

/* the test kinds check that a pass stayed above the floor: a word there is set before and compared after */
#if SR_TEST
#define SR_SP_CANARY 0x5350A11Du
#define sr_spGuardSet() (*(volatile uint32_t *)SR_SP_FLOOR = SR_SP_CANARY)
#define sr_spGuardCheck(name) \
    do { \
        if (*(volatile uint32_t *)SR_SP_FLOOR != SR_SP_CANARY) sr::stop("scratchpad stack past its floor: " name); \
    } while (0)
#else
#define sr_spGuardSet() ((void)0)
#define sr_spGuardCheck(name) ((void)0)
#endif
