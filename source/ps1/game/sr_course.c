/*
 * The console's course pack reader (P07 WP1/WP3): pack_twin.c's logic on the console's stdio (the CD device) and the
 * course arena. The course pack is read whole into the arena and checked (sr_packCheck); the texture pack is
 * read before it through the same arena and checked, its texels uploaded to VRAM (P08), and only its ground key mask
 * (KEYM, 15 KiB) is kept; the course's sky pack likewise, keeping its colours for the renderer.
 */
#include <stdio.h>
#include <string.h>

#include "sr_pack.h"
#include "pack_core.h"
#include "game/sr_console.h"
#include "sonicr_types.h"

extern int g_timeOfDay, g_weatherType;

static const uint8_t *s_pack;
static uint32_t s_generation; /* course loads so far: the renderer binds again after each (draw_frame.cpp) */
static uint32_t s_keyMask[SR_KEYM_BYTES / 4];
static int s_keyValid;
static struct SrSkyStats s_sky;

static void stopWith(const char *what, const char *path, unsigned code)
{
    static char msg[96];
    snprintf(msg, sizeof(msg), "%s %s (%u)", what, path, code);
    sr_consoleStop(msg);
}

/* A pack read whole into the course arena and checked (sr_packCheck). */
static uint32_t readPack(const char *path, uint32_t kind, uint8_t *arena, uint32_t room)
{
    FILE *fp = fopen(path, "rb");
    if (!fp) stopWith("no", path, SR_PK_ABSENT);
    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (size <= 0 || (uint32_t)size > room) stopWith("course arena too small for", path, SR_PK_ROOM);
    if (fread(arena, 1, (size_t)size, fp) != (size_t)size) stopWith("read failed:", path, SR_PK_READ);
    fclose(fp);
    uint32_t st = sr_packCheck(arena, (uint32_t)size, kind);
    if (st != SR_PK_OK) stopWith("check failed:", path, st);
    return (uint32_t)size;
}

static void loadTextures(int course, uint8_t *arena, uint32_t room);

const uint8_t *sr_courseLoad(int course)
{
    char path[16];
    uint32_t room = 0;
    uint8_t *arena = sr_consoleCourseArena(&room);
    s_pack = NULL;
    /* P08: the texture and sky packs first, through the same arena, into VRAM (loadTextures); then the course */
    loadTextures(course, arena, room);
    snprintf(path, sizeof(path), "CRS%d.PAK", course);
    readPack(path, SRPK_KIND_COURSE, arena, room);
    s_pack = arena;
    s_generation++;
    return s_pack;
}

const uint8_t *sr_coursePack(uint32_t *generation)
{
    if (generation) *generation = s_generation;
    return s_pack;
}

const uint8_t *sr_courseSection(uint32_t id, uint32_t *size)
{
    if (!s_pack) {
        if (size) *size = 0;
        return NULL;
    }
    return sr_packSection(s_pack, id, size);
}



/* P08: the course's texture pack and sky into VRAM. Each pack is read whole into the course arena (the course pack
 * comes after), checked, and its rectangles uploaded once the read is over: a GPU upload never overlaps a CD read
 * (one large read per pack, and the GPU and CD transfers never interleave). The ground key mask (KEYM, 15 KiB) and the sky's colours stay; the rest of the arena is reused. */
static void uploadRect(const uint8_t *pack, uint32_t x, uint32_t y, uint32_t w, uint32_t h, uint32_t offset)
{
    sr_consoleVramUpload(pack + offset, (int)x, (int)y, (int)w, (int)h);
}

void sr_courseKeyLoad(int course, int snow)
{
    (void)course; (void)snow; /* done by sr_courseLoad (loadTextures), before the course pack */
}

static void loadTextures(int course, uint8_t *arena, uint32_t room)
{
    char path[16];
    uint32_t size;
    s_keyValid = 0;
    /* P08: the shared sets (racer pages, srconv chars) once: no course page or CLUT overlaps them (tex.py) */
    static int s_shared;
    if (!s_shared) {
        readPack("CHR/SHR.PAK", SRPK_KIND_TEX, arena, room);
        const struct SrTexInfo *si = (const struct SrTexInfo *)sr_packSection(arena, SRPK_ID('I', 'N', 'F', 'O'), &size);
        const struct SrRect *sr = (const struct SrRect *)sr_packSection(arena, SRPK_ID('R', 'E', 'C', 'T'), &size);
        if (!si || !sr) stopWith("no rectangles:", "CHR/SHR.PAK", SR_PK_COUNTS);
        for (unsigned i = 0; i < si->nrects; i++) uploadRect(arena, sr[i].x, sr[i].y, sr[i].w, sr[i].h, sr[i].offset);
        s_shared = 1;
    }
    snprintf(path, sizeof(path), "TEX%d%c.PAK", course, course != 5 && g_weatherType == WEATHER_SNOW ? 'S' : 'N');
    readPack(path, SRPK_KIND_TEX, arena, room);
    const struct SrTexInfo *info = (const struct SrTexInfo *)sr_packSection(arena, SRPK_ID('I', 'N', 'F', 'O'), &size);
    const struct SrRect *r = (const struct SrRect *)sr_packSection(arena, SRPK_ID('R', 'E', 'C', 'T'), &size);
    if (!info || !r) stopWith("no rectangles:", path, SR_PK_COUNTS);
    for (unsigned i = 0; i < info->nrects; i++) uploadRect(arena, r[i].x, r[i].y, r[i].w, r[i].h, r[i].offset);
    const uint8_t *key = sr_packSection(arena, SRPK_ID('K', 'E', 'Y', 'M'), &size);
    if (course != 5) { /* Radiant Emerald: no ground tiles, no key mask */
        if (!key || size != SR_KEYM_BYTES) stopWith("no ground key mask:", path, SR_PK_COUNTS);
        memcpy(s_keyMask, key, SR_KEYM_BYTES);
        s_keyValid = 1;
    }
    /* the sky the game's PickParallaxPath picks (track_per_level.c): day, night, or the sunrise / sunset image */
    memset(&s_sky, 0, sizeof(s_sky));
    const char tod = course == 5 ? 'D' : g_timeOfDay == TOD_DAY ? 'D' : g_timeOfDay == TOD_NIGHT ? 'N' : 'X';
    const char wx = course == 5 ? 'C' : g_weatherType == WEATHER_RAIN ? 'R' : g_weatherType == WEATHER_SNOW ? 'S' : 'C';
    snprintf(path, sizeof(path), "SKY/SKY%d%c%c.PAK", course, tod, wx);
    readPack(path, SRPK_KIND_SKY, arena, room);
    const struct SrSkyInfo *sk = (const struct SrSkyInfo *)sr_packSection(arena, SRPK_ID('I', 'N', 'F', 'O'), &size);
    const uint8_t *pix = sr_packSection(arena, SRPK_ID('P', 'I', 'X', 'L'), &size);
    if (!sk || !pix || size < 65536 + 512) stopWith("bad sky:", path, SR_PK_COUNTS);
    sr_consoleVramUpload(pix, sk->x, sk->y, 128, 256);
    sr_consoleVramUpload(pix + 65536, sk->clut_x, sk->clut_y, 256, 1);
    s_sky.x = sk->x, s_sky.y = sk->y, s_sky.clut_x = sk->clut_x, s_sky.clut_y = sk->clut_y;
    s_sky.texel0 = pix[0];
    memcpy(s_sky.clut, pix + 65536, 512);
    for (uint32_t t = 0; t < 65536; t += 4) s_sky.hist[pix[t]]++;
    s_sky.valid = 1;
}

const struct SrSkyStats *sr_courseSky(void) { return s_sky.valid ? &s_sky : NULL; }

const uint32_t *sr_courseKeyMask(void) { return s_keyValid ? s_keyMask : NULL; }

void sr_poolOverflow(const char *pool, int need, int capacity)
{
    static char msg[96];
    snprintf(msg, sizeof(msg), "store full: %s %d > %d", pool, need, capacity);
    sr_consoleStop(msg);
}
