/* Pack reader: see pack.hh. */
#include "pack.hh"

#include <psyqo/hardware/gpu.hh>
#include <psyqo/kernel.hh>

#include "gen/srpack.h"
#include "srbuild.h"
#if SR_TEST
#include "platform/vramread.hh"
#endif

volatile uint32_t g_srLoad[sr::kLoadRows][sr::kLdCount];

namespace sr {

namespace {

uint32_t s_crcTable[256];

void crcInit() {
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t c = i;
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1u)));
        s_crcTable[i] = c;
    }
}

uint32_t idOf(const char id[4]) {
    return SRPK_ID((uint8_t)id[0], (uint8_t)id[1], (uint8_t)id[2], (uint8_t)id[3]);
}

bool overlaps(int x, int y, int w, int h, int x2, int y2, int w2, int h2) {
    return x < x2 + w2 && x2 < x + w && y < y2 + h2 && y2 < y + h;
}

/* An upload rectangle may land anywhere but psyqo's framebuffers (0,0) and (0,256), 320x240 each, and the system
 * slot (960,0) 64x256 (tools/ps1/srconv/tex.py FRAMEBUFFERS, SYSTEM_RECT: the font and the boot scene's texture). */
bool rectOk(int x, int y, int w, int h) {
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x + w > 1024 || y + h > 512 || ((w * h) & 1)) return false;
    return !overlaps(x, y, w, h, 0, 0, 320, 240) && !overlaps(x, y, w, h, 0, 256, 320, 240) &&
           !overlaps(x, y, w, h, 960, 0, 64, 256);
}

template <typename T>
const T *table(const uint8_t *pack, const char *id, uint32_t count, bool *ok) {
    uint32_t size = 0;
    const uint8_t *p = packSection(pack, SRPK_ID(id[0], id[1], id[2], id[3]), &size);
    if (count == 0 && !p) return nullptr;
    if (!p || size != count * sizeof(T)) *ok = false;
    return reinterpret_cast<const T *>(p);
}

PackStatus checkCourse(const uint8_t *pack) {
    uint32_t size = 0;
    const SrCourseInfo *info = reinterpret_cast<const SrCourseInfo *>(packSection(pack, SRPK_ID('I', 'N', 'F', 'O'), &size));
    if (!info || size != sizeof(SrCourseInfo)) return kPkCounts;
    bool ok = true;
    const SrPart *parts = table<SrPart>(pack, "PART", info->nparts, &ok);
    table<SrVertex>(pack, "PVTX", info->npvtx, &ok);
    const SrStripFace *pfac = table<SrStripFace>(pack, "PFAC", info->npfac, &ok);
    const SrDeco *decs = table<SrDeco>(pack, "DECO", info->ndecs, &ok);
    table<SrVertex>(pack, "DVTX", info->ndvtx, &ok);
    const SrDecoFace *dfac = table<SrDecoFace>(pack, "DFAC", info->ndfac, &ok);
    table<SrTexRef>(pack, "TREF", info->ntref, &ok);
    table<SrSub>(pack, "SUBS", info->nsubs, &ok);
    if (!ok) return kPkCounts;
    for (uint32_t i = 0; i < info->nparts; i++) {
        const SrPart &p = parts[i];
        if (p.vfirst + p.vcount > info->npvtx || p.ffirst + p.fcount > info->npfac ||
            p.sfirst + p.scount > info->nsubs)
            return kPkCounts;
    }
    for (uint32_t i = 0; i < info->npfac; i++)
        if (pfac[i].tref >= info->ntref) return kPkCounts;
    for (uint32_t i = 0; i < info->ndecs; i++) {
        const SrDeco &d = decs[i];
        const uint32_t nf = d.ntris + d.nquads;
        if (d.vfirst + d.vcount > info->ndvtx || d.ffirst + nf > info->ndfac) return kPkCounts;
        for (uint32_t f = d.ffirst; f < d.ffirst + nf; f++) {
            const SrDecoFace &q = dfac[f];
            if (q.tref >= info->ntref) return kPkCounts;
            const uint32_t idx[4] = {q.i0 | ((q.hi & 1u) << 8), q.i1 | ((q.hi & 2u) << 7), q.i2 | ((q.hi & 4u) << 6),
                                     q.i3 | ((q.hi & 8u) << 5)};
            for (uint32_t k = 0; k < 4; k++)
                if (idx[k] >= d.vcount) return kPkCounts;
        }
    }
    /* the ground grid: all four sections or none of GRID / GVIS / GTRF, with the tile map they index */
    uint32_t gs = 0, vs = 0, ts = 0, ms = 0;
    const uint8_t *grid = packSection(pack, SRPK_ID('G', 'R', 'I', 'D'), &gs);
    const uint8_t *gvis = packSection(pack, SRPK_ID('G', 'V', 'I', 'S'), &vs);
    const uint8_t *gtrf = packSection(pack, SRPK_ID('G', 'T', 'R', 'F'), &ts);
    const uint8_t *tmap = packSection(pack, SRPK_ID('T', 'M', 'A', 'P'), &ms);
    if (grid || gvis || gtrf) {
        if (!grid || !gvis || !gtrf || !tmap || gs != sizeof(SrGridInfo) || vs != 120 ||
            ts != 120 * sizeof(SrTexRef) || ms != 65536)
            return kPkCounts;
    }
    return kPkOk;
}

PackStatus checkTex(const uint8_t *pack, uint32_t fileSize) {
    uint32_t size = 0;
    const SrTexInfo *info = reinterpret_cast<const SrTexInfo *>(packSection(pack, SRPK_ID('I', 'N', 'F', 'O'), &size));
    if (!info || size != sizeof(SrTexInfo)) return kPkCounts;
    bool ok = true;
    const SrRect *rects = table<SrRect>(pack, "RECT", info->nrects, &ok);
    if (!ok) return kPkCounts;
    for (uint32_t i = 0; i < info->nrects; i++) {
        const SrRect &r = rects[i];
        if (!rectOk(r.x, r.y, r.w, r.h) || (r.offset & 3) || r.offset + 2u * r.w * r.h > fileSize) return kPkCounts;
    }
    return kPkOk;
}

PackStatus checkSky(const uint8_t *pack) {
    uint32_t size = 0, psize = 0;
    const SrSkyInfo *info = reinterpret_cast<const SrSkyInfo *>(packSection(pack, SRPK_ID('I', 'N', 'F', 'O'), &size));
    const uint8_t *pixl = packSection(pack, SRPK_ID('P', 'I', 'X', 'L'), &psize);
    if (!info || size != sizeof(SrSkyInfo) || !pixl || psize != (128u * 256u + 256u) * 2u) return kPkCounts;
    if (!rectOk(info->x, info->y, 128, 256) || !rectOk(info->clut_x, info->clut_y, 256, 1)) return kPkCounts;
    return kPkOk;
}

/* The upload queue: one pack at a time, from the loader to the frame loop. */
const uint8_t *volatile s_job = nullptr;
volatile unsigned s_jobRow = 0;
std::coroutine_handle<> s_waiter;

#if SR_TEST
uint16_t s_row[512];
uint32_t readBack(uint32_t crc, int x, int y, int w, int h) {
    for (int j = 0; j < h; j++) {
        vramRead(s_row, x, y + j, w, 1);
        crc = crc32(reinterpret_cast<const uint8_t *>(s_row), 2u * w, crc);
    }
    return crc;
}
#endif

}  // namespace

uint32_t crc32(const uint8_t *data, uint32_t size, uint32_t crc) {
    if (!s_crcTable[1]) crcInit();
    crc = ~crc;
    for (uint32_t i = 0; i < size; i++) crc = s_crcTable[(crc ^ data[i]) & 0xff] ^ (crc >> 8);
    return ~crc;
}

PackStatus packCheck(const uint8_t *pack, uint32_t fileSize, uint16_t kind) {
    const SrPackHeader *h = reinterpret_cast<const SrPackHeader *>(pack);
    if (fileSize < sizeof(SrPackHeader) || idOf(h->magic) != SRPK_MAGIC || h->version != SRPK_VERSION ||
        h->kind != kind)
        return kPkMagic;
    if (h->size != fileSize || (fileSize % SRPK_SECTOR)) return kPkSize;
    /* CRC with the crc field (offset 16) read as zero */
    static const uint8_t zero[4] = {0, 0, 0, 0};
    uint32_t crc = crc32(pack, 16);
    crc = crc32(zero, 4, crc);
    crc = crc32(pack + 20, fileSize - 20, crc);
    if (crc != h->crc) return kPkCrc;
    const uint32_t *order = kind == SRPK_KIND_COURSE ? srpkSectionsCourse
                            : kind == SRPK_KIND_TEX  ? srpkSectionsTex
                                                     : srpkSectionsSky;
    const uint32_t norder = kind == SRPK_KIND_COURSE ? SRPK_NSEC_COURSE
                            : kind == SRPK_KIND_TEX  ? SRPK_NSEC_TEX
                                                     : SRPK_NSEC_SKY;
    const SrSectionEntry *sec = reinterpret_cast<const SrSectionEntry *>(pack + sizeof(SrPackHeader));
    const uint32_t tableEnd = sizeof(SrPackHeader) + h->nsec * sizeof(SrSectionEntry);
    if (h->nsec == 0 || h->nsec > norder || tableEnd > fileSize) return kPkTable;
    uint32_t at = 0;
    for (uint32_t i = 0; i < h->nsec; i++) {
        const uint32_t id = idOf(sec[i].id);
        while (at < norder && order[at] != id) at++;
        if (at == norder) return kPkTable; /* unknown id or out of order */
        at++;
        if ((sec[i].offset & 3) || sec[i].offset < tableEnd || sec[i].offset > fileSize ||
            sec[i].size > fileSize - sec[i].offset)
            return kPkTable;
    }
    if (idOf(sec[0].id) != SRPK_ID('I', 'N', 'F', 'O')) return kPkTable;
    if (kind == SRPK_KIND_COURSE) return checkCourse(pack);
    if (kind == SRPK_KIND_TEX) return checkTex(pack, fileSize);
    return checkSky(pack);
}

const uint8_t *packSection(const uint8_t *pack, uint32_t id, uint32_t *size) {
    const SrPackHeader *h = reinterpret_cast<const SrPackHeader *>(pack);
    const SrSectionEntry *sec = reinterpret_cast<const SrSectionEntry *>(pack + sizeof(SrPackHeader));
    for (uint32_t i = 0; i < h->nsec; i++)
        if (idOf(sec[i].id) == id) {
            if (size) *size = sec[i].size;
            return pack + sec[i].offset;
        }
    if (size) *size = 0;
    return nullptr;
}

PackUploadAwaiter packUpload(const uint8_t *pack, unsigned row) {
    s_jobRow = row;
    s_job = pack;
    return {};
}

bool PackUploadAwaiter::await_ready() const { return s_job == nullptr; }

void PackUploadAwaiter::await_suspend(std::coroutine_handle<> handle) { s_waiter = handle; }

void packService(psyqo::GPU &gpu) {
    const uint8_t *pack = s_job;
    if (!pack) return;
    /* The previous frame's chain may still be going to the GPU: one GPU DMA at a time. */
    gpu.waitChainIdle();
    gpu.waitReady();
    const uint32_t t0 = gpu.getLiveFrameCount();
    const SrPackHeader *h = reinterpret_cast<const SrPackHeader *>(pack);
    uint32_t vcrc = 0;
    if (h->kind == SRPK_KIND_TEX) {
        uint32_t size = 0;
        const SrTexInfo *info = reinterpret_cast<const SrTexInfo *>(packSection(pack, SRPK_ID('I', 'N', 'F', 'O'), &size));
        const SrRect *rects = reinterpret_cast<const SrRect *>(packSection(pack, SRPK_ID('R', 'E', 'C', 'T'), &size));
        for (uint32_t i = 0; i < info->nrects; i++) {
            const SrRect &r = rects[i];
            gpu.uploadToVRAM(reinterpret_cast<const uint16_t *>(pack + r.offset),
                             {.pos = {{.x = int16_t(r.x), .y = int16_t(r.y)}},
                              .size = {{.w = int16_t(r.w), .h = int16_t(r.h)}}});
        }
#if SR_TEST
        gpu.waitReady();
        for (uint32_t i = 0; i < info->nrects; i++) vcrc = readBack(vcrc, rects[i].x, rects[i].y, rects[i].w, rects[i].h);
#endif
    } else if (h->kind == SRPK_KIND_SKY) {
        uint32_t size = 0;
        const SrSkyInfo *info = reinterpret_cast<const SrSkyInfo *>(packSection(pack, SRPK_ID('I', 'N', 'F', 'O'), &size));
        const uint16_t *pixl = reinterpret_cast<const uint16_t *>(packSection(pack, SRPK_ID('P', 'I', 'X', 'L'), &size));
        gpu.uploadToVRAM(pixl, {.pos = {{.x = int16_t(info->x), .y = int16_t(info->y)}}, .size = {{.w = 128, .h = 256}}});
        gpu.uploadToVRAM(pixl + 128 * 256, {.pos = {{.x = int16_t(info->clut_x), .y = int16_t(info->clut_y)}},
                                            .size = {{.w = 256, .h = 1}}});
#if SR_TEST
        gpu.waitReady();
        vcrc = readBack(vcrc, info->x, info->y, 128, 256);
        vcrc = readBack(vcrc, info->clut_x, info->clut_y, 256, 1);
#endif
    }
    const unsigned row = s_jobRow;
    g_srLoad[row][kLdUploadVbl] = gpu.getLiveFrameCount() - t0;
    g_srLoad[row][kLdVramCrc] = vcrc;
    s_job = nullptr;
    if (s_waiter) {
        const std::coroutine_handle<> h = s_waiter;
        s_waiter = nullptr;
        psyqo::Kernel::queueCallback([h]() { h.resume(); });
    }
}

}  // namespace sr
