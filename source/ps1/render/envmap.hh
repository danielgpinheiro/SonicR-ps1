/* P09 WP4: env-mapped models on the console (render/envmap.cpp; docs/ps1/look.md §4). */
#pragma once
#include <stdint.h>

#include <psyqo/fragments.hh>

namespace sr {

/* The demos' rotating "R" (game/envmap.h g_srEnvR), linked into `front` (call after drawHud: drawn before the HUD)
 * as Gouraud-textured triangles from the HUD atlas's env map, far to near. Nothing when the game did not draw it.
 * -> words used. */
unsigned drawEnvR(psyqo::Fragments::ChainEntry &front, uint32_t *prims, unsigned words);

}  // namespace sr
