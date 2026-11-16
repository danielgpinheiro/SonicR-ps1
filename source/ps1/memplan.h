/*
 * Memory plan (P06): the sizes the console and the host twin share, so an oversize pack fails in the twin as it
 * would on the console. Plain C. The whole plan with its measured numbers: docs/ps1/memory-model.md.
 */
#ifndef SR_MEMPLAN_H
#define SR_MEMPLAN_H

/* Course arena (platform/arena.hh kArCourse): the course pack is read whole into it and used in place
 * (asset-format.md). 544 KiB = CRS3.PAK (557,056 bytes), the largest course pack of format 7; the racers' share
 * is set in P06 WP3 (memory-model.md). */
#define SR_ARENA_COURSE_BYTES (544u * 1024u)
#define SR_ARENA_RESIDENT_BYTES (64u * 1024u)
#define SR_ARENA_SCREEN_BYTES (96u * 1024u)

#endif
