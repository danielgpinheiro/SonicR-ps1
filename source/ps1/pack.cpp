/* Pack reader: see pack.hh. The checks live in pack_core.c (C, shared with the host twin). */
#include "pack.hh"

#include <psyqo/hardware/gpu.hh>
#include <psyqo/kernel.hh>

#include "gen/srpack.h"
#include "pack_core.h"
#include "srbuild.h"
#if SR_TEST
#include "platform/vramread.hh"
#endif

volatile uint32_t g_srLoad[sr::kLoadRows][sr::kLdCount];

namespace sr {

static_assert(int(kPkOk) == SR_PK_OK && int(kPkCrc) == SR_PK_CRC && int(kPkCounts) == SR_PK_COUNTS, "pack_core.h statuses");

namespace {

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

/* The checks are plain C, shared with the host twin (pack_core.c). */
uint32_t crc32(const uint8_t *data, uint32_t size, uint32_t crc) { return sr_crc32(data, size, crc); }

PackStatus packCheck(const uint8_t *pack, uint32_t fileSize, uint16_t kind) {
    return static_cast<PackStatus>(sr_packCheck(pack, fileSize, kind));
}

const uint8_t *packSection(const uint8_t *pack, uint32_t id, uint32_t *size) { return sr_packSection(pack, id, size); }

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
