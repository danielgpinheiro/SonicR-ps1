/* P11 WP2: the front end's menu frames (render/front.cpp); the list is built by game/front.c. */
#pragma once
#include <stdint.h>

#include "game/front.h"
#include "psyqo/fragments.hh"

namespace sr {
/* g_srFront (far to near) into one ordering-table bucket, drawn in that order; -> words used */
unsigned drawFront(psyqo::Fragments::ChainEntry &bucket, uint32_t *prims, unsigned words);
/* the displayed buffer copied into the one being drawn (GP0 80h): the frozen picture; -> words used */
unsigned drawFrozen(psyqo::Fragments::ChainEntry &bucket, uint32_t *prims, unsigned words, unsigned parity);
}
