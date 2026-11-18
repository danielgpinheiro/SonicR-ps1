/* P08 WP3: the racers' faces on the GTE (render/racers.cpp); the per-frame setup is game/racers.c. */
#pragma once
#include <stdint.h>

#include "game/racers.h"
#include "psyqo/fragments.hh"

extern volatile uint32_t g_srRacerStats[4];

namespace sr {
/* Draws `n` racers into the ordering table (m_table + 1, `buckets` entries) from prims (`words` words free), with the
 * GTE's projection already set by World::draw. farSz = the far distance as SZ. Returns the words used. */
unsigned drawRacers(const SrRacerDraw *d, int n, psyqo::Fragments::ChainEntry *ot, unsigned buckets, uint32_t *prims,
                    unsigned words, int32_t farSz);
}
