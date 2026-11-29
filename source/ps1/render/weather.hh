/* P09 WP2: the weather's drawing on the console that is not a billboard (render/weather.cpp). */
#pragma once
#include <stdint.h>

#include <psyqo/fragments.hh>

namespace sr {

/* The lightning flash on the world (race_timing.c LightningStrike / StepColorTintEffect, while g_colorTintEnable):
 * the PC adds g_colorTint to every track vertex colour and racer drawn ADD_SIGNED (texel + colour - 1/2), i.e.
 * texel + k on the screen; the sky and the water's reflection (MODULATE, untinted) stay. Here: the backdrop's bucket
 * (ot[buckets - 1], World::draw keeps it for the backdrop alone) is drawn with the mask bit set, everything after it
 * clears it again, and one additive full-screen rectangle of (k, k, k) checks the mask: texel + k wherever the world
 * or a racer drew. `front` is linked just before the HUD (call after drawHud linked it). Nothing is linked without a
 * flash. -> words used. */
unsigned drawWorldFlash(psyqo::Fragments::ChainEntry *ot, unsigned buckets, psyqo::Fragments::ChainEntry &front,
                        uint32_t *prims, unsigned words, int x0 = 0, int y0 = 0, int w = 320, int h = 240);

}  // namespace sr
