/*
 * P11 WP2: the front end's 2D layer on the console, the game's side (on its fiber). docs/ps1/ui-layout.md.
 *
 * Pages. LoadTPageRGB (texture.c's no-draw branch -> hud.c sr_tpageLoaded -> here) names a page file; a page of
 * gen/srui.h's table is streamed from UI.PAK / UI_<LANG>.PAK into its VRAM home, unless that home still holds it.
 * The race's own pages (the HUD's ICON00 / ICON01 / MISC00, the course's) are not front pages: from the course load
 * (sr_frontRaceLoad) until a front-only page is named again, nothing is uploaded here. The menu scene's atlas
 * (FRTEX.PAK) comes with OPTION00, the page only InitOptionStuff loads.
 *
 * Frames. The screens' drawing calls (DrawTexturedQuad through hud.c, the iris, the waving background, the logos'
 * picture) add primitives to a list; the game's present (FlipD3D) sorts it far to near (the game's depth test, call
 * order among equals) into g_srFront, which the scene draws (render/front.cpp) on every frame that is not a race
 * frame. A VRAM upload since the last present freezes the picture (g_srFrontFrozen): the scene shows the displayed
 * frame again until the next present, so a screen change never shows half-loaded pages.
 */
#include <stdio.h>
#include <string.h>

#include "game/front.h"
#include "game/sr_console.h"
#include "platform/cdstat.h"
#include "platform/debug_overlay.h"
#include "pack_core.h"
#include "sr_pack.h"
#include "gen/srui.h"
#include "game/envmap.h"
#include "psyqo/alloc.h"
#include "sonicr_types.h"
#include "sonicr_globals.h"
#include "sonicr_functions.h"
#include "r_types.h"
#include "r_state.h"

struct SrFrontPrim *g_srFront;
uint8_t *g_srFrontOrder;
int g_srFrontCount;
volatile int g_srFrontBuilding;
volatile uint32_t g_srFrontFrozen;
volatile uint32_t g_srFrontStats[6];
uint16_t *g_srFrontZ;
struct SrFrontModel *g_srFrontModels;
int g_srFrontModelCount;
volatile int g_srFrontModelsBuilding;
uint8_t *g_srFront3d;
int g_srUiLang;

/* one list: the screens add to it after the present, which happens just before the fiber yields at the frame's end
 * (WaitForFrameCap); a yield in the middle of a frame (a file wait) leaves g_srFrontBuilding set, and the scene shows
 * the frozen picture until the next present */
static uint32_t *s_key;

/* ---- pages ---- */

static uint8_t s_front[64];             /* game tpage -> kSrUiPages index + 1 */
static uint8_t s_inVram[SRUI_PAGES];    /* the page's texels and CLUT are in its home (localised: in s_vramLang) */
static uint8_t s_vramLang[SRUI_PAGES];
static uint8_t s_sceneInVram;           /* FRTEX.PAK's atlas and CLUT rows */
struct SrEnvCall g_srFrontEnv;
uint16_t g_srFrontEnvTex[2];
struct SrFrontLogo g_srFrontLogo;
struct SrRacerDraw *g_srFrontPodium;
int g_srFrontPodiumCount;
volatile int g_srFrontPodiumBuilding;
int32_t g_srFrontPodiumProj[3];
static int8_t s_podC[SR_FRONT_PODIUMS];   /* each podium's model (re-pointed at the present: a load moves the block) */
static uint8_t s_podRow[SR_FRONT_PODIUMS]; /* and its lighting row */
static struct SrFrontLogo s_logoBuild;
static struct SrEnvCall s_envBuild;      /* the title's "R" of the frame being built (sr_frontEnvModel) */
static int s_envPage = -1;               /* EMSONICR's index while it is the title's env map (sr_frontSubRect) */
static int s_trophyPage = -1;            /* NO<place>'s index while it is the results' trophy env map */
static int s_envBuildPage = -1;          /* the env map of the call being built */
static uint8_t s_raceLoad;              /* a course load started and no front-only page was named since */
static int s_picture = -1, s_pictureBase = -1;

static void stopWith(const char *what, const char *path)
{
    static char msg[96];
    snprintf(msg, sizeof(msg), "front: %s %s", what, path);
    sr_consoleStop(msg);
}

static int overlaps(int ax, int ay, int aw, int ah, int bx, int by, int bw, int bh)
{
    return ax < bx + bw && bx < ax + aw && ay < by + bh && by < ay + ah;
}

static void clutRect(const struct SrUiPage *p, int *x, int *y, int *w)
{
    *x = (p->clut & 63) * 16, *y = p->clut >> 6;
    *w = (p->tpage >> 7 & 3) == 0 ? 16 : 256;
}

extern void sr_courseSharedLost(void); /* sr_course.c: the next course load uploads SHR.PAK again */
extern void sr_courseTexAnimOff(void); /* sr_course.c: no texture animation copies over the front end's pages */

/* a VRAM rectangle is about to change: every page in it (texels or CLUT) is gone, and the race's shared pages
 * (SHR.PAK: ICON00 at 832..959, MISC00 / MISC01 from 576 in row 256) go too */
static void invalidate(int x, int y, int w, int h)
{
    sr_courseTexAnimOff();
    for (int i = 0; i < SRUI_PAGES; i++) {
        const struct SrUiPage *p = &kSrUiPages[i];
        int cx, cy, cw;
        clutRect(p, &cx, &cy, &cw);
        if (overlaps(x, y, w, h, p->x, p->y, p->w, p->h) ||
            (p->kind != SRUI_KIND_PICTURE && overlaps(x, y, w, h, cx, cy, cw, 1)))
            s_inVram[i] = 0;
    }
    if (overlaps(x, y, w, h, SRUI_SCENE_X, SRUI_SCENE_Y, 64 * SRUI_SCENE_SLOTS, 256) || overlaps(x, y, w, h, 0, 240, 320, 16))
        s_sceneInVram = 0;
    if (overlaps(x, y, w, h, 832, 0, 128, 256) || overlaps(x, y, w, h, 576, 256, 384, 256)) sr_courseSharedLost();
}

static void upload(const void *data, int x, int y, int w, int h)
{
    sr_consoleVramUpload(data, x, y, w, h); /* freezes the shown menu frame (game_glue.cpp) */
}

/* One texture pack (KIND_TEX) at `base` in an open file, streamed through `buf` (room bytes): the header, section
 * table, INFO and RECT in one read, then each rectangle in whole rows, the bytes between them and the padding read
 * too, for the CRC (checked at the end, as sr_packCheck does: the crc field read as zero). Rectangles in VRAM are
 * invalidated first. Only the first `upTo` rectangles are uploaded (SHR.PAK's racer pages); the rest are read for the
 * CRC. */
static const char *streamTexOnce(FILE *fp, long base, uint32_t size, uint8_t *buf, uint32_t room, const char *what,
                                  uint32_t upTo)
{
    /* P11 WP7: a pack that fits the buffer is read whole (one straight CD read, the pages' rectangles are small
     * pieces of at most RECT_BYTES that would each be a read through the 4-sector cache), then checked and uploaded
     * from memory */
    if (size <= room && size >= 32) {
        if (fseek(fp, base, SEEK_SET) != 0 || fread(buf, 1, size, fp) != size) return "read failed:";
        const struct SrPackHeader *h = (const struct SrPackHeader *)buf;
        if (memcmp(h->magic, "SRPK", 4) != 0 || h->version != SRPK_VERSION || h->kind != SRPK_KIND_TEX ||
            h->size != size || h->nsec < 3 || h->nsec > SRPK_NSEC_TEX || 32 + 12u * h->nsec > size)
            return "not a texture pack:";
        const struct SrSectionEntry *sec = (const struct SrSectionEntry *)(buf + 32);
        if (memcmp(sec[0].id, "INFO", 4) || memcmp(sec[1].id, "RECT", 4) || memcmp(sec[2].id, "PIXL", 4))
            return "sections:";
        if (sec[0].size != sizeof(struct SrTexInfo) || sec[0].offset + sec[0].size > size ||
            sec[1].offset + sec[1].size > size)
            return "head:";
        static const uint8_t zero[4];
        uint32_t crc = sr_crc32(buf, 16, 0);
        crc = sr_crc32(zero, 4, crc);
        crc = sr_crc32(buf + 20, size - 20, crc);
        if (crc != h->crc) return "CRC:";
        const uint32_t nrects = ((const struct SrTexInfo *)(buf + sec[0].offset))->nrects;
        if (sec[1].size != nrects * sizeof(struct SrRect)) return "rectangles:";
        const struct SrRect *rects = (const struct SrRect *)(buf + sec[1].offset);
        for (uint32_t i = 0; i < nrects && i < upTo; i++) {
            const struct SrRect r = rects[i];
            const uint32_t bytes = 2u * r.w * r.h;
            if (r.offset < sec[2].offset || r.offset + bytes > size || r.w == 0 || r.x + r.w > 1024 || r.y + r.h > 512 ||
                (r.offset & 1))
                return "rectangle:";
            uint8_t *src = buf + r.offset;
            if (r.offset & 2) { /* the GPU DMA reads words: slide the rows 2 bytes down (over bytes already used) */
                memmove(src - 2, src, bytes);
                src -= 2;
            }
            invalidate(r.x, r.y, r.w, r.h);
            upload(src, r.x, r.y, r.w, r.h);
        }
        return NULL;
    }
    if (fseek(fp, base, SEEK_SET) != 0 || fread(buf, 1, 32, fp) != 32) return "read failed:";
    const struct SrPackHeader *h = (const struct SrPackHeader *)buf;
    if (memcmp(h->magic, "SRPK", 4) != 0 || h->version != SRPK_VERSION || h->kind != SRPK_KIND_TEX || h->size != size ||
        h->nsec < 3 || h->nsec > SRPK_NSEC_TEX)
        return "not a texture pack:";
    const uint32_t tableEnd = 32 + 12u * h->nsec;
    if (fread(buf + 32, 1, tableEnd - 32, fp) != tableEnd - 32) return "read failed:";
    const struct SrSectionEntry *sec = (const struct SrSectionEntry *)(buf + 32);
    /* INFO, RECT, PIXL in that order (ui.tex_pack, tex.py): the head is everything before PIXL */
    if (memcmp(sec[0].id, "INFO", 4) || memcmp(sec[1].id, "RECT", 4) || memcmp(sec[2].id, "PIXL", 4))
        return "sections:";
    const uint32_t head = sec[2].offset;
    if (head > room || head < tableEnd || sec[1].offset + sec[1].size > head || sec[0].size != sizeof(struct SrTexInfo))
        return "head:";
    if (fread(buf + tableEnd, 1, head - tableEnd, fp) != head - tableEnd) return "read failed:";
    static const uint8_t zero[4];
    uint32_t crc = sr_crc32(buf, 16, 0);
    crc = sr_crc32(zero, 4, crc);
    crc = sr_crc32(buf + 20, head - 20, crc);
    const uint32_t want = h->crc;
    const struct SrTexInfo *info = (const struct SrTexInfo *)(buf + sec[0].offset);
    const uint32_t nrects = info->nrects;
    if (sec[1].size != nrects * sizeof(struct SrRect)) return "rectangles:";
    /* the rectangle table moves to the end of the buffer: the rows are read over the head */
    const uint32_t tbytes = nrects * sizeof(struct SrRect);
    if (head + tbytes > room) return "rectangles:";
    struct SrRect *rects = (struct SrRect *)(buf + room - tbytes);
    memmove(rects, buf + sec[1].offset, tbytes);
    const uint32_t chunk = room - tbytes;
    uint32_t pos = head;
    for (uint32_t i = 0; i < nrects; i++) {
        const struct SrRect r = rects[i];
        const uint32_t row = 2u * r.w, bytes = row * r.h;
        if (r.offset < pos || r.offset + bytes > size || row == 0 || row > chunk || r.x + r.w > 1024 || r.y + r.h > 512)
            return "rectangle:";
        while (pos < r.offset) { /* the bytes between (alignment): CRC only */
            const uint32_t n = r.offset - pos < chunk ? r.offset - pos : chunk;
            if (fread(buf, 1, n, fp) != n) return "read failed:";
            crc = sr_crc32(buf, n, crc);
            pos += n;
        }
        const int up = i < upTo;
        if (up) invalidate(r.x, r.y, r.w, r.h);
        const uint32_t rows = chunk / row;
        for (uint32_t y = 0; y < r.h; y += rows) {
            const uint32_t n = r.h - y < rows ? r.h - y : rows;
            if (fread(buf, 1, n * row, fp) != n * row) return "read failed:";
            crc = sr_crc32(buf, n * row, crc);
            if (up) upload(buf, r.x, (int)(r.y + y), r.w, (int)n);
            pos += n * row;
        }
    }
    while (pos < size) { /* the sector padding */
        const uint32_t n = size - pos < chunk ? size - pos : chunk;
        if (fread(buf, 1, n, fp) != n) return "read failed:";
        crc = sr_crc32(buf, n, crc);
        pos += n;
    }
    if (crc != want) return "CRC:";
    (void)what;
    return NULL;
}

/* WP-HW1 (plan D69): a pack whose check fails is read again from the disc (the sector cache emptied) before the game
 * stops; a console's late CD interrupt can still spoil a sector the header check cannot see (psx-spx: a pending sector
 * overwritten after about 6 periods) */
static void streamTex(FILE *fp, long base, uint32_t size, uint8_t *buf, uint32_t room, const char *what, uint32_t upTo)
{
    for (int attempt = 0;; attempt++) {
        const char *why = streamTexOnce(fp, base, size, buf, room, what, upTo);
        if (!why) return;
        if (attempt >= 2) stopWith(why, what);
        sr_cdInvalidate();
        g_srCdStat[SRCD_PACKRETRY] = g_srCdStat[SRCD_PACKRETRY] + 1;
    }
}

/* a whole pack read into `at` and checked, read again on a failed check (as streamTex) */
static long readChecked(const char *path, uint8_t *at, uint32_t room, uint32_t kind, const char *tooLarge)
{
    for (int attempt = 0;; attempt++) {
        FILE *fp = fopen(path, "rb");
        if (!fp) stopWith("no", path);
        fseek(fp, 0, SEEK_END);
        const long size = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        if (size <= 0 || (uint32_t)size > room) stopWith(tooLarge, path);
        const int got = fread(at, 1, (size_t)size, fp) == (size_t)size;
        fclose(fp);
        if (got && sr_packCheck(at, (uint32_t)size, kind) == SR_PK_OK) return size;
        if (attempt >= 2) stopWith(got ? "check failed:" : "read failed:", path);
        sr_cdInvalidate();
        g_srCdStat[SRCD_PACKRETRY] = g_srCdStat[SRCD_PACKRETRY] + 1;
    }
}

/* The front end's memory is the course arena (sr_consoleCourseArena): every race setup, a replay's too, loads its
 * course pack again (main.c race_setup -> InitLevel), so between the end of a race and the next course load the
 * arena holds nothing live. The first front-only page after a race claims it (the course pack is dropped); the course
 * load takes it back (sr_frontRaceLoad: the scene shows the frozen picture meanwhile). Layout: the list (primitives,
 * keys, order, buckets), the stream buffer, the tint CLUT, the directories, the models and the scene's transform
 * scratch; from 40 KiB a screen's own scratch (sr_frontScratch); from 64 KiB the scene pack (sr_frontSceneLoad). */
#define STREAM_ROOM 16384u
#define SCRATCH_AT (40u * 1024u)
#define SCENE_AT (64u * 1024u)
#define SCENE_ROOM (128u * 1024u)
#define DIR_MAX 32 /* pages in one UI pack's directory (UI.PAK: 29) */
static struct SrUiEntry (*s_dir)[DIR_MAX]; /* [2][DIR_MAX], in the claimed arena */
static uint8_t s_dirCount[2], s_dirSet[2];
static uint16_t *s_clut;   /* [256], in the claimed arena */
static uint8_t *s_tintBlue; /* [256] */
static uint8_t *s_buf;
static uint32_t s_room;

extern void sr_courseDrop(void); /* sr_course.c */
extern void sr_frontOverlayLost(void); /* ui/overlay.c */

static uint8_t *s_arenaEnd;
static const uint8_t *s_scene; /* the scene pack (FRONT.PAK / TITLE.PAK) in the claimed arena, or null */
static int s_sceneId;          /* 1 FRONT, 2 TITLE, 3 RES<n> (the results) */
static struct SrEnvMesh s_trophy[6]; /* RES<n>.PAK's ENVM: env models 1..6 */
static int s_resAdd[3];              /* the race's tint add (sr_courseTintAdd) */
static char s_resName[12];           /* "RES<n><N|S>" in the scene's place, else "" */
static void resultsLoad(void);
extern void sr_courseTintAdd(int add[3]); /* sr_course.c */

static void claim(void)
{
    if (g_srFront) return;
    uint32_t room = 0;
    uint8_t *a = sr_consoleCourseArena(&room);
    s_arenaEnd = a + room;
    if (!a || room < SCENE_AT + SCENE_ROOM) stopWith("course arena too small for", "the front end");
    sr_courseDrop();
    SR_DBG(sr_dbgVramScene()); /* P12e: the debug overlay's VRAM map: a new scene */
    g_srFront = (struct SrFrontPrim *)a;
    s_key = (uint32_t *)(a + SR_FRONT_PRIMS * sizeof(struct SrFrontPrim));
    g_srFrontZ = (uint16_t *)(s_key + SR_FRONT_PRIMS);
    g_srFrontOrder = (uint8_t *)(g_srFrontZ + SR_FRONT_PRIMS);
    s_buf = g_srFrontOrder + SR_FRONT_PRIMS;
    s_room = STREAM_ROOM;
    s_clut = (uint16_t *)(s_buf + STREAM_ROOM);
    s_tintBlue = (uint8_t *)(s_clut + 256);
    s_dir = (struct SrUiEntry (*)[DIR_MAX])(s_tintBlue + 256);
    g_srFrontModels = (struct SrFrontModel *)(((uintptr_t)(s_dir + 2) + 7) & ~(uintptr_t)7);
    g_srFront3d = (uint8_t *)(g_srFrontModels + SR_FRONT_MODELS);
    g_srFrontPodium = (struct SrRacerDraw *)(((uintptr_t)(g_srFront3d + SR_FRONT_3D_BYTES) + 7) & ~(uintptr_t)7);
    if ((uint8_t *)(g_srFrontPodium + SR_FRONT_PODIUMS) > a + SCRATCH_AT) stopWith("front end's lists past", "40 KiB");
    g_srFrontPodiumCount = 0, g_srFrontPodiumBuilding = 0;
    s_dirCount[0] = s_dirCount[1] = 0; /* read again after a race */
    g_srFrontCount = 0, g_srFrontBuilding = 0, g_srFrontModelCount = 0, g_srFrontModelsBuilding = 0;
    g_srFrontEnv.active = 0, s_envBuild.active = 0, s_envPage = -1, s_trophyPage = -1;
    g_srFrontLogo.active = 0, s_logoBuild.active = 0;
}

/* zeroed scratch for a screen's own arrays, after the front end's (CreditsScreen: the glyph list and font tables);
 * valid until the next course load */
void *sr_frontScratch(unsigned int bytes)
{
    claim();
    uint8_t *p = (uint8_t *)g_srFront + SCRATCH_AT;
    if (bytes > SCENE_AT - SCRATCH_AT) stopWith("course arena too small for", "a screen's scratch");
    memset(p, 0, bytes);
    return p;
}

static void bufGet(const char *what)
{
    claim();
    (void)what;
}

static void bufPut(void) {}

/* P11 WP7: the stream buffer for the texture packs. Past the overlay's code (front.ld: from 192 KiB, about 79 KiB)
 * the claimed arena is free, so the packs stream through all of it: each piece is one read through the CD's 4-sector
 * cache plus one straight read, and the per-read seek and pause dominate (UI.PAK: 78 reads of 4 sectors at a cold
 * boot with the 16 KiB buffer). The lists' 16 KiB buffer stays the fallback. */
extern uint8_t __sr_front_end[]; /* front.ld */
static uint8_t *streamBuf(uint32_t *room)
{
    uint8_t *const b = (uint8_t *)(((uintptr_t)__sr_front_end + 2047) & ~(uintptr_t)2047);
    if (s_arenaEnd && b + 4 * STREAM_ROOM <= s_arenaEnd) {
        *room = (uint32_t)(s_arenaEnd - b);
        return b;
    }
    *room = s_room;
    return s_buf;
}

/* the directory of UI.PAK (slot 0) and of the language's UI_<LANG>.PAK (slot 1): read and checked when first
 * needed (set = 0 for UI.PAK, 1 + language) */

static const struct SrUiEntry *dirEntry(int set, int page, char *path, size_t pathSize)
{
    if (set == 0) snprintf(path, pathSize, "UI/UI.PAK");
    else snprintf(path, pathSize, "UI/UI_%s.PAK", kSrUiLang[set - 1]);
    const int slot = set ? 1 : 0;
    if (!s_dirCount[slot] || s_dirSet[slot] != set) {
        bufGet(path);
        uint8_t *buf = s_buf;
        for (int attempt = 0;; attempt++) { /* WP-HW1: read again on a failed check (streamTex) */
            FILE *fp = fopen(path, "rb");
            if (!fp) stopWith("no", path);
            const int got = fread(buf, 1, SRPK_SECTOR, fp) == SRPK_SECTOR;
            fclose(fp);
            const struct SrPackHeader *h = (const struct SrPackHeader *)buf;
            if (got && h->size == SRPK_SECTOR && sr_packCheck(buf, SRPK_SECTOR, SRPK_KIND_UI) == SR_PK_OK) break;
            if (attempt >= 2) stopWith(got ? "bad directory:" : "read failed:", path);
            sr_cdInvalidate();
            g_srCdStat[SRCD_PACKRETRY] = g_srCdStat[SRCD_PACKRETRY] + 1;
        }
        uint32_t n = 0;
        const struct SrUiInfo *info = (const struct SrUiInfo *)sr_packSection(buf, SRPK_ID('I', 'N', 'F', 'O'), &n);
        const struct SrUiEntry *e = (const struct SrUiEntry *)sr_packSection(buf, SRPK_ID('U', 'D', 'I', 'R'), &n);
        if (!info || !e || info->npages > DIR_MAX || info->lang != set) stopWith("bad directory:", path);
        memcpy(s_dir[slot], e, info->npages * sizeof(*e));
        s_dirCount[slot] = info->npages, s_dirSet[slot] = (uint8_t)set;
        bufPut();
    }
    for (int i = 0; i < s_dirCount[slot]; i++)
        if (s_dir[slot][i].page == page) return &s_dir[slot][i];
    return NULL;
}

/* the tint page's CLUT (TintBackgroundTPage / ColorizeTpageHiColor): its texels are the source's blue byte;
 * s_tintBlue keeps the blue byte each index shows now, which ColorizeTpageHiColor reads */

static void tintUpload(int page)
{
    const struct SrUiPage *p = &kSrUiPages[page];
    int cx, cy, cw;
    clutRect(p, &cx, &cy, &cw);
    upload(s_clut, cx, cy, 256, 1);
}

static void tintReset(int page)
{
    for (int i = 0; i < 256; i++) {
        const int c = i >> 3;
        s_clut[i] = (uint16_t)(0x8000u | c | c << 5 | c << 10);
        s_tintBlue[i] = (uint8_t)i;
    }
    tintUpload(page);
}

static void ensure(int page)
{
    const struct SrUiPage *p = &kSrUiPages[page];
    const int set = p->lang ? 1 + g_srUiLang : 0;
    if (s_inVram[page] && (!p->lang || s_vramLang[page] == g_srUiLang)) return;
    char path[24];
    const struct SrUiEntry *e = dirEntry(set, page, path, sizeof(path));
    if (!e) stopWith("page not in", path);
    bufGet(p->name);
    uint32_t sroom;
    uint8_t *const sb = streamBuf(&sroom);
    FILE *fp = fopen(path, "rb");
    if (!fp) stopWith("no", path);
    streamTex(fp, (long)e->offset, e->size, sb, sroom, p->name, 0xFFFFFFFFu);
    fclose(fp);
    bufPut();
    s_inVram[page] = 1, s_vramLang[page] = (uint8_t)g_srUiLang;
}

/* P11 WP6: the Options list's language item (screen_misc.c, item 6 on the console): the next language, and the
 * localised pages the screen shows now read again in it (the others when their screen loads them) */
void sr_frontNextLang(void)
{
    g_srUiLang = (g_srUiLang + 1) % SRUI_LANGS;
    sr_courseSharedLost(); /* the race's ICON00 in the new language (ICN<n>.PAK) at the next course load */
    for (int t = 0; t < 64; t++) {
        if (!s_front[t]) continue;
        const int page = s_front[t] - 1;
        if (kSrUiPages[page].lang && kSrUiPages[page].kind == SRUI_KIND_PAGE) ensure(page);
    }
}

static void ensureScene(void)
{
    if (s_sceneInVram) return;
    bufGet("FRTEX.PAK");
    uint32_t sroom;
    uint8_t *const sb = streamBuf(&sroom);
    FILE *fp = fopen("UI/FRTEX.PAK", "rb");
    if (!fp) stopWith("no", "UI/FRTEX.PAK");
    fseek(fp, 0, SEEK_END);
    const long size = ftell(fp);
    streamTex(fp, 0, (uint32_t)size, sb, sroom, "FRTEX.PAK", 0xFFFFFFFFu);
    fclose(fp);
    bufPut();
    s_sceneInVram = 1;
}

/* The racer pages PLAYER00 / PLAYER01 (the title's racers, the menu scene's faces on pages 14 / 15) are SHR.PAK's first
 * four rectangles (the pages at B0-B3 and their CLUT rows 509 / 510), which no front-end home overlaps; the rest of
 * the pack (ICON00, MISC00 / MISC01) sits on front-end homes and is left to the course load. A cold boot reaches the
 * menus before any course load: the front end uploads them once (they stay through every race). */
#define SHR_PLAYER_RECTS 4u
static int s_playersInVram;
void sr_frontPlayersInVram(void) { s_playersInVram = 1; }
static void ensurePlayers(void)
{
    if (s_playersInVram) return;
    bufGet("SHR.PAK");
    uint32_t sroom;
    uint8_t *const sb = streamBuf(&sroom);
    FILE *fp = fopen("CHR/SHR.PAK", "rb");
    if (!fp) stopWith("no", "CHR/SHR.PAK");
    fseek(fp, 0, SEEK_END);
    const long size = ftell(fp);
    streamTex(fp, 0, (uint32_t)size, sb, sroom, "SHR.PAK", SHR_PLAYER_RECTS);
    fclose(fp);
    bufPut();
    s_playersInVram = 1;
}

static int isPlayerPage(const char *filename)
{
    const char *b = strrchr(filename, '/');
    b = b ? b + 1 : filename;
    const char *b2 = strrchr(b, '\\');
    b = b2 ? b2 + 1 : b;
    return !strncmp(b, "PLAYER00.", 9) || !strncmp(b, "PLAYER01.", 9);
}

static int findPage(const char *filename, int picture)
{
    const char *b = strrchr(filename, '/');
    b = b ? b + 1 : filename;
    const char *b2 = strrchr(b, '\\');
    b = b2 ? b2 + 1 : b;
    char name[12];
    size_t n = 0;
    while (b[n] && b[n] != '.' && n < sizeof(name) - 1) name[n] = b[n], n++;
    name[n] = 0;
    for (int i = 0; i < SRUI_PAGES; i++)
        if ((kSrUiPages[i].kind == SRUI_KIND_PICTURE) == (picture != 0) && !strcmp(kSrUiPages[i].name, name)) return i;
    if (!picture && !strcmp(name, "OPTION00")) return -2; /* the menu scene's page (InitOptionStuff) */
    return -1;
}

void sr_frontRaceLoad(void)
{
    s_raceLoad = 1;
    sr_racersDropMenu();
    sr_frontOverlayLost(); /* ui/overlay.c: the course takes the arena, the overlay's code with it */
    /* the arena goes to the course: the scene shows the frozen picture until a menu presents again */
    g_srFrontFrozen = 1;
    g_srFront = NULL, g_srFrontOrder = NULL, s_key = NULL, s_buf = NULL, s_clut = NULL, s_tintBlue = NULL, s_dir = NULL;
    g_srFrontZ = NULL, g_srFrontModels = NULL, g_srFront3d = NULL, s_scene = NULL, g_srFrontPodium = NULL;
    g_srFrontPodiumCount = 0, g_srFrontPodiumBuilding = 0;
    g_srFrontCount = 0, g_srFrontBuilding = 0, g_srFrontModelCount = 0, g_srFrontModelsBuilding = 0;
    /* the course's pages take the front end's homes (VRAM rows 0 and 256, the CLUT rows) */
    memset(s_inVram, 0, sizeof(s_inVram));
    s_sceneInVram = 0;
}

void sr_frontPageLoaded(int tpage, const char *filename)
{
    if (tpage < 0 || tpage >= 64) return;
    s_front[tpage] = 0;
    if (tpage == s_pictureBase) s_pictureBase = -1;
    const int page = findPage(filename, 0);
    if (page == -1) {
        if (!s_raceLoad && isPlayerPage(filename)) { /* the title / the menu scene: a course load does it in a race */
            claim();
            ensurePlayers();
        }
        return;
    }
    if (page == -2) { /* the menu scene: OPTION00 is a front-only page */
        s_raceLoad = 0;
        claim();
        ensureScene();
        return;
    }
    const struct SrUiPage *p = &kSrUiPages[page];
    const int shared = !strcmp(p->name, "ICON00") || !strcmp(p->name, "ICON01");
    if (!shared) s_raceLoad = 0;
    if (s_raceLoad) return;              /* the race's ICON00 / ICON01: the HUD's pages (hud.c) */
    claim();
    if (p->kind == SRUI_KIND_SHARED) return; /* ICON00 in the menus: the HUD's page as the race left it */
    ensure(page);
    if (p->kind == SRUI_KIND_TINT) tintReset(page); /* the game's surface holds the file again */
    s_front[tpage] = (uint8_t)(page + 1);
    if (!strcmp(p->name, "RES00")) resultsLoad();
}

/* LoadTextureSubRect (game_loop.c's no-draw branch): the title's env map, BIN/EMAP/SONICR.RAW over tpage 1, is the
 * page EMSONICR (srconv ui: brightened as HackTPageBrightness, its own home). The race's NO<n>.RAW is the HUD
 * atlas's (P09). */
void sr_frontSubRect(int tpage, const char *filename)
{
    (void)tpage;
    if (s_raceLoad || !strstr(filename, "EMAP")) return;
    const char *b = strrchr(filename, '/');
    b = b ? b + 1 : filename;
    /* SONICR.RAW: the title's (EMSONICR); NO<k>.RAW outside a race: the results' trophy (ResultsScreen) */
    char name[12];
    if (!strncmp(b, "SONICR", 6)) snprintf(name, sizeof(name), "EMSONICR");
    else if ((b[0] == 'N' || b[0] == 'n') && (b[1] == 'O' || b[1] == 'o') && b[2] >= '1' && b[2] <= '5')
        snprintf(name, sizeof(name), "NO%c", b[2]);
    else return;
    for (int i = 0; i < SRUI_PAGES; i++) {
        if (strcmp(kSrUiPages[i].name, name)) continue;
        claim();
        ensure(i);
        if (name[0] == 'E') s_envPage = i;
        else s_trophyPage = i;
        return;
    }
}

/* RenderEnvMappedModel3D (title_render.c's no-draw branch): the title's "R" (model 0), recorded for the frame. The
 * race's demos "R" is the HUD's (hud.c g_srEnvR). */
void sr_frontEnvModel(int xOff, int yOff, int zBase, int rotA, int rotB, int rotC, int modelIdx, int zNearBias)
{
    if (!g_srFront) return;
    const struct SrEnvMesh *mesh = NULL;
    if (modelIdx >= 1 && modelIdx <= 6) { /* the results' trophy: the course's env map in the HUD atlas */
        if (s_sceneId != 3 || !s_scene || !s_trophy[modelIdx - 1].nv || s_trophyPage < 0 || !s_inVram[s_trophyPage])
            return;
        mesh = &s_trophy[modelIdx - 1];
        s_envBuildPage = s_trophyPage;
    } else if (modelIdx != 0 || s_envPage < 0 || !s_inVram[s_envPage]) {
        return;
    } else {
        s_envBuildPage = s_envPage;
    }
    s_envBuild.active = 1;
    s_envBuild.mesh = mesh;
    s_envBuild.xOff = xOff, s_envBuild.yOff = yOff, s_envBuild.zBase = zBase, s_envBuild.zNearBias = zNearBias;
    s_envBuild.rotA = rotA & 0xFFF, s_envBuild.rotB = rotB & 0xFFF, s_envBuild.rotC = rotC & 0xFFF;
}

/* racers.c is about to read the racer block again: the presented podiums point into it */
void sr_frontRacersMoving(void)
{
    g_srFrontFrozen = 1;
    g_srFrontPodiumCount = 0;
}

/* render_character_podium.c RenderCharacterOnPodium (FUN_004437fc), the console's: the PC's global matrix G (angles
 * C, D, E; its X row takes -sin E at 1024 = 1, as the PC does) and per limb the local matrix L of the frame's angles
 * and offset o = (x, y, -z); camera = G (L w / 4096 + o) / 4096 + 16 (xOff, yOff, zOffset), projected with the
 * screen centre and scales over the camera z (the PC's projZ x 16). Folded for the GTE: M = G L / 4096 and
 * T = G o / 4096 + base, the X row scaled by psX / psY and the Y row negated, H = psY / 2 on the half-size screen.
 * DispatchFaceUVAnimation (face UVs, drawing only) is not done. The model comes from the racers' block
 * (sr_racersMenuModel, a CD read when not there). */
#ifdef SONICR_ORACLE
/* P13 WP1 (gametest): podium frames a menu pack did not keep (the gate is 0: srconv chars.py menu_frames) */
volatile uint32_t g_srMenuFrameMiss;
#endif
void RenderCharacterOnPodium(int xOff, int yOff, int zOffset, int angleC, int angleD, int angleE, Player *player)
{
    if (!player || !g_srFront || !g_srFrontPodium || g_srFrontPodiumBuilding == SR_FRONT_PODIUMS) return;
    const int c = player->_unk_0x1E0;
    int keep = 0;
    for (int i = 0; i < g_srFrontPodiumBuilding; i++) keep |= 1 << s_podC[i];
    const struct SrRacerModel *m = sr_racersMenuModel(c, keep, g_srPodiumRoster); /* character select (P12b WP2) */
    if (!m) return;
    const int sinC = g_sinTable[angleC & 0xFFF] >> 4, cosC = g_cosTable[angleC & 0xFFF] >> 4;
    const int sinD = g_sinTable[angleD & 0xFFF] >> 4, cosD = g_cosTable[angleD & 0xFFF] >> 4;
    const int sinE = g_sinTable[angleE & 0xFFF] >> 4, cosE = g_cosTable[angleE & 0xFFF] >> 4;
    const int G[3][3] = {
        {(cosD * cosE) >> 8, -sinE, (cosE * sinD) >> 8},
        {((cosD * sinE * cosC) >> 18) + ((sinD * sinC) >> 8), (cosE * cosC) >> 8,
         ((sinD * sinE * cosC) >> 18) + ((-sinC * cosD) >> 8)},
        {((cosD * sinE * sinC) >> 18) + ((-sinD * cosC) >> 8), (sinC * cosE) >> 8,
         ((sinD * sinE * sinC) >> 18) + ((cosC * cosD) >> 8)},
    };
    const int base[3] = {xOff << 4, yOff << 4, zOffset << 4};
    const int kx = (g_projScaleXCurrent << 12) / (g_projScaleY ? g_projScaleY : 1);
    const int sgn[3] = {1, -1, 1};
    struct SrRacerDraw *d = &g_srFrontPodium[g_srFrontPodiumBuilding];
    const struct SrCharInfo *info = m->info;
    const int nl = info->nlimbs < SR_RACER_LIMBS ? info->nlimbs : SR_RACER_LIMBS;
    const int wide = info->flags & 1;
    uint32_t e = (uint32_t)player->animFrameIdx * (uint32_t)info->nlimbs;
    if (m->fmap) { /* a menu pack (P13 WP1): the full pack's frame through the map; frame 0 for one out of range */
        const uint32_t fr = player->animFrameIdx < 0 || (uint32_t)player->animFrameIdx >= m->nfmap
                                ? 0u : (uint32_t)player->animFrameIdx;
        uint32_t k = m->fmap[fr];
        if (k == 0xFFFFu) {
#ifdef SONICR_ORACLE
            g_srMenuFrameMiss = g_srMenuFrameMiss + 1;
#endif
            k = m->fmap[0];
        }
        e = k * (uint32_t)info->nlimbs;
    } else if (player->animFrameIdx < 0 || e + (uint32_t)info->nlimbs > info->nentries) e = 0;
    for (int l = 0; l < nl; l++) {
        int f[6];
        if (wide) {
            for (int k = 0; k < 6; k++) f[k] = ((const int32_t *)m->frames)[(e + l) * 6 + k];
        } else { /* racers.c sr_racersFrame's 9-byte entries */
            const uint8_t *q = m->frames + (e + l) * 9u;
            f[0] = (q[0] | (q[1] & 15) << 8) + info->bx;
            f[1] = (q[1] >> 4 | q[2] << 4) + info->by;
            f[2] = (q[3] | (q[4] & 15) << 8) + info->bz;
            f[3] = q[4] >> 4 | q[5] << 4;
            f[4] = q[6] | (q[7] & 15) << 8;
            f[5] = q[7] >> 4 | q[8] << 4;
        }
        const int lsinZ = g_sinTable[f[5] & 0xFFF] >> 4, lcosZ = g_cosTable[f[5] & 0xFFF] >> 4;
        const int aY = (f[4] + 0x400) & 0xFFF;
        const int lsinY = g_sinTable[aY] >> 4, lcosY = g_cosTable[aY] >> 4;
        const int lsinX = g_sinTable[f[3] & 0xFFF] >> 4, lcosX = g_cosTable[f[3] & 0xFFF] >> 4;
        const int nZ = -lsinZ, nX = -lsinX;
        const int L[3][3] = {
            {((lcosY * lcosX) >> 8) + (((-lsinY) * nZ * nX) >> 18), (nX * lcosZ) >> 8,           /* l00 l11 l22 */
             ((lsinY * lcosX) >> 8) + ((nZ * lcosY * nX) >> 18)},
            {((lcosY * lsinX) >> 8) + (((-lsinY) * nZ * lcosX) >> 18), (lcosZ * lcosX) >> 8,      /* l01 l12 l21 */
             ((lsinX * lsinY) >> 8) + ((lcosX * nZ * lcosY) >> 18)},
            {-(((-lsinY) * lcosZ) >> 8), -(lsinZ * 4), -((lcosZ * lcosY) >> 8)},
        };
        /* the PC's rows: lx = limbX + (l00 wx + l11 wy + l22 wz), ly = limbY + (l01 wx + l12 wy + l21 wz),
         * lz = -(limbZ + l10 wx + 4 sinZ wy + l20 wz): L above holds them as rows x, y, z by input column */
        const int o[3] = {f[0], f[1], -f[2]};
        struct SrRacerLimb *R = &d->limb[l];
        for (int r = 0; r < 3; r++) {
            int64_t t = 0;
            for (int j = 0; j < 3; j++) t += (int64_t)G[r][j] * o[j];
            int tr = (int)(t >> 12) + base[r];
            for (int k = 0; k < 3; k++) {
                int v = (G[r][0] * L[0][k] + G[r][1] * L[1][k] + G[r][2] * L[2][k]) >> 12;
                if (r == 0) v = (int)(((int64_t)v * kx) >> 12);
                R->r[r * 3 + k] = (int16_t)(sgn[r] * v);
            }
            if (r == 0) tr = (int)(((int64_t)tr * kx) >> 12);
            R->t[r] = sgn[r] * tr;
        }
    }
    d->model = m;
    d->nlimbs = (uint8_t)nl;
    d->depth = zOffset;
    d->lodCut = 0, d->tint = 0, d->mirror = 0;
    d->tr = d->tg = d->tb = 0;
    s_podC[g_srFrontPodiumBuilding] = (int8_t)c;
    s_podRow[g_srFrontPodiumBuilding] = 0;
    d->light = m->light;
    g_srFrontPodiumProj[0] = g_projScaleY >> 1;
    g_srFrontPodiumProj[1] = (g_screenCenterX >> 1) << 16, g_srFrontPodiumProj[2] = (g_screenCenterY >> 1) << 16;
    g_srFrontPodiumBuilding = g_srFrontPodiumBuilding + 1;
}

/* render_character_credits.c RenderCharacterCredits (FUN_004555b8), the console's: the PC's global and limb matrices,
 * base (angleA << 4, angleB << 4) and projection (the camera z x 16 over the screen scales) are the podium's entry for
 * entry (its own source says so), so it is the podium's drawer. The decompilation turns its back-face cull off; the
 * binary culls, as the console's racer drawer does. */
void RenderCharacterCredits(int angleA, int angleB, int zOffset, int angleC, int angleD, int angleE, Player *player)
{
    RenderCharacterOnPodium(angleA, angleB, zOffset, angleC, angleD, angleE, player);
}

/* RenderTitleLogo's quad: corners (0 top, 1, 2 bottom, 3) in 640 x 480, colours BGR bytes; MODULATE on the PC
 * (texel x c / 255) is texel x c / 128 on the GPU, so each channel is halved (255 -> 128) */
void sr_frontTitleLogo(const int *x, const int *y, const unsigned *bgr, int zTop, int zBot)
{
    uint16_t tp, cl;
    if (!g_srFront || !sr_frontMap(0, &tp, &cl)) return;
    static const uint8_t ku[4] = {0, 224, 224, 0}, kv[4] = {200, 200, 255, 255};
    static const uint8_t gpu[4] = {0, 1, 3, 2}; /* the GPU's quad order: 0 1 3 2 of the fan */
    struct SrFrontLogo *o = &s_logoBuild;
    for (int k = 0; k < 4; k++) {
        const int i = gpu[k];
        o->x[k] = (int16_t)(x[i] >> 1), o->y[k] = (int16_t)(y[i] >> 1);
        o->u[k] = ku[i] == 224 ? 223 : ku[i], o->v[k] = kv[i];
        uint32_t c = 0;
        for (int ch = 0; ch < 3; ch++) c |= ((((bgr[i] >> (8 * ch)) & 0xff) + 1) >> 1) << (8 * ch);
        o->bgr[k] = c;
    }
    o->tpage = tp, o->clut = cl;
    o->bucket = (unsigned)((zTop + zBot) / 2) >> 1;
    o->active = 1;
}

int sr_frontMap(int tpage, uint16_t *tp, uint16_t *clut)
{
    if (tpage < 0 || tpage >= 64 || !s_front[tpage]) return 0;
    const int page = s_front[tpage] - 1;
    if (!s_inVram[page]) return 0;
    *tp = kSrUiPages[page].tpage, *clut = kSrUiPages[page].clut;
    return 1;
}

static int tintPage(void)
{
    if (!g_srFront) return -1;
    const int tp = g_uiTexPage;
    if (tp < 0 || tp >= 64 || !s_front[tp]) return -1;
    const int page = s_front[tp] - 1;
    return kSrUiPages[page].kind == SRUI_KIND_TINT && s_inVram[page] ? page : -1;
}

/* game_loop.c TintBackgroundTPage: a 256-step ramp of the tint over the source's blue byte, 16.16 from 0.5; a
 * pure green result above 0xF7 is held at 0xF7 (the colour key's neighbour) */
void sr_frontTint(int r, int g, int b)
{
    const int page = tintPage();
    if (page < 0) return;
    const int rs = (r << 16) / 255, gs = (g << 16) / 255, bs = (b << 16) / 255;
    int ra = 0x8000, ga = 0x8000, ba = 0x8000;
    for (int i = 0; i < 256; i++) {
        int nr = ra >> 16, ng = ga >> 16, nb = ba >> 16;
        if (nr == 0 && ng > 0xF7 && nb == 0) ng = 0xF7;
        s_clut[i] = (uint16_t)(0x8000u | (nr >> 3) | (ng >> 3) << 5 | (nb >> 3) << 10);
        s_tintBlue[i] = (uint8_t)nb;
        ra += rs, ga += gs, ba += bs;
    }
    tintUpload(page);
}

/* render_helpers.c ColorizeTpageHiColor (15-bit path): each texel's blue 5 bits pick one of 32 steps of a gradient
 * from black to the target, 16.16 from 0.5 */
void ColorizeTpageHiColor(int targetR, int targetG, int targetB)
{
    const int page = tintPage();
    if (page < 0) return;
    const int rs = (targetR << 16) / 31, gs = (targetG << 16) / 31, bs = (targetB << 16) / 31;
    uint16_t grad[32];
    uint8_t gb[32];
    int ra = 0x8000, ga = 0x8000, ba = 0x8000;
    for (int i = 0; i < 32; i++) {
        const int r5 = ra >> 19, g5 = ga >> 19, b5 = ba >> 19;
        grad[i] = (uint16_t)(0x8000u | r5 | g5 << 5 | b5 << 10);
        gb[i] = (uint8_t)(b5 << 3);
        ra += rs, ga += gs, ba += bs;
    }
    for (int i = 0; i < 256; i++) {
        const int k = s_tintBlue[i] >> 3;
        s_clut[i] = grad[k];
        s_tintBlue[i] = gb[k];
    }
    tintUpload(page);
}

/* ---- the picture (logo_render.c) ---- */

void sr_frontPictureLoad(const char *filename, int tbase)
{
    const int page = findPage(filename, 1);
    if (page < 0) return;
    s_raceLoad = 0;
    claim();
    for (int t = tbase; t < tbase + 6 && t < 64; t++) s_front[t] = 0;
    ensure(page);
    s_picture = page, s_pictureBase = tbase;
}

/* ---- frames ---- */

/* a positive float's bits -> its integer part, saturated at 65535 (negative or below 1: 0) */
static uint32_t depthInt(int bits)
{
    if (bits <= 0) return 0;
    const int e = ((bits >> 23) & 255) - 127;
    if (e < 0) return 0;
    if (e > 15) return 65535;
    return (uint32_t)(((bits & 0x7FFFFF) | 0x800000) >> (23 - e));
}

static struct SrFrontPrim *add(int depthBits)
{
    if (!g_srFront) return NULL; /* a course holds the arena: the race draws its own frames */
    if (g_srFrontBuilding == SR_FRONT_PRIMS) {
        g_srFrontStats[1] = g_srFrontStats[1] + 1;
        return NULL;
    }
    /* far to near, then call order: the depth bits of a positive float order as the float (sign 0, 23 bits kept) */
    const uint32_t d = ((uint32_t)depthBits >> 8) & 0x7FFFFFu;
    s_key[g_srFrontBuilding] = (0x7FFFFFu - d) << 9 | (uint32_t)g_srFrontBuilding;
    g_srFrontZ[g_srFrontBuilding] = (uint16_t)(depthInt(depthBits) >> 1);
    return &g_srFront[g_srFrontBuilding++];
}

/* the blend state (r_gl_backend.c: NONE, ALPHA = src alpha / 1 - src alpha, ADDITIVE = one / one) */
static R_BlendMode s_blend = R_BLEND_ALPHA, s_blendStack[4];
static int s_blendDepth;
void R_SetBlendMode(R_BlendMode mode) { s_blend = mode; }
void R_PushState(void)
{
    if (s_blendDepth < 4) s_blendStack[s_blendDepth] = s_blend;
    s_blendDepth++;
}
void R_PopState(void)
{
    if (s_blendDepth > 0 && --s_blendDepth < 4) s_blend = s_blendStack[s_blendDepth];
}

/* the game's ARGB -> the GPU's colour (0x80 = 1.0) and blend; 0 when nothing is drawn. The PS1 has no alpha: an
 * alpha blend is opaque from 0xF0, half and half from 0x60, and below that the source added at its alpha (the
 * background kept whole: the nearest of the GPU's modes for a faint overlay). Simplified, never removed (D17). */
static int colourOf(unsigned int color, uint32_t *gpu, uint8_t *blend)
{
    uint32_t c = ((color >> 17) & 0x7f) | ((color >> 9) & 0x7f) << 8 | ((color >> 1) & 0x7f) << 16;
    if ((color & 0xffffff) == 0xffffff) c = 0x808080;
    const unsigned a = color >> 24;
    *blend = SR_FB_OPAQUE;
    if (s_blend == R_BLEND_ADDITIVE) {
        *blend = SR_FB_ADD;
    } else if (s_blend == R_BLEND_ALPHA && a < 0xF0) {
        if (a < 8) return 0;
        if (a >= 0x60) {
            *blend = SR_FB_HALF;
        } else {
            *blend = SR_FB_ADD;
            uint32_t s = 0;
            for (int k = 0; k < 24; k += 8) s |= (((c >> k) & 0xff) * a / 255) << k;
            c = s;
        }
    }
    *gpu = c;
    return 1;
}

void sr_frontAdd(int x0, int y0, int x1, int y1, int depth, uint16_t tp, uint16_t clut, int u, int v, int w, int h,
                 unsigned int color)
{
    uint32_t c;
    uint8_t blend;
    if (x1 <= x0 || y1 <= y0 || !colourOf(color, &c, &blend)) return;
    struct SrFrontPrim *q = add(depth);
    if (!q) return;
    q->tpage = tp, q->clut = clut;
    if (x1 - x0 == w && y1 - y0 == h) {
        q->colour = SR_FP_WORD(c, SR_FP_SPRITE, blend);
        q->x[0] = (int16_t)x0, q->y[0] = (int16_t)y0, q->x[1] = (int16_t)w, q->y[1] = (int16_t)h;
        q->u[0] = (uint8_t)u, q->v[0] = (uint8_t)v;
    } else {
        /* texels u .. u + w - 1 over the quad (hud.cpp's rule) */
        q->colour = SR_FP_WORD(c, SR_FP_QUAD, blend);
        q->x[0] = q->x[2] = (int16_t)x0, q->x[1] = q->x[3] = (int16_t)x1;
        q->y[0] = q->y[1] = (int16_t)y0, q->y[2] = q->y[3] = (int16_t)y1;
        q->u[0] = q->u[2] = (uint8_t)u, q->u[1] = q->u[3] = (uint8_t)(u + w - 1);
        q->v[0] = q->v[1] = (uint8_t)v, q->v[2] = q->v[3] = (uint8_t)(v + h - 1);
    }
}

void sr_frontIris(const int16_t *x, const int16_t *y)
{
    struct SrFrontPrim *q = add(0); /* nearest: over everything, as RenderFadeOverlay draws last */
    if (!q) return;
    q->colour = SR_FP_WORD(0, SR_FP_FLAT, SR_FB_OPAQUE), q->tpage = 0;
    for (int k = 0; k < 4; k++) q->x[k] = x[k], q->y[k] = y[k];
}

/* a float's bits for an integer depth (the waving background's bucket) */
static int floatBits(int v)
{
    if (v <= 0) return 0;
    int e = 31;
    while (!((uint32_t)v >> e & 1)) e--;
    const uint32_t m = e >= 23 ? (uint32_t)v >> (e - 23) : (uint32_t)v << (23 - e);
    return (int)((uint32_t)(e + 127) << 23 | (m & 0x7FFFFF));
}

/* render_gl.c RenderWavingMenuBackground: the 8 x 8 grid of the tint page (one depth bucket, 49 quads), halved */
void RenderWavingMenuBackground(void)
{
    const int tpage = g_uiTexPage;
    uint16_t tp, cl;
    if (tpage < 0 || tpage >= 52 || g_tpageStateArray[tpage] != 4 || !sr_frontMap(tpage, &tp, &cl)) return;
    int16_t sx[8][8], sy[8][8];
    int depthSum = 0;
    int sinAngle = (g_totalFrames & 0x7F) << 5, yWorld = 0x483;
    for (int row = 0; row < 8; row++) {
        int vertAngle = sinAngle, xWorld = -0x604;
        for (int col = 0; col < 8; col++) {
            const int depth = 0x8CA - (g_sinTable[vertAngle] >> 7);
            sx[row][col] = (int16_t)((g_screenCenterX + (g_projScaleXCurrent * xWorld) / depth) >> 1);
            sy[row][col] = (int16_t)((g_screenCenterY - (g_projScaleY * yWorld) / depth) >> 1);
            depthSum += depth;
            vertAngle = (vertAngle - 0x14D) & 0xFFF;
            xWorld += 0x1B8;
        }
        sinAngle = (sinAngle - 0xDE) & 0xFFF;
        yWorld -= 0x14A;
    }
    uint32_t c;
    uint8_t blend;
    if (!colourOf(VERTEX_WHITE, &c, &blend)) return;
    const int bits = floatBits(depthSum / 64);
    for (int row = 0; row < 7; row++)
        for (int col = 0; col < 7; col++) {
            struct SrFrontPrim *q = add(bits);
            if (!q) return;
            q->colour = SR_FP_WORD(c, SR_FP_QUAD, blend), q->tpage = tp, q->clut = cl;
            /* texel steps of 0x246DB6 / 65536 = 36.43 from 0.5 (uvU >> 16): the grid's columns 0..7 */
            static const uint8_t kUv[8] = {0, 36, 73, 109, 146, 182, 219, 255};
            const int r[4] = {row, row, row + 1, row + 1}, k[4] = {col, col + 1, col, col + 1};
            for (int i = 0; i < 4; i++) {
                q->x[i] = sx[r[i]][k[i]], q->y[i] = sy[r[i]][k[i]];
                q->u[i] = kUv[k[i]], q->v[i] = kUv[r[i]];
            }
        }
}

/* P12b WP1: weather.c DrawOtherParticles on the title (TitleScreen calls it after the logo; compiled out under
 * SONICR_PS1: drawing only). The same integer view transform and projection as the PC, at 320 x 240; the PC's quad
 * colour 0xE0E0E0 (VERTEX_WHITE_RGB) at alpha 0xFF, additive for flag 0x20 (the title's sparkles: one, one = B + F),
 * else as colourOf maps the alpha (snow 0x80, rain 0xFF). Depth: the particle's camera z, as the PC's z-buffer. */
extern OtherParticle g_particleArray[]; /* weather.c, 64 (its MAX_PARTICLES) */
void sr_frontParticles(void)
{
    if (!g_srFront) return;
    int farClip = g_farClipDepth << 3;
    if (farClip <= 0) farClip = 0x15800;
    const R_BlendMode keep = s_blend;
    for (int i = 0; i < 64; i++) {
        const OtherParticle *p = &g_particleArray[i];
        if (!p->active || !p->lifetime || g_tpageStateArray[p->tpage] != 0x04) continue;
        uint16_t tp, cl;
        if (!sr_frontMap(p->tpage, &tp, &cl)) continue;
        const int dx = (p->posX >> 8) - g_camIntX, dy = (p->posY >> 8) - g_camIntY, dz = (p->posZ >> 8) - g_camIntZ;
        const int camZ = (g_viewMtx22 * dz + g_viewMtx12 * dy + g_viewMtx02 * dx) / 4096;
        if (camZ <= 0 || camZ > farClip) continue;
        const int camX = (g_viewMtx20 * dz + g_viewMtx00 * dx + g_viewMtx10 * dy) / 4096;
        const int camY = (g_viewMtx21 * dz + dx * g_viewMtx01 + dy * g_viewMtx11) / 4096;
        const int x0 = g_screenCenterX + ((camX - p->width) * g_projScaleXCurrent) / camZ;
        const int y0 = g_screenCenterY - ((camY + p->height) * g_projScaleY) / camZ;
        const int x1 = g_screenCenterX + ((camX + p->width) * g_projScaleXCurrent) / camZ;
        const int y1 = g_screenCenterY - ((camY - p->height) * g_projScaleY) / camZ;
        if (x0 > g_clipRight || x1 < g_clipLeft || y0 > g_clipBottom || y1 < g_clipTop) continue;
        const unsigned char flags = (unsigned char)p->flags;
        s_blend = (flags & 0x20) ? R_BLEND_ADDITIVE : R_BLEND_ALPHA;
        const unsigned alpha = (flags & 0x20) ? 0xFFu : (flags & 0x10) ? 0x80u : 0xFFu;
        int w = p->uvStep;
        if (p->uvX + w > 256) w = 256 - p->uvX;
        int h = p->uvStep;
        if (p->uvY + h > 256) h = 256 - p->uvY;
        if (w <= 0 || h <= 0) continue;
        sr_frontAdd(x0 >> 1, y0 >> 1, x1 >> 1, y1 >> 1, floatBits(camZ), tp, cl, p->uvX, p->uvY, w, h,
                    alpha << 24 | VERTEX_WHITE_RGB);
    }
    s_blend = keep;
}

/* logo_render.c RenderLogoQuads: the picture over the whole screen at depth 3000, as two sprites (a 15-bit page is
 * 256 texels wide) */
void sr_frontPictureDraw(void)
{
    if (s_picture < 0 || !s_inVram[s_picture]) return;
    const struct SrUiPage *p = &kSrUiPages[s_picture];
    const int bits = 0x453B8000; /* 3000.0f */
    for (int t = 0; t < 2; t++) {
        struct SrFrontPrim *q = add(bits);
        if (!q) return;
        q->colour = SR_FP_WORD(0x808080, SR_FP_SPRITE, SR_FB_OPAQUE), q->clut = 0;
        q->tpage = (uint16_t)((p->x / 64 + 4 * t) | (p->y / 256) << 4 | 2 << 7);
        q->x[0] = (int16_t)(256 * t), q->y[0] = 0, q->x[1] = (int16_t)(t ? p->w - 256 : 256), q->y[1] = (int16_t)p->h;
        q->u[0] = 0, q->v[0] = 0;
    }
}

void sr_frontPresent(void)
{
    if (!g_srFront) {
#ifdef SONICR_ORACLE
        extern void sr_testPresent(void);
        sr_testPresent();
#endif
        return;
    }
    const int n = g_srFrontBuilding;
    /* Shell sort of the keys (unique: the call index is in their low bits) */
    for (int gap = n / 2; gap > 0; gap /= 2)
        for (int i = gap; i < n; i++) {
            const uint32_t t = s_key[i];
            int j = i;
            for (; j >= gap && s_key[j - gap] > t; j -= gap) s_key[j] = s_key[j - gap];
            s_key[j] = t;
        }
    for (int i = 0; i < n; i++) g_srFrontOrder[i] = (uint8_t)(s_key[i] & 511);
    g_srFrontCount = n;
    g_srFrontBuilding = 0;
    g_srFrontModelCount = g_srFrontModelsBuilding;
    g_srFrontModelsBuilding = 0;
    g_srFrontEnv = s_envBuild;
    g_srFrontLogo = s_logoBuild;
    s_logoBuild.active = 0;
    for (int i = 0; i < g_srFrontPodiumBuilding; i++) { /* the models as the block holds them now */
        struct SrRacerDraw *d = &g_srFrontPodium[i];
        d->model = sr_racersModel(s_podC[i]);
        d->light = d->model ? d->model->light + (uint32_t)s_podRow[i] * d->model->info->nverts : NULL;
    }
    g_srFrontPodiumCount = g_srFrontPodiumBuilding;
    g_srFrontPodiumBuilding = 0;
    if (s_envBuildPage >= 0)
        g_srFrontEnvTex[0] = kSrUiPages[s_envBuildPage].tpage, g_srFrontEnvTex[1] = kSrUiPages[s_envBuildPage].clut;
    s_envBuild.active = 0;
    g_srFrontFrozen = 0;
    g_srFrontStats[0] = g_srFrontStats[0] + 1;
#ifdef SONICR_ORACLE /* the test kind: frame-numbered shots (testmode.c) */
    extern void sr_testPresent(void);
    sr_testPresent();
#endif
}

/* ---- P11 WP3: the menu models (Draw3DModelD3D) ---- */

/* model_load.c TintTrackGourauds on the menu scene: s = (tint - 0x80) / 8 + 0x1D (0 for a zero tint), the byte
 * ending b + s + 1 as sr_courseTint's (look.md); the title passes 0x80 (+30), the options 0x60 (+26) */
static int s_sceneAdd[3];
void sr_frontSceneTint(int r, int g, int b)
{
    const int t[3] = {r, g, b};
    for (int k = 0; k < 3; k++) s_sceneAdd[k] = ((r | g | b) ? (t[k] - 0x80) / 8 : 0) + 0x1D + 1;
}

void sr_frontSceneLoad(const char *filename)
{
    const char *b = strrchr(filename, '/');
    b = b ? b + 1 : filename;
    const int id = !strncmp(b, "OPTION3", 7) ? 1 : !strncmp(b, "TITLES3", 7) ? 2 : 0;
    if (!id) return;
    claim();
    if (s_scene && s_sceneId == id) return;
    /* the presented models point into the pack about to be replaced: the frozen picture until the next present */
    g_srFrontFrozen = 1;
    s_resName[0] = 0;
    g_srFrontModelCount = 0;
    s_scene = NULL;
    const char *path = id == 1 ? "UI/FRONT.PAK" : "UI/TITLE.PAK";
    uint8_t *at = (uint8_t *)g_srFront + SCENE_AT;
    readChecked(path, at, SCENE_ROOM, SRPK_KIND_COURSE, "scene pack too large:");
    s_scene = at, s_sceneId = id;
}

/* P11 WP3: the results screen (its page RES00 arrives): RES<course>.PAK into the scene's place, the results'
 * turning decoration of the course just raced (srconv front: course-0 pack of that one decoration, its atlas
 * RTX<course><N|S>.PAK in the scene's home, which the menu scene's FRTEX.PAK takes back later) and the trophies
 * (ENVM). Its vertex colours take the race's tint (sr_courseTintAdd), as the PC's course models are. */
static void resultsLoad(void)
{
    const int course = g_trackId;
    if (course < 1 || course > 5) return;
    char path[24];
    const char var = course != 5 && g_weatherType == WEATHER_SNOW ? 'S' : 'N';
    snprintf(path, sizeof(path), "RES%d%c", course, var);
    sr_courseTintAdd(s_resAdd);
    if (s_scene && s_sceneId == 3 && !strcmp(s_resName, path)) return;
    g_srFrontFrozen = 1;
    g_srFrontModelCount = 0;
    g_srFrontEnv.active = 0, s_envBuild.active = 0;
    s_scene = NULL;
    memset(s_trophy, 0, sizeof(s_trophy));
    snprintf(path, sizeof(path), "UI/RES%d.PAK", course);
    uint8_t *at = (uint8_t *)g_srFront + SCENE_AT;
    readChecked(path, at, SCENE_ROOM, SRPK_KIND_COURSE, "results pack too large:");
    uint32_t n = 0;
    const uint8_t *e = sr_packSection(at, SRPK_ID('E', 'N', 'V', 'M'), &n);
    if (!e || n < 4) stopWith("no trophies in", path);
    const uint16_t first = ((const uint16_t *)e)[0], count = ((const uint16_t *)e)[1];
    if (first != 1 || count != 6 || n < 4u + 12u * count) stopWith("bad trophies in", path);
    for (int k = 0; k < count; k++) {
        const uint8_t *r = e + 4 + 12 * k;
        const uint16_t nv = (uint16_t)(r[0] | r[1] << 8), nt = (uint16_t)(r[2] | r[3] << 8);
        const uint32_t vo = (uint32_t)(r[4] | r[5] << 8 | r[6] << 16 | (uint32_t)r[7] << 24);
        const uint32_t to = (uint32_t)(r[8] | r[9] << 8 | r[10] << 16 | (uint32_t)r[11] << 24);
        if (nv > SR_ENV_MAX_VERTICES || nt > SR_ENV_MAX_TRIANGLES || vo + nv * 12u > n || to + nt * 3u > n || (vo & 1))
            stopWith("bad trophy in", path);
        s_trophy[k].nv = nv, s_trophy[k].nt = nt;
        s_trophy[k].v = (const struct SrEnvVertex *)(e + vo), s_trophy[k].t = e + to, s_trophy[k].red = NULL;
    }
    s_scene = at, s_sceneId = 3;
    /* the atlas over the scene's home (FRTEX.PAK goes again when the menu scene comes back) */
    snprintf(path, sizeof(path), "UI/RTX%d%c.PAK", course, var);
    FILE *fp = fopen(path, "rb");
    if (!fp) stopWith("no", path);
    fseek(fp, 0, SEEK_END);
    const long tsize = ftell(fp);
    s_sceneInVram = 0;
    uint32_t sroom;
    uint8_t *const sb = streamBuf(&sroom);
    streamTex(fp, 0, (uint32_t)tsize, sb, sroom, path, 0xFFFFFFFFu);
    fclose(fp);
    snprintf(s_resName, sizeof(s_resName), "RES%d%c", course, var);
}

/* Draw3DModelD3D (render_helpers.c, FUN_00454c70): the PC's integer matrix of the three angles, the object's mode
 * (0: vertex - position, 1: vertex - pivot, 2: the vertex as it is), the
 * scale divisor, then the projection. Here the vertices and faces are the scene pack's decoration of the same index
 * (LoadTrack3File loads a scene's decorations as objects 0.. in file order, no track parts). */
void Draw3DModelD3D(int xOffset, int yOffset, int zBase, int angleA, int rotation, int angleC, intptr_t objPtr,
                    int scale)
{
    if (!objPtr || !g_srFront) return;
    /* the results' pack holds the one decoration ResultsScreen draws */
    const int k = s_sceneId == 3 ? 0 : (int)(((char *)objPtr - (char *)g_objectStructArray) / 0x44);
    uint32_t sz = 0;
    const struct SrDeco *dec = s_scene ? (const struct SrDeco *)sr_packSection(s_scene, SRPK_ID('D', 'E', 'C', 'O'), &sz)
                                       : NULL;
    if (!dec || k < 0 || (uint32_t)k >= sz / sizeof(*dec) || g_srFrontModelsBuilding == SR_FRONT_MODELS) {
        g_srFrontStats[3] = g_srFrontStats[3] + 1;
        return;
    }
    const struct SrDeco *d = &dec[k];
    const int *obj = (const int *)objPtr;
    const int sA = g_sinTable[rotation & 0xFFF] >> 4, cA = g_cosTable[rotation & 0xFFF] >> 4;
    const int sB = g_sinTable[angleC & 0xFFF] >> 4, cB = g_cosTable[angleC & 0xFFF] >> 4;
    const int sC = g_sinTable[angleA & 0xFFF] >> 4, cC = g_cosTable[angleA & 0xFFF] >> 4;
    /* the PC's rows: cx = v . (m00 m10 m20), cy = v . (m01 m11 m21), z = v . (m02 m12 m22), 4096 = 1 */
    int m[3][3];
    m[0][0] = cA * cB >> 8, m[0][1] = -sB, m[0][2] = cB * sA >> 8;
    m[1][0] = (sB * cA * cC >> 18) + (sA * sC >> 8), m[1][1] = cB * cC >> 8;
    m[1][2] = (-sC * cA >> 8) + (sA * sB * cC >> 18);
    m[2][0] = (sB * cA * sC >> 18) + (-sA * cC >> 8), m[2][1] = cB * sC >> 8;
    m[2][2] = (sA * sB * sC >> 18) + (cC * cA >> 8);
    const int mode = *(const short *)((const char *)objPtr + 0x2E);
    /* the offset added to a vertex before the matrix: the pack holds the file's vertices, as the PC's vertex array
     * does for a front-end scene (LoadTrack3File; InitTitleScreen / InitOptionStuff set every object to mode 2) */
    int off[3] = {0, 0, 0};
    if (mode == 1) off[0] = -obj[8], off[1] = -obj[9], off[2] = -obj[10];
    else if (mode == 0) off[0] = -obj[0], off[1] = -obj[1], off[2] = -obj[2];
    /* a course's decoration (the results' pack): at the results the PC holds its vertices as local + pivot (the
     * oracle there, Resort Island object 596: first vertex (4692, 704, -1470) = the pack's (-156, 365, 90) + pivot
     * (4848, 339, -1560)), the pack local: add the pivot */
    if (s_sceneId == 3) off[0] += d->kx, off[1] += d->ky, off[2] += d->kz;
    const int div = scale ? scale : 1;
    /* the console's half-size screen: H = projScaleY / 2; X rows scaled by projScaleX / projScaleY; Y flipped */
    const int psy = g_projScaleY > 0 ? g_projScaleY : 1;
    const int kx = (g_projScaleXCurrent << 12) / psy;
    struct SrFrontModel *o = &g_srFrontModels[g_srFrontModelsBuilding];
    const int base[3] = {xOffset, yOffset, zBase};
    const int sign[3] = {1, -1, 1};
    for (int r = 0; r < 3; r++) {
        int t = 0;
        for (int c = 0; c < 3; c++) t += m[r][c] * off[c];
        t = base[r] + t / (4096 * div);
        int f = r == 0 ? kx : 4096;
        for (int c = 0; c < 3; c++) o->r[r * 3 + c] = (int16_t)(sign[r] * (m[r][c] * f / 4096) / div);
        o->tr[r] = sign[r] * (r == 0 ? (int)((long long)t * kx >> 12) : t);
    }
    uint32_t vs = 0, fs = 0, ts = 0;
    const uint8_t *vv = sr_packSection(s_scene, SRPK_ID('D', 'V', 'T', 'X'), &vs);
    const uint8_t *ff = sr_packSection(s_scene, SRPK_ID('D', 'F', 'A', 'C'), &fs);
    o->t = sr_packSection(s_scene, SRPK_ID('T', 'R', 'E', 'F'), &ts);
    o->v = vv + d->vfirst * 8u, o->f = ff + d->ffirst * 8u;
    o->nv = d->vcount, o->nf = (uint16_t)(d->ntris + d->nquads);
    if (o->nv > SR_FRONT_3D_VERTS) o->nv = SR_FRONT_3D_VERTS;
    o->h = psy / 2;
    o->ofx = (g_screenCenterX / 2) << 16, o->ofy = (g_screenCenterY / 2) << 16;
    const int farT = g_farClipDepth << 3;
    o->far = farT > 0 ? farT : 0x15800;
    o->tint[0] = g_colorTintEnable ? g_colorTintR : 0;
    o->tint[1] = g_colorTintEnable ? g_colorTintG : 0;
    o->tint[2] = g_colorTintEnable ? g_colorTintB : 0;
    o->emerald = g_trackId == TRACK_RADIANT_EMERALD;
    if (o->emerald) {
        o->em[0] = g_emeraldSineOffX, o->em[1] = g_emeraldSineOffY, o->em[2] = g_emeraldSineOffZ;
        /* the results' decoration: the PC holds its vertices as local + pivot there (WP3), and the sines read that
         * position, so the pivot joins the phase (WP5: Radiant Emerald's results emerald was blue, the PC's orange) */
        if (s_sceneId == 3) o->em[0] += d->kx, o->em[1] += d->ky, o->em[2] += d->kz;
    } else {
        const int *add = s_sceneId == 3 ? s_resAdd : s_sceneAdd;
        o->em[0] = add[0], o->em[1] = add[1], o->em[2] = add[2];
    }
    g_srFrontModelsBuilding = g_srFrontModelsBuilding + 1;
    g_srFrontStats[5] = g_srFrontStats[5] + 1;

}

#if SR_DEBUG_OVERLAY
/* P12e: the arena the front end holds: its lists and a screen's scratch (0-64 KiB, claim()) and the scene pack after
 * them; 0 while a course has the arena */
uint32_t sr_dbgFrontBytes(void)
{
    if (!g_srFront) return 0;
    return SCENE_AT + (s_scene ? ((const struct SrPackHeader *)s_scene)->size : 0);
}
#endif
