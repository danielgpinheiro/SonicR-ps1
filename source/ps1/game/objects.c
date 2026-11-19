/*
 * P08 WP4: the race objects on the console, from the game's state (the scene, main stack; nothing written that the
 * game reads), as screen-space billboards (render/objects.cpp draws them):
 *   - rings: render_track_sdl.c draws, after every track object (culled or not), the ring sub-entries of the
 *     objects in mode 0 outside time attack and tag, each through RenderHiddenSubEntry (render_hidden_obj.c): +-12
 *     world units, culled behind the eye, past the far distance and off screen, frame g_ringAnimFrame of the 16 in
 *     MISC00's top row;
 *   - ring chasers (DrawItemBoxD3D, hud_full.c): the 32 rings flying to a racer, the same billboard;
 *   - collect effects (DrawCollectEffectsD3D): 64 entries, their own size and animated UVs; alpha flag 0x10 = half,
 *     0x20 = additive (the sparkles), the rest opaque. Effects on another page than MISC00 / MISC01 are counted, not drawn.
 * The fog fade is left out (the console's far cut is nearer, 60 %).
 */
#include "game/objects.h"
#include "sonicr_types.h"
#include "sonicr_globals.h"
#include "collect_effect.h"

#define BILLBOARD_HALF 12

/* camera space of a game position (x, y, z as the game's billboards pass them) -> 0 when culled */
static int project(int x, int y, int z, int half, int farDepth8, struct SrBill *o)
{
    const int dx = x - g_camIntX, dz = y - g_camIntY, dy = z - g_camIntZ;
    const int cz = (int)(((long long)g_viewMtx02 * dx + (long long)g_viewMtx12 * dz + (long long)g_viewMtx22 * dy) >> 12);
    if (cz < 1 || cz > farDepth8) return 0;
    const int cx = (int)(((long long)g_viewMtx00 * dx + (long long)g_viewMtx10 * dz + (long long)g_viewMtx20 * dy) >> 12);
    const int cy = (int)(((long long)g_viewMtx01 * dx + (long long)g_viewMtx11 * dz + (long long)g_viewMtx21 * dy) >> 12);
    /* 320 x 240: the game's 640 x 480 projection halved (H 256, as the world) */
    const int x0 = 160 + (256 * (cx - half)) / cz, x1 = 160 + (256 * (cx + half)) / cz;
    const int y0 = 120 - (256 * (cy + half)) / cz, y1 = 120 - (256 * (cy - half)) / cz;
    if (x0 > 319 || x1 < 0 || y0 > 239 || y1 < 0) return 0;
    if (x1 - x0 > 1023 || y1 - y0 > 511) return 0;
    o->x0 = (int16_t)x0, o->y0 = (int16_t)y0, o->x1 = (int16_t)x1, o->y1 = (int16_t)y1;
    o->depth = cz;
    return 1;
}

static void ringUV(struct SrBill *o)
{
    const int f = g_ringAnimFrame & 15;
    o->u0 = (uint8_t)(f * 16), o->u1 = (uint8_t)(f * 16 + 15), o->v0 = 0, o->v1 = 15;
    o->page = SR_PAGE_MISC00, o->blend = SR_BLEND_NONE;
}

int sr_objectsFrame(struct SrBill *out, int max, int farDepth8, struct SrObjStats *st)
{
    int n = 0;
    st->rings = st->chasers = st->effects = st->effectsOtherPage = 0;
    /* rings */
    if (g_objectStructArray && g_ringSpawnArray && g_raceType != RACE_TIMEATTACK && g_raceSubMode != SUBMODE_TAG) {
        const int *obj = (const int *)g_objectStructArray;
        for (int k = 0; k < g_totalObjects; k++, obj += 17) {
            if (*(const short *)((const char *)obj + 0x2E) != 0) continue;
            const unsigned cnt = *(const unsigned short *)((const char *)obj + 0x36);
            if (!cnt) continue;
            const unsigned first = *(const unsigned short *)((const char *)obj + 0x34);
            const int *e = g_ringSpawnArray + first * 4;
            for (unsigned r = 0; r < cnt && n < max; r++, e += 4) {
                if (e[3] != 0 || !project(e[0], e[1], e[2], BILLBOARD_HALF, farDepth8, &out[n])) continue;
                ringUV(&out[n++]);
                st->rings++;
            }
        }
    }
    /* ring chasers */
    const char *p = (const char *)g_ringChaseArray;
    for (int i = 0; i < 32 && n < max; i++, p += 0x20) {
        if (*(const int *)(p + 0x18) == 0) continue;
        if (!project(*(const int *)p >> 8, (-*(const int *)(p + 4)) >> 8, *(const int *)(p + 8) >> 8, BILLBOARD_HALF,
                     farDepth8, &out[n]))
            continue;
        ringUV(&out[n++]);
        st->chasers++;
    }
    /* collect effects */
    const CollectEffect *e = g_collectEffectBuf;
    for (int i = 0; i < COLLECT_EFFECT_COUNT && n < max; i++, e++) {
        if (e->lifetime == 0) continue;
        struct SrBill *o = &out[n];
        if (!project(e->posX >> 8, (-e->posY) >> 8, e->posZ >> 8, e->billboardSize, farDepth8, o)) continue;
        if (o->depth - 0x48 < 1) continue; /* the game's depth bias (adjZ) */
        /* the particle pages (sonicr_globals.h): 1 = MISC00 (g_tpageCharBase), 2 = MISC01 (g_tpagePlayfield2) */
        int page;
        if (e->tpage == (unsigned char)g_tpageCharBase) page = SR_PAGE_MISC00;
        else if (e->tpage == (unsigned char)g_tpagePlayfield2) page = SR_PAGE_MISC01;
        else {
            st->effectsOtherPage++;
            continue;
        }
        const int frame = e->animDiv ? e->timer / e->animDiv : 0;
        const int u = e->uvBaseX + frame * e->uvSpan, v = e->uvBaseY, s = e->uvSpan;
        if (s <= 0 || u + s > 256 || v + s > 256) continue;
        o->u0 = (uint8_t)u, o->u1 = (uint8_t)(u + s - 1), o->v0 = (uint8_t)v, o->v1 = (uint8_t)(v + s - 1);
        o->page = (uint8_t)page;
        const unsigned char a = (unsigned char)e->halfW;
        o->blend = (a & 0x20) ? SR_BLEND_ADD : (a & 0x10) ? SR_BLEND_HALF : SR_BLEND_NONE;
        o->depth -= 0x48; /* drawn in front of the model it belongs to */
        n++;
        st->effects++;
    }
    return n;
}
