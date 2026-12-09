/*
 * Real-hardware CD read counters (P16 WP-HW1, plan D69): written by platform/cdread.cpp, game/cdfile.cpp,
 * audio/cdda.cpp and the pack loaders; shown by the debug overlay (gamedbg) and on the stop screen, so a console
 * run's photo is evidence. Plain C so the C loaders can count too.
 */
#pragma once

#include <stdint.h>

enum {
    SRCD_READS,      /* sector runs issued */
    SRCD_SECTORS,    /* sectors stored */
    SRCD_SKIPS,      /* a sector ahead of the expected one (the drive skipped: a data ready served late) */
    SRCD_BEHIND,     /* a sector before the expected one (dropped) */
    SRCD_RESEEKS,    /* Pause + Setloc at the expected sector after a skip */
    SRCD_FAILS,      /* runs that ended without success (drive error, re-seek limit, abort) */
    SRCD_ABORTS,     /* runs aborted after the drive stayed silent */
    SRCD_LATE,       /* data readies more than 1.5 sector periods after the previous one */
    SRCD_GAPMAX,     /* the largest gap between two data readies of a run, horizontal blanks */
    SRCD_NODRQ,      /* the data FIFO never reported data after the Data Request (bounded wait ran out) */
    SRCD_ENDS,       /* DataEnd (INT4) during a read, ignored */
    SRCD_ODD,        /* acknowledge / data ready in a state that does not expect it, ignored */
    SRCD_PACKRETRY,  /* a pack read again after its check failed */
    SRCD_AUDIOWAIT,  /* the CD audio's stop took over the first bound */
    SRCD_N
};

#ifdef __cplusplus
extern "C" {
#endif
extern volatile uint32_t g_srCdStat[SRCD_N];
/* empties game/cdfile.cpp's sector cache (a pack read again must come from the disc) */
void sr_cdInvalidate(void);
/* one line of the counters for the stop screen (at most 38 characters a line, two lines) */
void sr_cdStatLines(char *a, char *b, unsigned size);
#ifdef __cplusplus
}
#endif
