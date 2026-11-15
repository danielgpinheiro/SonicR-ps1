#pragma once
#include <stdint.h>

// The main stack, in .bss and out of the heap's way (the RSDK ports' fix: docs/regression/44 rows CD-092, V4-102).
// nugget's allocator sizes the heap up to __stack_start, the RAM top the BIOS stack grows down from, so malloc never
// fails while the heap's last free block still overlaps the live stack. main() runs the application on this array
// instead: the heap owns everything up to __stack_start and malloc returns NULL at the true end. psyqo's exception
// handler has its own stack. 16 KiB until the game's deepest call chain is measured (P06); the low-water mark is in
// the perf block every frame.
#define PS1_STACK_BYTES (16 * 1024)

extern uint32_t g_ps1Stack[PS1_STACK_BYTES / 4];
extern volatile uint32_t g_ps1StackOverflow; // frames whose check found the stack's bottom guard words overwritten

int PS1RunOnStack(int (*fn)(), void *top); // calls fn with $sp = top (8-byte aligned), returns its result
void PS1StackPaint();                        // fill the array with the paint word (call before PS1RunOnStack)
bool PS1StackGuardBroken();                  // the bottom guard words are no longer paint
uint32_t PS1StackLowWater();                 // lowest address the stack has written (scan; for checkpoints / GDB)
