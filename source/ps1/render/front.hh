/* P11 WP2: the front end's menu frames (render/front.cpp); the list is built by game/front.c. */
#pragma once
#include <stdint.h>

#include "game/front.h"
#include "psyqo/fragments.hh"

namespace sr {
/* g_srFront (far to near) and the menu models into the ordering table ot[1 .. buckets - 1] by depth (P11 WP3); the
 * GTE's projection is changed (World::draw sets its own) -> words used */
unsigned drawFront(psyqo::Fragments::ChainEntry *ot, unsigned buckets, uint32_t *prims, unsigned words);
/* the displayed buffer copied into the one being drawn (GP0 80h): the frozen picture; -> words used */
unsigned drawFrozen(psyqo::Fragments::ChainEntry &bucket, uint32_t *prims, unsigned words, unsigned parity);
}
