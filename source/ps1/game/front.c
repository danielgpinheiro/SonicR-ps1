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
#include "pack_core.h"
#include "sr_pack.h"
#include "gen/srui.h"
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
volatile uint32_t g_srFrontStats[3];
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

/* a VRAM rectangle is about to change: every page in it (texels or CLUT) is gone, and the race's shared pages
 * (SHR.PAK: ICON00 at 832..959, MISC00 / MISC01 from 576 in row 256) go too */
static void invalidate(int x, int y, int w, int h)
{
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
 * invalidated first. */
static void streamTex(FILE *fp, long base, uint32_t size, uint8_t *buf, uint32_t room, const char *what)
{
    if (fseek(fp, base, SEEK_SET) != 0 || fread(buf, 1, 32, fp) != 32) stopWith("read failed:", what);
    const struct SrPackHeader *h = (const struct SrPackHeader *)buf;
    if (memcmp(h->magic, "SRPK", 4) != 0 || h->version != SRPK_VERSION || h->kind != SRPK_KIND_TEX || h->size != size ||
        h->nsec < 3 || h->nsec > SRPK_NSEC_TEX)
        stopWith("not a texture pack:", what);
    const uint32_t tableEnd = 32 + 12u * h->nsec;
    if (fread(buf + 32, 1, tableEnd - 32, fp) != tableEnd - 32) stopWith("read failed:", what);
    const struct SrSectionEntry *sec = (const struct SrSectionEntry *)(buf + 32);
    /* INFO, RECT, PIXL in that order (ui.tex_pack, tex.py): the head is everything before PIXL */
    if (memcmp(sec[0].id, "INFO", 4) || memcmp(sec[1].id, "RECT", 4) || memcmp(sec[2].id, "PIXL", 4))
        stopWith("sections:", what);
    const uint32_t head = sec[2].offset;
    if (head > room || head < tableEnd || sec[1].offset + sec[1].size > head || sec[0].size != sizeof(struct SrTexInfo))
        stopWith("head:", what);
    if (fread(buf + tableEnd, 1, head - tableEnd, fp) != head - tableEnd) stopWith("read failed:", what);
    static const uint8_t zero[4];
    uint32_t crc = sr_crc32(buf, 16, 0);
    crc = sr_crc32(zero, 4, crc);
    crc = sr_crc32(buf + 20, head - 20, crc);
    const uint32_t want = h->crc;
    const struct SrTexInfo *info = (const struct SrTexInfo *)(buf + sec[0].offset);
    const uint32_t nrects = info->nrects;
    if (sec[1].size != nrects * sizeof(struct SrRect)) stopWith("rectangles:", what);
    /* the rectangle table moves to the end of the buffer: the rows are read over the head */
    const uint32_t tbytes = nrects * sizeof(struct SrRect);
    if (head + tbytes > room) stopWith("rectangles:", what);
    struct SrRect *rects = (struct SrRect *)(buf + room - tbytes);
    memmove(rects, buf + sec[1].offset, tbytes);
    const uint32_t chunk = room - tbytes;
    uint32_t pos = head;
    for (uint32_t i = 0; i < nrects; i++) {
        const struct SrRect r = rects[i];
        const uint32_t row = 2u * r.w, bytes = row * r.h;
        if (r.offset < pos || r.offset + bytes > size || row == 0 || row > chunk || r.x + r.w > 1024 || r.y + r.h > 512)
            stopWith("rectangle:", what);
        while (pos < r.offset) { /* the bytes between (alignment): CRC only */
            const uint32_t n = r.offset - pos < chunk ? r.offset - pos : chunk;
            if (fread(buf, 1, n, fp) != n) stopWith("read failed:", what);
            crc = sr_crc32(buf, n, crc);
            pos += n;
        }
        invalidate(r.x, r.y, r.w, r.h);
        const uint32_t rows = chunk / row;
        for (uint32_t y = 0; y < r.h; y += rows) {
            const uint32_t n = r.h - y < rows ? r.h - y : rows;
            if (fread(buf, 1, n * row, fp) != n * row) stopWith("read failed:", what);
            crc = sr_crc32(buf, n * row, crc);
            upload(buf, r.x, (int)(r.y + y), r.w, (int)n);
            pos += n * row;
        }
    }
    while (pos < size) { /* the sector padding */
        const uint32_t n = size - pos < chunk ? size - pos : chunk;
        if (fread(buf, 1, n, fp) != n) stopWith("read failed:", what);
        crc = sr_crc32(buf, n, crc);
        pos += n;
    }
    if (crc != want) stopWith("CRC:", what);
}

/* The front end's memory is the course arena (sr_consoleCourseArena): every race setup, a replay's too, loads its
 * course pack again (main.c race_setup -> InitLevel), so between the end of a race and the next course load the
 * arena holds nothing live. The first front-only page after a race claims it (the course pack is dropped); the course
 * load takes it back (sr_frontRaceLoad: the scene shows the frozen picture meanwhile). Layout: the list, its keys and
 * order, the stream buffer. */
#define STREAM_ROOM 16384u
static struct SrUiEntry (*s_dir)[24]; /* [2][24], in the claimed arena */
static uint8_t s_dirCount[2], s_dirSet[2];
static uint16_t *s_clut;   /* [256], in the claimed arena */
static uint8_t *s_tintBlue; /* [256] */
static uint8_t *s_buf;
static uint32_t s_room;

extern void sr_courseDrop(void); /* sr_course.c */

static uint8_t *s_arenaEnd;

static void claim(void)
{
    if (g_srFront) return;
    uint32_t room = 0;
    uint8_t *a = sr_consoleCourseArena(&room);
    s_arenaEnd = a + room;
    const uint32_t need = SR_FRONT_PRIMS * (sizeof(struct SrFrontPrim) + 4 + 1) + STREAM_ROOM + 512 + 256 +
                          2 * 24 * sizeof(struct SrUiEntry);
    if (!a || room < need) stopWith("course arena too small for", "the front end");
    sr_courseDrop();
    g_srFront = (struct SrFrontPrim *)a;
    s_key = (uint32_t *)(a + SR_FRONT_PRIMS * sizeof(struct SrFrontPrim));
    g_srFrontOrder = (uint8_t *)(s_key + SR_FRONT_PRIMS);
    s_buf = g_srFrontOrder + SR_FRONT_PRIMS;
    s_room = STREAM_ROOM;
    s_clut = (uint16_t *)(s_buf + STREAM_ROOM);
    s_tintBlue = (uint8_t *)(s_clut + 256);
    s_dir = (struct SrUiEntry (*)[24])(s_tintBlue + 256);
    s_dirCount[0] = s_dirCount[1] = 0; /* read again after a race */
    g_srFrontCount = 0, g_srFrontBuilding = 0;
}

/* zeroed scratch for a screen's own arrays, after the front end's (CreditsScreen: the glyph list and font tables);
 * valid until the next course load */
void *sr_frontScratch(unsigned int bytes)
{
    claim();
    uint8_t *p = (uint8_t *)(((uintptr_t)(s_dir + 2) + 7) & ~(uintptr_t)7);
    if (p + bytes > s_arenaEnd) stopWith("course arena too small for", "a screen's scratch");
    memset(p, 0, bytes);
    return p;
}

static void bufGet(const char *what)
{
    claim();
    (void)what;
}

static void bufPut(void) {}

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
        FILE *fp = fopen(path, "rb");
        if (!fp) stopWith("no", path);
        if (fread(buf, 1, SRPK_SECTOR, fp) != SRPK_SECTOR) stopWith("read failed:", path);
        fclose(fp);
        const struct SrPackHeader *h = (const struct SrPackHeader *)buf;
        if (h->size != SRPK_SECTOR || sr_packCheck(buf, SRPK_SECTOR, SRPK_KIND_UI) != SR_PK_OK) stopWith("bad directory:", path);
        uint32_t n = 0;
        const struct SrUiInfo *info = (const struct SrUiInfo *)sr_packSection(buf, SRPK_ID('I', 'N', 'F', 'O'), &n);
        const struct SrUiEntry *e = (const struct SrUiEntry *)sr_packSection(buf, SRPK_ID('U', 'D', 'I', 'R'), &n);
        if (!info || !e || info->npages > 24 || info->lang != set) stopWith("bad directory:", path);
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
    FILE *fp = fopen(path, "rb");
    if (!fp) stopWith("no", path);
    streamTex(fp, (long)e->offset, e->size, s_buf, s_room, p->name);
    fclose(fp);
    bufPut();
    s_inVram[page] = 1, s_vramLang[page] = (uint8_t)g_srUiLang;
}

static void ensureScene(void)
{
    if (s_sceneInVram) return;
    bufGet("FRTEX.PAK");
    FILE *fp = fopen("UI/FRTEX.PAK", "rb");
    if (!fp) stopWith("no", "UI/FRTEX.PAK");
    fseek(fp, 0, SEEK_END);
    const long size = ftell(fp);
    streamTex(fp, 0, (uint32_t)size, s_buf, s_room, "FRTEX.PAK");
    fclose(fp);
    bufPut();
    s_sceneInVram = 1;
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
    /* the arena goes to the course: the scene shows the frozen picture until a menu presents again */
    g_srFrontFrozen = 1;
    g_srFront = NULL, g_srFrontOrder = NULL, s_key = NULL, s_buf = NULL, s_clut = NULL, s_tintBlue = NULL, s_dir = NULL;
    g_srFrontCount = 0, g_srFrontBuilding = 0;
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
    if (page == -1) return;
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
    g_srFrontFrozen = 0;
    g_srFrontStats[0] = g_srFrontStats[0] + 1;
#ifdef SONICR_ORACLE /* the test kind: frame-numbered shots (testmode.c) */
    extern void sr_testPresent(void);
    sr_testPresent();
#endif
}
