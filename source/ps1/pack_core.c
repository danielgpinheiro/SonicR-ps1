/* Pack checks: see pack_core.h. Shared by the console (pack.cpp) and the host twin. */
#include "pack_core.h"

#include <stddef.h>

/* gen/srpack.h checks its record sizes with static_assert (C11 spells it _Static_assert; no <assert.h> on the PS1). */
#ifndef static_assert
#define static_assert _Static_assert
#endif

#include "gen/srpack.h"

static uint32_t s_crcTable[256];

static void crcInit(void)
{
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
        s_crcTable[i] = c;
    }
}

static uint32_t idOf(const char id[4])
{
    return SRPK_ID((uint8_t)id[0], (uint8_t)id[1], (uint8_t)id[2], (uint8_t)id[3]);
}

static int overlaps(int x, int y, int w, int h, int x2, int y2, int w2, int h2)
{
    return x < x2 + w2 && x2 < x + w && y < y2 + h2 && y2 < y + h;
}

/* An upload rectangle may land anywhere but psyqo's framebuffers (0,0) and (0,256), 320x240 each, and the font at
 * (960,0) 64x48 (tools/ps1/srconv/tex.py FRAMEBUFFERS, SYSTEM_RECT; the rest of that slot: P08's HUD atlas). */
static int rectOk(int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > 1024 || y + h > 512 || ((w * h) & 1)) return 0;
    return !overlaps(x, y, w, h, 0, 0, 320, 240) && !overlaps(x, y, w, h, 0, 256, 320, 240) &&
           !overlaps(x, y, w, h, 960, 0, 64, 48);
}

/* A section of count records of size rec: null when count is 0 and the section is absent; *ok cleared on a size
 * mismatch. */
static const void *table(const uint8_t *pack, const char *id, uint32_t count, uint32_t rec, int *ok)
{
    uint32_t size = 0;
    const uint8_t *p = sr_packSection(pack, SRPK_ID(id[0], id[1], id[2], id[3]), &size);
    if (count == 0 && !p) return NULL;
    if (!p || size != count * rec) *ok = 0;
    return p;
}

static uint32_t checkCourse(const uint8_t *pack)
{
    uint32_t size = 0;
    const struct SrCourseInfo *info =
        (const struct SrCourseInfo *)sr_packSection(pack, SRPK_ID('I', 'N', 'F', 'O'), &size);
    if (!info || size != sizeof(struct SrCourseInfo)) return SR_PK_COUNTS;
    int ok = 1;
    const struct SrPart *parts = table(pack, "PART", info->nparts, sizeof(struct SrPart), &ok);
    table(pack, "PVTX", info->npvtx, sizeof(struct SrVertex), &ok);
    const struct SrStripFace *pfac = table(pack, "PFAC", info->npfac, sizeof(struct SrStripFace), &ok);
    const struct SrDeco *decs = table(pack, "DECO", info->ndecs, sizeof(struct SrDeco), &ok);
    table(pack, "DVTX", info->ndvtx, sizeof(struct SrVertex), &ok);
    const struct SrDecoFace *dfac = table(pack, "DFAC", info->ndfac, sizeof(struct SrDecoFace), &ok);
    table(pack, "TREF", info->ntref, sizeof(struct SrTexRef), &ok);
    table(pack, "SUBS", info->nsubs, sizeof(struct SrSub), &ok);
    if (!ok) return SR_PK_COUNTS;
    for (uint32_t i = 0; i < info->nparts; i++) {
        const struct SrPart *p = &parts[i];
        if (p->vfirst + p->vcount > info->npvtx || p->ffirst + p->fcount > info->npfac ||
            p->sfirst + p->scount > info->nsubs)
            return SR_PK_COUNTS;
    }
    for (uint32_t i = 0; i < info->npfac; i++)
        if (pfac[i].tref >= info->ntref) return SR_PK_COUNTS;
    for (uint32_t i = 0; i < info->ndecs; i++) {
        const struct SrDeco *d = &decs[i];
        const uint32_t nf = (uint32_t)d->ntris + d->nquads;
        if (d->vfirst + d->vcount > info->ndvtx || d->ffirst + nf > info->ndfac) return SR_PK_COUNTS;
        for (uint32_t f = d->ffirst; f < d->ffirst + nf; f++) {
            const struct SrDecoFace *q = &dfac[f];
            if (q->tref >= info->ntref) return SR_PK_COUNTS;
            const uint32_t idx[4] = {q->i0 | ((q->hi & 1u) << 8), q->i1 | ((q->hi & 2u) << 7),
                                     q->i2 | ((q->hi & 4u) << 6), q->i3 | ((q->hi & 8u) << 5)};
            for (uint32_t k = 0; k < 4; k++)
                if (idx[k] >= d->vcount) return SR_PK_COUNTS;
        }
    }
    /* the ground grid: all four sections or none of GRID / GVIS / GTRF, with the tile map they index */
    uint32_t gs = 0, vs = 0, ts = 0, ms = 0;
    const uint8_t *grid = sr_packSection(pack, SRPK_ID('G', 'R', 'I', 'D'), &gs);
    const uint8_t *gvis = sr_packSection(pack, SRPK_ID('G', 'V', 'I', 'S'), &vs);
    const uint8_t *gtrf = sr_packSection(pack, SRPK_ID('G', 'T', 'R', 'F'), &ts);
    const uint8_t *tmap = sr_packSection(pack, SRPK_ID('T', 'M', 'A', 'P'), &ms);
    if (grid || gvis || gtrf) {
        if (!grid || !gvis || !gtrf || !tmap || gs != sizeof(struct SrGridInfo) || vs != 120 ||
            ts != 120 * sizeof(struct SrTexRef) || ms != 65536)
            return SR_PK_COUNTS;
    }
    return SR_PK_OK;
}

static uint32_t checkTex(const uint8_t *pack, uint32_t fileSize)
{
    uint32_t size = 0;
    const struct SrTexInfo *info = (const struct SrTexInfo *)sr_packSection(pack, SRPK_ID('I', 'N', 'F', 'O'), &size);
    if (!info || size != sizeof(struct SrTexInfo)) return SR_PK_COUNTS;
    int ok = 1;
    const struct SrRect *rects = table(pack, "RECT", info->nrects, sizeof(struct SrRect), &ok);
    if (!ok) return SR_PK_COUNTS;
    for (uint32_t i = 0; i < info->nrects; i++) {
        const struct SrRect *r = &rects[i];
        if (!rectOk(r->x, r->y, r->w, r->h) || (r->offset & 3) || r->offset + 2u * r->w * r->h > fileSize)
            return SR_PK_COUNTS;
    }
    return SR_PK_OK;
}

static uint32_t checkSky(const uint8_t *pack)
{
    uint32_t size = 0, psize = 0;
    const struct SrSkyInfo *info = (const struct SrSkyInfo *)sr_packSection(pack, SRPK_ID('I', 'N', 'F', 'O'), &size);
    const uint8_t *pixl = sr_packSection(pack, SRPK_ID('P', 'I', 'X', 'L'), &psize);
    if (!info || size != sizeof(struct SrSkyInfo) || !pixl || psize != (128u * 256u + 256u) * 2u) return SR_PK_COUNTS;
    if (!rectOk(info->x, info->y, 128, 256) || !rectOk(info->clut_x, info->clut_y, 256, 1)) return SR_PK_COUNTS;
    return SR_PK_OK;
}

/* A UI pack's directory (P11): the file's first sectors only (its header's size); each page is a texture pack on
 * its own sector after it, checked when it is read (game/front.c) */
static uint32_t checkUi(const uint8_t *pack)
{
    uint32_t n = 0, nd = 0;
    const struct SrPackHeader *h = (const struct SrPackHeader *)pack;
    const struct SrUiInfo *info = (const struct SrUiInfo *)sr_packSection(pack, SRPK_ID('I', 'N', 'F', 'O'), &n);
    const struct SrUiEntry *e = (const struct SrUiEntry *)sr_packSection(pack, SRPK_ID('U', 'D', 'I', 'R'), &nd);
    if (!info || n != sizeof(*info) || !e || nd != info->npages * sizeof(*e)) return SR_PK_COUNTS;
    for (uint32_t i = 0; i < info->npages; i++)
        if ((e[i].offset % SRPK_SECTOR) || e[i].offset < h->size || (e[i].size % SRPK_SECTOR) || !e[i].size ||
            (e[i].depth != 4 && e[i].depth != 8 && e[i].depth != 16))
            return SR_PK_COUNTS;
    return SR_PK_OK;
}

uint32_t sr_crc32(const uint8_t *data, uint32_t size, uint32_t crc)
{
    if (!s_crcTable[1]) crcInit();
    crc = ~crc;
    for (uint32_t i = 0; i < size; i++) crc = s_crcTable[(crc ^ data[i]) & 0xff] ^ (crc >> 8);
    return ~crc;
}

/* A racer pack (P08): section sizes from the counts, every face's vertices inside its racer, every animation file
 * inside the frames. */
static uint32_t checkChar(const uint8_t *pack)
{
    uint32_t n = 0, nl = 0, nv = 0, nf = 0, nl2 = 0, na = 0, nfr = 0;
    const struct SrCharInfo *info = (const struct SrCharInfo *)sr_packSection(pack, SRPK_ID('I', 'N', 'F', 'O'), &n);
    const struct SrCharLimb *limb = (const struct SrCharLimb *)sr_packSection(pack, SRPK_ID('L', 'I', 'M', 'B'), &nl);
    const uint8_t *cv = sr_packSection(pack, SRPK_ID('C', 'V', 'T', 'X'), &nv);
    const struct SrCharFace *cf = (const struct SrCharFace *)sr_packSection(pack, SRPK_ID('C', 'F', 'A', 'C'), &nf);
    const uint8_t *lg = sr_packSection(pack, SRPK_ID('L', 'G', 'H', 'T'), &nl2);
    const struct SrCharAnim *an = (const struct SrCharAnim *)sr_packSection(pack, SRPK_ID('A', 'N', 'I', 'M'), &na);
    const uint8_t *fr = sr_packSection(pack, SRPK_ID('F', 'R', 'A', 'M'), &nfr);
    uint32_t nm = 0;
    const uint16_t *fm = (const uint16_t *)sr_packSection(pack, SRPK_ID('F', 'M', 'A', 'P'), &nm);
    if (!info || n != sizeof(*info) || !limb || !cv || !cf || !lg || !fr) return SR_PK_COUNTS;
    /* P13 WP1: a menu pack (flags bit1) has lighting row 0, no ANIM and a frame map naming frames it holds */
    const int menu = info->flags & 2;
    if (menu ? (an || !fm || !info->nlimbs) : (!an || fm)) return SR_PK_COUNTS;
    const uint32_t entry = (info->flags & 1) ? 24 : 9;
    if (nl != info->nlimbs * sizeof(*limb) || nv != info->nverts * sizeof(struct SrCharVertex) ||
        nf != info->nfaces * sizeof(*cf) || nl2 != info->nverts * (menu ? 2u : 64u) ||
        na != info->nanims * sizeof(*an) || nfr != info->nentries * entry)
        return SR_PK_COUNTS;
    if (menu) {
        if (nm < 2 || (nm & 1) || fm[0] == 0xFFFFu) return SR_PK_COUNTS; /* frame 0 is the drawer's fallback */
        for (uint32_t i = 0; i < nm / 2; i++)
            if (fm[i] != 0xFFFFu && (uint32_t)(fm[i] + 1) * info->nlimbs > info->nentries) return SR_PK_COUNTS;
    }
    for (uint32_t i = 0; i < info->nlimbs; i++)
        if (limb[i].vfirst + limb[i].vcount > info->nverts || limb[i].ffirst + limb[i].fcount > info->nfaces)
            return SR_PK_COUNTS;
    for (uint32_t i = 0; i < info->nfaces; i++)
        if (cf[i].v0 >= info->nverts || cf[i].v1 >= info->nverts || cf[i].v2 >= info->nverts ||
            cf[i].v3 >= info->nverts || cf[i].page > 1)
            return SR_PK_COUNTS;
    for (uint32_t i = 0; i < info->nanims; i++)
        if (an[i].first + an[i].count > info->nentries) return SR_PK_COUNTS;
    return SR_PK_OK;
}

uint32_t sr_packCheck(const uint8_t *pack, uint32_t fileSize, uint16_t kind)
{
    return sr_packCheckRead(pack, fileSize, fileSize, kind);
}

/* The first `have` bytes of a pack of fileSize bytes are in memory; the rest is the zero padding the converter
 * writes, read as zeros for the CRC (P08: the racer packs are read without it). Sections must lie in what is held. */
uint32_t sr_packCheckRead(const uint8_t *pack, uint32_t have, uint32_t fileSize, uint16_t kind)
{
    const struct SrPackHeader *h = (const struct SrPackHeader *)pack;
    if (have < sizeof(struct SrPackHeader) || have > fileSize || idOf(h->magic) != SRPK_MAGIC ||
        h->version != SRPK_VERSION || h->kind != kind)
        return SR_PK_MAGIC;
    if (h->size != fileSize || (fileSize % SRPK_SECTOR)) return SR_PK_SIZE;
    /* CRC with the crc field (offset 16) read as zero */
    static const uint8_t zero[64] = {0};
    uint32_t crc = sr_crc32(pack, 16, 0);
    crc = sr_crc32(zero, 4, crc);
    crc = sr_crc32(pack + 20, have - 20, crc);
    for (uint32_t left = fileSize - have; left;) {
        const uint32_t k = left < sizeof(zero) ? left : sizeof(zero);
        crc = sr_crc32(zero, k, crc);
        left -= k;
    }
    if (crc != h->crc) return SR_PK_CRC;
    fileSize = have;
    const uint32_t *order = kind == SRPK_KIND_COURSE ? srpkSectionsCourse
                            : kind == SRPK_KIND_TEX  ? srpkSectionsTex
                            : kind == SRPK_KIND_CHAR ? srpkSectionsChar
                            : kind == SRPK_KIND_UI   ? srpkSectionsUi
                                                     : srpkSectionsSky;
    const uint32_t norder = kind == SRPK_KIND_COURSE ? SRPK_NSEC_COURSE
                            : kind == SRPK_KIND_TEX  ? SRPK_NSEC_TEX
                            : kind == SRPK_KIND_CHAR ? SRPK_NSEC_CHAR
                            : kind == SRPK_KIND_UI   ? SRPK_NSEC_UI
                                                     : SRPK_NSEC_SKY;
    const struct SrSectionEntry *sec = (const struct SrSectionEntry *)(pack + sizeof(struct SrPackHeader));
    const uint32_t tableEnd = sizeof(struct SrPackHeader) + h->nsec * sizeof(struct SrSectionEntry);
    if (h->nsec == 0 || h->nsec > norder || tableEnd > fileSize) return SR_PK_TABLE;
    uint32_t at = 0;
    for (uint32_t i = 0; i < h->nsec; i++) {
        const uint32_t id = idOf(sec[i].id);
        while (at < norder && order[at] != id) at++;
        if (at == norder) return SR_PK_TABLE; /* unknown id or out of order */
        at++;
        if ((sec[i].offset & 3) || sec[i].offset < tableEnd || sec[i].offset > fileSize ||
            sec[i].size > fileSize - sec[i].offset)
            return SR_PK_TABLE;
    }
    if (idOf(sec[0].id) != SRPK_ID('I', 'N', 'F', 'O')) return SR_PK_TABLE;
    if (kind == SRPK_KIND_COURSE) return checkCourse(pack);
    if (kind == SRPK_KIND_TEX) return checkTex(pack, fileSize);
    if (kind == SRPK_KIND_CHAR) return checkChar(pack);
    if (kind == SRPK_KIND_UI) return checkUi(pack);
    return checkSky(pack);
}

const uint8_t *sr_packSection(const uint8_t *pack, uint32_t id, uint32_t *size)
{
    const struct SrPackHeader *h = (const struct SrPackHeader *)pack;
    const struct SrSectionEntry *sec = (const struct SrSectionEntry *)(pack + sizeof(struct SrPackHeader));
    for (uint32_t i = 0; i < h->nsec; i++)
        if (idOf(sec[i].id) == id) {
            if (size) *size = sec[i].size;
            return pack + sec[i].offset;
        }
    if (size) *size = 0;
    return NULL;
}
