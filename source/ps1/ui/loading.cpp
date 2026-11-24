/* P12b WP3: the loading icon (ui/loading.hh). */
#include "ui/loading.hh"

#include <psyqo/hardware/gpu.hh>
#include <psyqo/kernel.hh>

#include "gen/srloadicon.h"
#include "srbuild.h"

#if SR_TEST
/* test kinds: calls, black, frozen, shown (ps1_trace.sh reads it) */
volatile uint32_t g_srLoadIcon[4];
#endif

namespace sr {

namespace {

/* where it goes: the bottom-right corner, 8 pixels in (drawing coordinates, the drawn buffer's own) */
constexpr unsigned kW = SR_LOADICON_W, kH = SR_LOADICON_H, kX = 320 - 8 - kW, kY = 240 - 8 - kH;
/* the spot: texels at (0, 0) of the drawn buffer (12 halfwords a row), the CLUT at (16, 0); 32 x 36 restored */
constexpr unsigned kRowHw = kW / 4, kClutX = 16, kSpotW = 32;

enum Bg { kBgNone, kBgBlack, kBgPicture };
Bg s_bg = kBgNone;     /* what lies under the icon's rectangle on both buffers */
bool s_drawn = false;  /* the last frame drew the icon */
uint32_t s_frame = ~0u;

/* the chain is built in order, each node 14 words or fewer (PCSX-Redux draws longer fragments out of order) */
struct Chain {
    uint32_t *p, *first = nullptr, *last = nullptr;
    uint32_t *node(unsigned n) {
        if (last) last[0] = (last[0] & 0xff000000u) | ((uint32_t)p & 0xffffffu);
        else first = p;
        last = p;
        p[0] = n << 24;
        uint32_t *q = p + 1;
        p += n + 1;
        return q;
    }
};

/* GP0(C0h) from the displayed buffer into the stash, with interrupts off (nothing may start a DMA meanwhile);
 * false when a transfer is still running: the next frame tries again */
bool readClean(unsigned shownY, uint32_t *stash) {
    volatile uint32_t &chcr2 = *reinterpret_cast<volatile uint32_t *>(0xbf8010a8u);
    psyqo::Kernel::fastEnterCriticalSection();
    const bool idle = (chcr2 & 0x01000000u) == 0 && (psyqo::Hardware::GPU::Ctrl & 0x14000000u) == 0x14000000u;
    if (idle) {
        for (unsigned r = 0; r < kH; r++) {
            psyqo::Hardware::GPU::Data = 0xc0000000u;
            psyqo::Hardware::GPU::Data = (shownY + kY + r) << 16 | kX;
            psyqo::Hardware::GPU::Data = 1u << 16 | kW;
            while ((psyqo::Hardware::GPU::Ctrl & 0x08000000u) == 0) {
            }
            for (unsigned i = 0; i < kW / 2; i++) *stash++ = psyqo::Hardware::GPU::Data;
        }
    }
    psyqo::Kernel::fastLeaveCriticalSection();
    return idle;
}

}  // namespace

unsigned loadIconFrame(psyqo::Fragments::ChainEntry &bucket, const psyqo::Fragments::ChainEntry &end, uint32_t *prims,
                       unsigned room, unsigned parity, uint32_t t, LoadFrame kind, uint32_t frame, uint32_t *stash) {
#if SR_TEST
    g_srLoadIcon[0] = g_srLoadIcon[0] + 1;
    if (t >= kLoadIconShowAt) g_srLoadIcon[kind == kLoadBlack ? 1 : kind == kLoadFrozen ? 2 : 3] += 0x10000u;
#endif
    if (frame != s_frame + 1) s_bg = kBgNone, s_drawn = false; /* a race frame came between */
    s_frame = frame;
    if (kind == kLoadMenu) { /* the menu redraws everything */
        s_bg = kBgNone, s_drawn = false;
        return 0;
    }
    /* psyqo: parity 0 draws at y 256 and shows y 0 (render/front.cpp drawFrozen) */
    const unsigned drawnY = parity ? 0u : 256u, shownY = parity ? 256u : 0u;
    if (kind == kLoadBlack) s_bg = kBgBlack; /* the clear: black under the icon on both buffers once shown */
    else if (s_bg == kBgNone && !s_drawn && t >= kLoadIconShowAt / 2 && readClean(shownY, stash)) s_bg = kBgPicture;
    const bool show = t >= kLoadIconShowAt && (kind == kLoadBlack || s_bg != kBgNone);
    if (room < kLoadIconWords || (!show && !(kind == kLoadFrozen && s_bg != kBgNone))) {
        s_drawn = false;
        return 0;
    }
    Chain c{prims};
    uint32_t *q = c.node(1);
    q[0] = 0xe6000000u; /* mask bits off: the copies and uploads write every pixel */
    if (kind == kLoadFrozen && s_bg == kBgPicture) { /* the frozen copy brought the last icon: the clean picture */
        const uint32_t *s = stash;
        for (unsigned r = 0; r < kH; r++)
            for (unsigned k = 0; k < 3; k++) {
                q = c.node(11);
                q[0] = 0xa0000000u, q[1] = (drawnY + kY + r) << 16 | (kX + 16 * k), q[2] = 1u << 16 | 16u;
                for (unsigned i = 0; i < 8; i++) q[3 + i] = *s++;
            }
    } else if (kind == kLoadFrozen) { /* black under it (the icon was last drawn on a black frame) */
        q = c.node(3);
        q[0] = 0x60000000u, q[1] = kY << 16 | kX, q[2] = kH << 16 | kW;
    }
    if (show) {
        const uint32_t k = (t - kLoadIconShowAt) * 1000u * SR_LOADICON_FRAMES / (60u * SR_LOADICON_TURN_MS) %
                           SR_LOADICON_FRAMES;
        const uint16_t *tex = kSrLoadIconTex + k * SR_LOADICON_FRAME_HW;
        for (unsigned r = 0; r < kH; r++, tex += kRowHw) {
            q = c.node(3 + kRowHw / 2);
            q[0] = 0xa0000000u, q[1] = (drawnY + r) << 16, q[2] = 1u << 16 | kRowHw;
            for (unsigned i = 0; i < kRowHw / 2; i++) q[3 + i] = tex[2 * i] | (uint32_t)tex[2 * i + 1] << 16;
        }
        q = c.node(11);
        q[0] = 0xa0000000u, q[1] = drawnY << 16 | kClutX, q[2] = 1u << 16 | 16u;
        for (unsigned i = 0; i < 8; i++) q[3 + i] = kSrLoadIconClut[2 * i] | (uint32_t)kSrLoadIconClut[2 * i + 1] << 16;
        q = c.node(1);
        q[0] = 0x01000000u; /* the texture cache: the spot changed */
        q = c.node(5);
        q[0] = 0xe1000400u | (drawnY ? 0x10u : 0u); /* page (0, drawnY), 4-bit, drawing to the display area */
        q[1] = 0x65808080u;                        /* textured rectangle, raw texture, opaque; texel 0 = clear */
        q[2] = kY << 16 | kX;
        q[3] = (uint32_t)((drawnY << 6) | (kClutX / 16)) << 16; /* CLUT id, (u, v) = (0, 0) */
        q[4] = kH << 16 | kW;
        /* the spot back: black, or the displayed buffer's (restored the same way the frame before) */
        if (kind == kLoadBlack) {
            q = c.node(3);
            q[0] = 0x60000000u, q[1] = 0, q[2] = kH << 16 | kSpotW;
        } else {
            q = c.node(4);
            q[0] = 0x80000000u, q[1] = shownY << 16, q[2] = drawnY << 16, q[3] = kH << 16 | kSpotW;
        }
    }
    s_drawn = show;
#if SR_TEST
    if (show) g_srLoadIcon[kind == kLoadBlack ? 1 : 2] = g_srLoadIcon[kind == kLoadBlack ? 1 : 2] + 1;
#endif
    /* at the tail of the nearest bucket, after the frame's own picture (psyqo relinks the table's last entry, m_table[0],
     * to whatever is chained next, so nothing can hang from it) */
    const uint32_t endAt = (uint32_t)&end & 0xffffffu;
    uintptr_t *n = &bucket.head;
    for (unsigned guard = 0; (*n & 0xffffffu) != endAt; guard++) {
        if (guard > 4096) return 0; /* never: the bucket's list always ends at m_table[0] */
        n = reinterpret_cast<uintptr_t *>(0x80000000u | (*n & 0xffffffu));
    }
    c.last[0] = (c.last[0] & 0xff000000u) | endAt;
    *n = (*n & 0xff000000u) | ((uint32_t)c.first & 0xffffffu);
    return (unsigned)(c.p - prims);
}

}  // namespace sr
