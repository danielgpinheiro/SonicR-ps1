/* P08 WP4: race objects (render/objects.cpp); the per-frame setup is game/objects.c. */
#pragma once
#include <stdint.h>

#include "game/objects.h"
#include "psyqo/fragments.hh"

extern volatile uint32_t g_srObjStats[2];

namespace sr {
unsigned drawRings(const SrRing *r, int n, unsigned frame, psyqo::Fragments::ChainEntry *ot, unsigned buckets,
                   uint32_t *prims, unsigned words);
}
