/* P09 WP4: env-mapped models on the console (render/envmap.cpp; docs/ps1/look.md §4). */
#pragma once
#include <stdint.h>

#include <psyqo/fragments.hh>

#include "game/envmap.h"

namespace sr {

/* The demos' rotating "R" (game/envmap.h g_srEnvR), linked into `front` (call after drawHud: drawn before the HUD)
 * as Gouraud-textured triangles from the HUD atlas's env map, far to near. Nothing when the game did not draw it.
 * -> words used. */
unsigned drawEnvR(psyqo::Fragments::ChainEntry &front, uint32_t *prims, unsigned words);

/* The env map a call samples: its page and CLUT words, the map's top-left texel in the page, the shift from the
 * game's 128-texel map (1: held at half size) and the held size. */
struct EnvTex {
    uint16_t tpage, clut;
    uint8_t au, av, shift;
    uint8_t size; /* 64 or 128 */
};

/* P11: any RenderEnvMappedModel3D call of model 0 (the title's logo "R"), as drawEnvR. -> words used. */
unsigned drawEnvModel(const SrEnvCall &c, const EnvTex &tx, psyqo::Fragments::ChainEntry &front, uint32_t *prims,
                      unsigned words);

}  // namespace sr
