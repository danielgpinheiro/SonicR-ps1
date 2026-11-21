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
#include "game/front.h"
#include "sonicr_types.h"

extern int g_timeOfDay, g_weatherType;

static const uint8_t *s_pack;
static uint32_t s_generation; /* course loads so far: the renderer binds again after each (draw_frame.cpp) */
static uint32_t s_keyMask[SR_KEYM_BYTES / 4];
static int s_keyValid;
static struct SrSkyStats s_sky;
static int s_tinted; /* sr_courseTint ran on this pack */
#ifdef SONICR_ORACLE
volatile uint32_t g_srTintLines;
#endif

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
    sr_frontRaceLoad(); /* P11: the race's pages follow (game/front.c) */
    uint8_t *arena = sr_consoleCourseArena(&room);
    s_pack = NULL;
    /* P08: the texture and sky packs first, through the same arena, into VRAM (loadTextures); then the course */
    loadTextures(course, arena, room);
    snprintf(path, sizeof(path), "CRS%d.PAK", course);
    readPack(path, SRPK_KIND_COURSE, arena, room);
    s_pack = arena;
    s_tinted = 0;
    s_generation++;
    return s_pack;
}

/* One 15-bit colour (the file's byte >> 3 per channel, srconv rgb15) through TintTrackGourauds: the game stores a
 * byte b as b * 0x2000 + 0x1000 and adds s * 0x2000 + 0x1000, i.e. b + s + 1, clamped to 0..255 (ClampColor13). The
 * PC then draws texel + colour - 1/2 (ADD_SIGNED); the GPU modulates, texel x colour / 128, so the result is the GPU
 * colour itself: 128 = the texel as it is in both (look.md), up to 2x. Stored as that colour >> 3 (the world expands
 * << 3). */
static uint16_t tintColour(uint16_t w, const int *add)
{
    uint16_t out = 0;
    for (int k = 0; k < 3; k++) {
        int b = (int)((w >> (5 * k)) & 31) * 8 + 4 + add[k]; /* the byte the pack kept, mid-step */
        b = b < 0 ? 0 : b > 255 ? 255 : b;
        out |= (uint16_t)(b >> 3) << (5 * k);
    }
    return out;
}

/* P09 WP1: the game's TintTrackGourauds (model_load.c) on the course pack, once per load: every track and decoration
 * vertex colour and every strip face's flat colour. The ground grid is not a gouraud model (the PC draws it with
 * MODULATE in 0xE0: texel x 0.88), so its colour becomes the GPU's 112 in the same << 3 expansion. */
/* P11: the add the last course tint used per channel (the results' decoration takes it: front.c resultsLoad) */
static int s_tintRGB[3] = {0x80, 0x80, 0x80};
void sr_courseTintAdd(int add[3])
{
    const int r = s_tintRGB[0], g = s_tintRGB[1], b = s_tintRGB[2];
    for (int k = 0; k < 3; k++) add[k] = ((r | g | b) ? (s_tintRGB[k] - 0x80) / 8 : 0) + 0x1D + 1;
}

void sr_courseTint(int tintR, int tintG, int tintB)
{
    if (!s_pack) {
        sr_frontSceneTint(tintR, tintG, tintB); /* P11: the menu scene (OPTION3 / TITLES3) instead of a course */
        return;
    }
    if (s_tinted) return;
    s_tinted = 1;
    s_tintRGB[0] = tintR, s_tintRGB[1] = tintG, s_tintRGB[2] = tintB;
#ifdef SONICR_ORACLE
    const uint16_t h0 = *(volatile uint16_t *)0xBF801110; /* root counter 1: horizontal blanks (psyqo's mode) */
#endif
    const int t[3] = {tintR, tintG, tintB};
    int add[3];
    for (int k = 0; k < 3; k++) add[k] = ((tintR | tintG | tintB) ? (t[k] - 0x80) / 8 : 0) + 0x1D + 1;
    uint32_t n = 0;
    struct SrVertex *v = (struct SrVertex *)sr_courseSection(SR_SEC('P', 'V', 'T', 'X'), &n);
    for (uint32_t i = 0; v && i < n / sizeof(*v); i++) v[i].rgb = tintColour(v[i].rgb, add);
    v = (struct SrVertex *)sr_courseSection(SR_SEC('D', 'V', 'T', 'X'), &n);
    for (uint32_t i = 0; v && i < n / sizeof(*v); i++) v[i].rgb = tintColour(v[i].rgb, add);
    struct SrStripFace *f = (struct SrStripFace *)sr_courseSection(SR_SEC('P', 'F', 'A', 'C'), &n);
    for (uint32_t i = 0; f && i < n / sizeof(*f); i++)
        if (f[i].flags & 0x80) f[i].flat = tintColour(f[i].flat, add);
    struct SrGridInfo *g = (struct SrGridInfo *)sr_courseSection(SR_SEC('G', 'R', 'I', 'D'), &n);
    if (g && n >= sizeof(*g)) g->rgb = (uint16_t)(14u | 14u << 5 | 14u << 10);
#ifdef SONICR_ORACLE
    g_srTintLines = (uint16_t)(*(volatile uint16_t *)0xBF801110 - h0); /* gametest: the pass's cost, scanlines */
#endif
}

/* P11: the front end takes the course arena between races (game/front.c); the next race loads its course again */
void sr_courseDrop(void)
{
    s_pack = NULL;
    s_generation++;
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

/* P08: the shared sets (racer pages, srconv chars) once: no course page or CLUT overlaps them (tex.py). P11: the
 * front end's pages and menu scene overwrite ICON00 and MISC00 / MISC01 (docs/ps1/ui-layout.md): then again. */
static int s_shared;
void sr_courseSharedLost(void) { s_shared = 0; }
extern int g_srUiLang; /* P11 WP6: game/front.c */

static void loadTextures(int course, uint8_t *arena, uint32_t room)
{
    char path[16];
    uint32_t size;
    s_keyValid = 0;
    if (!s_shared) {
        readPack("CHR/SHR.PAK", SRPK_KIND_TEX, arena, room);
        const struct SrTexInfo *si = (const struct SrTexInfo *)sr_packSection(arena, SRPK_ID('I', 'N', 'F', 'O'), &size);
        const struct SrRect *sr = (const struct SrRect *)sr_packSection(arena, SRPK_ID('R', 'E', 'C', 'T'), &size);
        if (!si || !sr) stopWith("no rectangles:", "CHR/SHR.PAK", SR_PK_COUNTS);
        for (unsigned i = 0; i < si->nrects; i++) uploadRect(arena, sr[i].x, sr[i].y, sr[i].w, sr[i].h, sr[i].offset);
        if (g_srUiLang) { /* P11 WP6: the race's ICON00 (banners, placings, pause box) in the language: ICN<n>.PAK */
            snprintf(path, sizeof(path), "CHR/ICN%d.PAK", g_srUiLang);
            readPack(path, SRPK_KIND_TEX, arena, room);
            si = (const struct SrTexInfo *)sr_packSection(arena, SRPK_ID('I', 'N', 'F', 'O'), &size);
            sr = (const struct SrRect *)sr_packSection(arena, SRPK_ID('R', 'E', 'C', 'T'), &size);
            if (!si || !sr) stopWith("no rectangles:", path, SR_PK_COUNTS);
            for (unsigned i = 0; i < si->nrects; i++) uploadRect(arena, sr[i].x, sr[i].y, sr[i].w, sr[i].h, sr[i].offset);
        }
        s_shared = 1;
        sr_frontPlayersInVram();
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
