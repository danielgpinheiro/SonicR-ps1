/*
 * Memory plan (P06): the sizes the console and the host twin share, so an oversize pack fails in the twin as it
 * would on the console. Plain C. The whole plan with its measured numbers: docs/ps1/memory-model.md.
 */
#ifndef SR_MEMPLAN_H
#define SR_MEMPLAN_H

/* Course arena (platform/arena.hh kArCourse): the course pack is read whole into it and used in place
 * (asset-format.md). 546 KiB = CRS3.PAK (559,104 bytes), the largest course pack (format 11: P12c's ring-door
 * tables took Regal Ruin one sector past 544 KiB, plan D44). The race's whole
 * main-RAM budget, the stores' capacities (SR_* in source/sdl/src/sonicr_types.h) and their measured peaks:
 * docs/ps1/memory-model.md. */
#define SR_ARENA_COURSE_BYTES (546u * 1024u)
#define SR_ARENA_RESIDENT_BYTES (64u * 1024u)
#define SR_ARENA_SCREEN_BYTES (96u * 1024u)

#endif
