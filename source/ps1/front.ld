/*
 * P11 WP4: the front end's overlay (nugget's OVERLAYSCRIPT, read before ps-exe.ld; docs/ps1/memory-model.md).
 *
 * The course arena is a fixed region below the top of RAM (4 KiB left above it for the boot frames main() leaves on
 * the BIOS stack before it moves to the .bss stack), outside .bss: the heap ends at its base (front_end.ld moves
 * __stack_start, the allocator's top). Between races the front end owns the arena (game/front.c claim(): lists 0-40
 * KiB, scratch 40-64 KiB, the scene pack 64-192 KiB) and its code runs from 192 KiB on: the section .front, linked
 * there, copied out of the ELF as Overlay..front (FRONT.OVL on the disc) and left out of the EXE. Its input sections
 * are the front objects' text and rodata that resident code never reaches (tools/ps1/ovlgraph.py --ld writes
 * front_sections.ld); their data and bss stay resident. Resident code enters it through ui/overlay.c's stubs.
 */
__heap_base = __bss_end;

__sr_arena_course_bytes = 546K;          /* memplan.h SR_ARENA_COURSE_BYTES */
__sr_arena_course = 0x80000000 + RAM_SIZE - 4K - __sr_arena_course_bytes;
__sr_front_at = __sr_arena_course + 192K; /* game/front.c SCENE_AT + SCENE_ROOM */

SECTIONS {
    .front __sr_front_at : {
        __sr_front_start = .;
        *save/device.o(.text.* .rodata*)
        *ui/card.o(.text.* .rodata*)
        *save/card.o(.text._ZN2sr* .text._ZN12_GLOBAL* .text._ZZ* .text.sr_card* .rodata*)
        *memory-card-filesystem.o(.text*MemoryCardFileSystem* .text._ZN12_GLOBAL* .rodata*)
        *src_screen_misc.o(.text.sr_testGameSlot .text.SaveConfigSlot .text.LoadConfigSlot .text.readConfigSlots)
        INCLUDE front_sections.ld
        . = ALIGN(4);
        __sr_front_end = .;
    }
    .cardwork (__sr_front_end + 4K) (NOLOAD) : { *(.cardwork) }
}
