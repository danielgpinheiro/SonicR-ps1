/*
 * P08 WP4: the race objects on the console, from the game's state (the scene, main stack; nothing written that the
 * game reads). Rings: render_track_sdl.c draws, after every track object (culled or not), the ring sub-entries of
 * the objects in mode 0 outside time attack and tag, each through RenderHiddenSubEntry (render_hidden_obj.c): a
 * billboard of +-12 world units, culled behind the eye, past the far distance and off screen, frame g_ringAnimFrame
 * of the 16 in the top row of MISC00. The fog fade is left out (the console's far cut is nearer, 60 %).
 */
#include "game/objects.h"
#include "sonicr_types.h"
#include "sonicr_globals.h"

#define BILLBOARD_HALF 12

int sr_ringsFrame(struct SrRing *out, int max, int farDepth8)
{
    int n = 0;
    if (!g_objectStructArray || !g_ringSpawnArray || g_raceType == RACE_TIMEATTACK || g_raceSubMode == SUBMODE_TAG)
        return 0;
    const int *obj = (const int *)g_objectStructArray;
    for (int k = 0; k < g_totalObjects; k++, obj += 17) {
        if (*(const short *)((const char *)obj + 0x2E) != 0) continue;
        const unsigned cnt = *(const unsigned short *)((const char *)obj + 0x36);
        if (!cnt) continue;
        const unsigned first = *(const unsigned short *)((const char *)obj + 0x34);
        const int *e = g_ringSpawnArray + first * 4;
        for (unsigned r = 0; r < cnt; r++, e += 4) {
            if (e[3] != 0) continue;
            const int dx = e[0] - g_camIntX, dz = e[1] - g_camIntY, dy = e[2] - g_camIntZ;
            const int cz = (int)(((long long)g_viewMtx02 * dx + (long long)g_viewMtx12 * dz + (long long)g_viewMtx22 * dy) >> 12);
            if (cz < 1 || cz > farDepth8) continue;
            const int cx = (int)(((long long)g_viewMtx00 * dx + (long long)g_viewMtx10 * dz + (long long)g_viewMtx20 * dy) >> 12);
            const int cy = (int)(((long long)g_viewMtx01 * dx + (long long)g_viewMtx11 * dz + (long long)g_viewMtx21 * dy) >> 12);
            /* 320 x 240: the game's 640 x 480 projection halved (H 256, as the world) */
            const int x0 = 160 + (256 * (cx - BILLBOARD_HALF)) / cz, x1 = 160 + (256 * (cx + BILLBOARD_HALF)) / cz;
            const int y0 = 120 - (256 * (cy + BILLBOARD_HALF)) / cz, y1 = 120 - (256 * (cy - BILLBOARD_HALF)) / cz;
            if (x0 > 319 || x1 < 0 || y0 > 239 || y1 < 0) continue;
            if (x1 - x0 > 1023 || y1 - y0 > 511) continue;
            if (n == max) return n;
            struct SrRing *o = &out[n++];
            o->x0 = (int16_t)x0, o->y0 = (int16_t)y0, o->x1 = (int16_t)x1, o->y1 = (int16_t)y1;
            o->depth = cz;
        }
    }
    return n;
}

int sr_ringFrame(void) { return g_ringAnimFrame & 15; }
