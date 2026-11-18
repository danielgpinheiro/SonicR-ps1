/*
 * VRAM → CPU readback, driven from a headless run .
 *
 * The emulator's own screenshot follows the display-area registers, so it cannot answer "did the renderer
 * put these pixels in the framebuffer" when the display setup itself is what is being tested. GP0(C0h) is
 * the hardware's own answer: the GPU hands back any VRAM rectangle, on a real console too.
 *
 * The harness writes a rectangle and a request id into guest RAM (it can write main RAM through
 * PCSX.getMemPtr), the frame loop performs the transfer and mirrors the id into sr::vramDone, and the
 * harness then reads sr::vramBuf (320 x 256 halfwords, RGB555 as the GPU stores it).
 *
 * The buffer is a test aid, so it is only allocated in a TEST=1 build; without it the request word
 * is never set and the release-like image carries no cost beyond the four words.
 */
#pragma once

#include <stdint.h>

#include <psyqo/gpu.hh>

#include "srbuild.h"

namespace sr {

/* One framebuffer and the rows under it at a time: 320 x 256 halfwords = 160 KiB, in the TEST build only. */
constexpr int kVramDumpW = 320;
constexpr int kVramDumpH = 256;

/* Requests: 0 = idle. The harness sets sr::vramRect (x, y, w, h; w <= 320, h <= 256) then increments
 * sr::vramRequest; the frame loop fills sr::vramBuf and copies the id into sr::vramDone. */
extern volatile uint32_t vramRequest;
extern volatile uint32_t vramDone;
extern volatile uint16_t vramRect[4];
extern volatile uint32_t vramSum; /* sum of every halfword read: a cheap "did anything change" number */
extern volatile uint32_t vramCalls; /* how many times the frame loop reached the poll */

#if SR_TEST && !SR_GAME /* gametest: no dump buffer (160 KiB; P07) */
extern uint16_t vramBuf[kVramDumpW * kVramDumpH];
#else
extern uint16_t *const vramBuf; /* null: the build has no dump buffer */
#endif

/* A raw transfer: w halfwords per row, h rows, rows advance y; w must be even (two pixels per 32-bit word). */
void vramRead(uint16_t *dst, int x, int y, int w, int h);
void vramWrite(const uint16_t *src, int x, int y, int w, int h);

/*
 * Services a pending request. Returns false when this frame must draw nothing: the GPU reads only work when no
 * DMA chain is in flight, and psyqo's chain status is only settled by the next flip, so the frame that follows a
 * request builds an empty chain and the read happens on the frame after that. Returning true means "carry on and
 * draw normally". Call once per frame, before anything is chained.
 */
bool vramPoll(psyqo::GPU &gpu);

}  // namespace sr
