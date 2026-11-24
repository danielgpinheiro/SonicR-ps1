/* P08 WP5: the race HUD (render/hud.cpp); the per-frame layout is game/hud.c. */
#pragma once
#include <stdint.h>

#include "game/hud.h"
#include "psyqo/fragments.hh"

namespace sr {
/* g_srHudQuads (far to near) into one ordering-table bucket, drawn in that order; -> words used */
unsigned drawHud(psyqo::Fragments::ChainEntry &bucket, uint32_t *prims, unsigned words);
/* the words drawHud takes for this frame's quads (call after sr_hudFrame) */
unsigned hudWords();
}
