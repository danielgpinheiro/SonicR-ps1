/*
 * P16 WP3.5: the port's own sector read — psyqo's (cdrom-device-readsectors.cpp) with the old PCSX-Redux CD model's
 * stray Complete tolerated. See platform/cdread.cpp.
 */
#pragma once

#include <stdint.h>

#include <EASTL/functional.h>

/* completes dropped before a read's own Pause: only the stock PCSX-Redux app sends them (P12b) */
extern volatile uint32_t g_ps1CdReadStray;

/* One sector run, asynchronous like psyqo's readSectors: the callback comes from the frame loop's callbacks. Each
 * sector's header is checked against the expected sector; a skip re-seeks (WP-HW1, plan D69; counters cdstat.h). */
void sr_cdReadSectors(uint32_t lba, uint32_t count, void *dst, eastl::function<void(bool)> &&callback);
/* The drive stayed silent: Pause it; the next response ends the run with success false (main context only). */
void sr_cdReadAbort();
