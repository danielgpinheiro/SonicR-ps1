/*
 * Ordering table clear.
 *
 * psyqo's OrderingTable::clear() is wrong at the workspace's nugget pin (PS1/docs/3d/40-sdk-mapping.md §3):
 * OrderingTableBase::clear does `table[i].set(&table[i-1], 0)`, and ChainEntry::set stores the previous entry's
 * *link value*, not its address, so every bucket holds the end marker and the first frame draws nothing.
 * GPU::chain(OrderingTable&) schedules a hardware clear (DMA6) after each transfer, so this is needed once at
 * start-up and after any manual clear.
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <psyqo/fragments.hh>

static inline void srOtClear(psyqo::Fragments::ChainEntry *ot, size_t buckets) {
    ot[0].setEndMarker();
    for (size_t i = 1; i <= buckets; i++) ot[i].head = (uintptr_t)&ot[i - 1] & 0xffffff;
}
