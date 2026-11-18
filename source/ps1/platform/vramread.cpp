/*
 * VRAM → CPU readback .
 *
 * Why this exists: the emulator's screenshot follows the display-area registers, so it cannot tell a correct
 * framebuffer apart from a stale one when the display setup itself is what is being tested. GP0(C0h) asks the
 * GPU, on a real console too: any VRAM rectangle comes back through GPUREAD.
 *
 * The readback is only servicable when no DMA chain is in flight, and psyqo's chain status settles on the next
 * flip, so the frame that follows a request builds no chain at all and the read happens on the frame after it.
 * Call vramPoll() once per frame, before anything is chained; false means "draw nothing this frame".
 */
#include "platform/vramread.hh"

#include <psyqo/hardware/gpu.hh>

#include "srbuild.h"

namespace sr {

volatile uint32_t vramRequest;
volatile uint32_t vramDone;
volatile uint16_t vramRect[4] = {0, 0, kVramDumpW, kVramDumpH};
volatile uint32_t vramSum;
volatile uint32_t vramCalls;

#if SR_TEST && !SR_GAME /* gametest: no dump buffer (160 KiB; P07) */
uint16_t vramBuf[kVramDumpW * kVramDumpH];
#else
uint16_t *const vramBuf = nullptr;
#endif

namespace {

/* GP0(A0h)/C0h take the position and the size as their own words after the command (psx-spx, memory transfer
 * commands: "the remaining 29 bits are ignored"); the image data then goes through GP0 (write) or GPUREAD
 * (read), two halfwords per 32-bit word, left halfword first. */
void startTransfer(uint32_t command, int x, int y, int w, int h) {
    psyqo::Hardware::GPU::Data = command;
    psyqo::Hardware::GPU::Data = ((uint32_t)y << 16) | (uint32_t)x;
    psyqo::Hardware::GPU::Data = ((uint32_t)h << 16) | (uint32_t)w;
}

/* GPUSTAT bit 27 = ready to send/receive VRAM data (psx-spx: "wait for bit27 before reading"). */
void waitVramReady() {
    while ((psyqo::Hardware::GPU::Ctrl & 0x08000000u) == 0) {
    }
}

void readRow(uint16_t *dst, int x, int y, int w) {
    startTransfer(0xC0000000u, x, y, w, 1);
    waitVramReady();
    for (int i = 0; i < w / 2; i++) {
        uint32_t v = psyqo::Hardware::GPU::Data;
        *dst++ = (uint16_t)(v & 0xffff);
        *dst++ = (uint16_t)(v >> 16);
    }
}

void writeRow(const uint16_t *src, int x, int y, int w) {
    startTransfer(0xA0000000u, x, y, w, 1);
    for (int i = 0; i < w / 2; i++) {
        psyqo::Hardware::GPU::Data = (uint32_t)src[0] | ((uint32_t)src[1] << 16);
        src += 2;
    }
}

}  // namespace

void vramRead(uint16_t *dst, int x, int y, int w, int h) {
    for (int row = 0; row < h; row++) readRow(dst + row * w, x, y + row, w);
}

void vramWrite(const uint16_t *src, int x, int y, int w, int h) {
    for (int row = 0; row < h; row++) writeRow(src + row * w, x, y + row, w);
}

bool vramPoll(psyqo::GPU &gpu) {
    vramCalls = vramCalls + 1;
#if SR_TEST
    if (vramRequest == vramDone) return true;
    int x = vramRect[0], y = vramRect[1];
    int w = vramRect[2], h = vramRect[3];
    if (w <= 0 || h <= 0 || w > kVramDumpW || h > kVramDumpH || x < 0 || y < 0 || x + w > 1024 || y + h > (512)) {
        vramDone = vramRequest;
        return true;
    }
    /* psyqo's main loop calls frame() and then flip(), so the chain built last frame may still be in flight and
     * its status only settles on the next flip: draw nothing this frame, the next one finds the GPU idle. */
    if (!gpu.isChainIdle()) return false;
    gpu.waitReady();
    vramRead(vramBuf, x, y, w, h);
    uint32_t sum = 0;
    for (int i = 0; i < w * h; i++) sum += vramBuf[i];
    vramSum = sum;
    vramDone = vramRequest;
    return true;
#else
    (void)gpu;
    return true;
#endif
}

}  // namespace sr
