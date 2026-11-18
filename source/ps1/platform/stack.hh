#pragma once
#include <stdint.h>

#include "srbuild.h"

// The main stack, in .bss and out of the heap's way (the RSDK ports' fix: docs/regression/44 rows CD-092, V4-102).
// nugget's allocator sizes the heap up to __stack_start, the RAM top the BIOS stack grows down from, so malloc never
// fails while the heap's last free block still overlaps the live stack. main() runs the application on this array
// instead: the heap owns everything up to __stack_start and malloc returns NULL at the true end. psyqo's exception
// handler has its own stack. 16 KiB until the game's deepest call chain is measured (P06); the low-water mark is in
// the perf block every frame. P08 (plan D31): the game kinds' main stack holds the psyqo frame and the renderer, the
// game runs on its fiber: 1.2 KiB measured in P07, 8 KiB until the renderer's use is measured.
#if SR_GAME
#define PS1_STACK_BYTES (8 * 1024)
#else
#define PS1_STACK_BYTES (16 * 1024)
#endif

extern uint32_t g_ps1Stack[PS1_STACK_BYTES / 4];
extern volatile uint32_t g_ps1StackOverflow; // frames whose check found the stack's bottom guard words overwritten

int PS1RunOnStack(int (*fn)(), void *top); // calls fn with $sp = top (8-byte aligned), returns its result
void PS1StackPaint();                        // fill the array with the paint word (call before PS1RunOnStack)
bool PS1StackGuardBroken();                  // the bottom guard words are no longer paint
uint32_t PS1StackLowWater();                 // lowest address the stack has written (scan; for checkpoints / GDB)
