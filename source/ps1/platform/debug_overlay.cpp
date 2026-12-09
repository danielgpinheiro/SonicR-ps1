// P12e (plan D46, docs/ps1/debug-overlay.md): the Mania port's debug overlay (RSDKv5-ps1 ps1/debug_overlay.cpp,
// its AGENTS.md "Build / run / debug"), the same box, lines, colours, toggle and log, on Sonic R's counters.
// `make -C source/ps1 GAME=1 DEBUG_OVERLAY=1` (gamedbg; with TEST=1: gametestdbg). `make dist` refuses it; the
// release, game and gametest kinds have none of it. The top-right corner shows:
//   FPS 30/30        frames shown in the last second (one per frame(), i.e. psyqo flips) / the game's rate: the
//                    refresh rate / 2 (the game steps at 30 Hz, a frame is two vertical blanks)
//   RAM 1934/2048K   main RAM in use / the console's: what is not free. Free = psyqo's heap less its blocks in use
//                    (counted by platform/heapcount.h's --wrap wrappers) + the course arena's unused part. So used =
//                    the kernel's 64 KiB, the EXE (text, data, bss: the .bss stack and the game's pools included), the
//                    heap's blocks, the arena's used part (the course pack, or the front end's lists, scratch, scene
//                    pack and FRONT.OVL's code) and the 4 KiB of boot frames above the arena (front.ld)
//   VRAM 812/1024K   the VRAM that holds what the scene uses, in 32-halfword x 1-row cells: psyqo's two 320x240
//                    framebuffers, the system slot (960, 0) 64x256 (the font, the HUD atlas), the racers' shared
//                    pages while they are valid, and every upload since the scene began (a course load, or the front
//                    end taking the arena back), marked where sr_consoleVramUpload is asked for it
//   SPU 459/508K     SFX.BNK (resident from boot) + the replay clip loaded at SR_SND_CLIP_ADDR / the sample area (SPU
//                    RAM's 512 KiB less 0x0000-0x0FFF and the 32-byte silent block at 0x7FFE0: audio/spu.hh, as
//                    Mania's); reverb is off, read back each second as Mania does (SPUCNT bit 7): were it on, its work
//                    area past the silent block would count as used
//   CD S0 E0 G7      WP-HW1 (plan D69, platform/cdstat.h): S = sectors the drive skipped (a data ready served late,
//                    each healed by a re-seek), E = CD trouble (failed or aborted runs, packs read again, CD audio
//                    waits over 3 s), G = the largest gap between two data readies of a run, ms (7 = one sector at
//                    double speed); yellow once S or E is not 0
// L2 + R2 together hides / shows it (both outside the game's ten buttons, docs/ps1/controls.md: the game never sees
// them); shown at boot. GDB: g_srDbgVisible, g_srDbgLog.
//
// No VRAM: the text is opaque monochrome rectangles (GP0 60h) only, chained after the frame's ordering table (over the
// race, the HUD, the menus and the load screens). No texture, CLUT or texpage, no E1-E6 word, no semi-transparency:
// the GPU state the game relies on is never touched. The glyphs come from tools/ps1/overlay_font.py's table
// (debug_overlay_font.inc, .rodata, checked at compile time). The primitives live in two lists (.bss, one per buffer
// parity: the GPU may still read the other one), rebuilt once a second in 12-word fragments (<= 14: PCSX-Redux's
// order quirk) and chained as they are through psyqo's public chain(first, last). The values are recomputed once a
// second too (one window = refresh-rate vertical blanks).
//
// Once a second, also while hidden, a [PERF] line goes to the TTY (BIOS write: PCSX-Redux's log, DuckStation's TTY
// channel, ds_boot.sh's log) with the same values and their parts.

#include "platform/debug_overlay.h"

#include <psyqo/gpu.hh>

#include "common/syscalls/syscalls.h" // syscall_write

#include "audio/spu.hh" // PS1_SPU_SAMPLE_START / END
#include "fiber.hh"     // g_srFiber
#include "memplan.h"    // SR_ARENA_COURSE_BYTES
#include "platform/cdstat.h"
#include "platform/perf.hh"

extern volatile uint32_t g_srPad; // main.cpp: pad 1, bit n = AdvancedPad::Button n pressed, bit 31 connected
extern "C" {
extern volatile uint32_t g_srHeapUsed; // platform/heapcount.h: bytes in psyqo's blocks, headers included
// nugget/ps-exe.ld: text, then rodata + data, then bss; the heap from bss's end (front.ld) to __stack_start, which
// front_end.ld puts at the course arena's base
extern char __ftext_start, __text_end, __fdata_start, __data_end, __bss_start, __bss_end, __heap_start, __stack_start;
}

extern "C" {
volatile uint32_t g_srDbgVisible = 1; // drawn (L2 + R2 toggles; GDB may poke it)
volatile uint32_t g_srDbgLog     = 1; // the [PERF] line once a second
// the last window's values (GDB reads them on emulators without a TTY log)
volatile uint32_t g_srDbgSeconds = 0, g_srDbgFps = 0, g_srDbgTarget = 0, g_srDbgLogic = 0;
// main RAM (bytes): in use now, the most seen at a frame's end, and its parts at the last window
volatile uint32_t g_srDbgRamUsed = 0, g_srDbgRamPeak = 0, g_srDbgHeapPeak = 0;
volatile uint32_t g_srDbgArena = 0, g_srDbgCourse = 0, g_srDbgFront = 0, g_srDbgOvl = 0;
// VRAM (bytes) at the last window: in all, and its parts (shared and scene: past the resident set)
volatile uint32_t g_srDbgVram = 0, g_srDbgVramShared = 0, g_srDbgVramScene = 0;
volatile uint32_t g_srDbgSpu = 0, g_srDbgReverb = 0; // SPU RAM bytes in use; the reverb work area (0: off)
volatile uint32_t g_srDbgPrims    = 0; // rectangles in the list (the box included)
volatile uint32_t g_srDbgBadPrims = 0; // list words that are not a GP0 60h rectangle (must stay 0)
// lines the overlay took: the last frame, the worst; the last frame that measured, the last that rebuilt a list, the
// worst that formatted or wrote the log line (the second's work is spread over consecutive frames, a part each)
volatile uint32_t g_srDbgHbl = 0, g_srDbgHblMax = 0, g_srDbgHblMeasure = 0, g_srDbgHblRebuild = 0, g_srDbgHblLog = 0;
}

namespace {

#include "platform/debug_overlay_font.inc"

// --- the font's compile-time check: each glyph's rectangles, drawn in order, give its bitmap; all inside the 5x7 cell
constexpr bool fontMatches()
{
    for (int g = 0; g < kDbgGlyphCount; ++g) {
        uint8_t px[7] = {};
        for (int r = kDbgGlyphStart[g]; r < kDbgGlyphStart[g + 1]; ++r) {
            uint16_t v = kDbgGlyphRects[r];
            int x = v & 7, y = v >> 3 & 7, w = (v >> 6 & 7) + 1, h = (v >> 9 & 7) + 1;
            if (x + w > 5 || y + h > 7) return false;
            for (int yy = y; yy < y + h; ++yy)
                for (int xx = x; xx < x + w; ++xx) px[yy] = v >> 12 & 1 ? px[yy] & ~(0x10 >> xx) : px[yy] | 0x10 >> xx;
        }
        for (int r = 0; r < 7; ++r)
            if (px[r] != kDbgGlyphBits[g][r]) return false;
    }
    return true;
}
static_assert(fontMatches(), "debug_overlay_font.inc does not draw its bitmaps: rerun tools/ps1/overlay_font.py");

constexpr int glyphOf(char c)
{
    for (int g = 0; g < kDbgGlyphCount; ++g)
        if (kDbgGlyphChars[g] == c) return g;
    return kDbgGlyphCount - 1; // ' '
}
struct GlyphIndex {
    uint8_t of[96]; // ' ' .. 0x7F
};
constexpr GlyphIndex makeGlyphIndex()
{
    GlyphIndex t{};
    for (int c = 0; c < 96; ++c) t.of[c] = (uint8_t)glyphOf((char)(32 + c));
    return t;
}
constexpr GlyphIndex kGlyphIndex = makeGlyphIndex();
// each glyph rectangle as the rebuild uses it, one word: x | y << 16 (its place in the cell, added to the cell's GPU
// position word) | w << 3 | h << 19 (the size word after >> 3) | hole << 31
struct GlyphWords {
    uint32_t of[sizeof(kDbgGlyphRects) / sizeof(kDbgGlyphRects[0])];
};
constexpr GlyphWords makeGlyphWords()
{
    GlyphWords t{};
    for (unsigned r = 0; r < sizeof(t.of) / sizeof(t.of[0]); ++r) {
        uint32_t v = kDbgGlyphRects[r];
        t.of[r] = (v & 7) | (v >> 3 & 7) << 16 | ((v >> 6 & 7) + 1) << 3 | ((v >> 9 & 7) + 1) << 19 | (uint32_t)(v >> 12 & 1) << 31;
    }
    return t;
}
constexpr GlyphWords kGlyphWords = makeGlyphWords();
constexpr int rectsOf(char c) { return kDbgGlyphStart[glyphOf(c) + 1] - kDbgGlyphStart[glyphOf(c)]; }
constexpr int rectsOf(const char *s)
{
    int n = 0;
    while (*s) n += rectsOf(*s++);
    return n;
}
constexpr int digitsOf(uint32_t v)
{
    int d = 1;
    while (v >= 10) v /= 10, ++d;
    return d;
}
constexpr int rectsOfNum(uint32_t v)
{
    int n = 0;
    do n += rectsOf((char)('0' + v % 10));
    while (v /= 10);
    return n;
}
constexpr int maxDigitRects()
{
    int m = 0;
    for (char c = '0'; c <= '9'; ++c) m = rectsOf(c) > m ? rectsOf(c) : m;
    return m;
}

// --- layout: Mania's. 5x7 glyphs in 6 x 8 cells, a 2-pixel margin inside the box, the box's top-right corner at
// (304, 16): inside the TV's overscan. In a race it covers the lower part of the time and lap panel (top right).
constexpr int CELL = 6, PITCH = 8, MARGIN = 2, RIGHT = 304, TOP = 16;
constexpr uint32_t BOX_BGR = 0x000000, TEXT_BGR = 0xF0F0F0, SLOW_BGR = 0x00F0F0; // GP0 colours (BGR): black, white, yellow
constexpr int FPS_W       = 2;    // shown frames a second: up to 99
constexpr uint32_t RAM_KB = 2048; // the stock console
constexpr int RAM_W       = digitsOf(RAM_KB); // the used field as wide as the total
constexpr uint32_t VRAM_KB = 1024;            // 1024 x 512 halfwords
constexpr int VRAM_W       = digitsOf(VRAM_KB);
constexpr uint32_t SPU_AVAIL = PS1_SPU_SAMPLE_END - PS1_SPU_SAMPLE_START, SPU_RESERVED = 512 * 1024 - SPU_AVAIL; // 4,128 B
constexpr uint32_t SPU_KB    = (SPU_AVAIL + 512) / 1024;                                                     // 508
constexpr int SPU_W          = digitsOf(SPU_KB);
// the lines' fixed text and their number fields (each field right-aligned in its width)
constexpr int LINES             = 5;
constexpr int LINE_CHARS[LINES] = {4 + FPS_W + 1 + 2,                     // "FPS ff/tt"
                                   4 + RAM_W + 1 + digitsOf(RAM_KB) + 1,  // "RAM uuuu/2048K"
                                   5 + VRAM_W + 1 + digitsOf(VRAM_KB) + 1, // "VRAM uuuu/1024K"
                                   4 + SPU_W + 1 + digitsOf(SPU_KB) + 1,  // "SPU uuu/508K"
                                   3 + 1 + 3 + 1 + 1 + 2 + 1 + 1 + 2};     // "CD Sss E99 G99"
constexpr int maxChars()
{
    int m = 0;
    for (int l = 0; l < LINES; ++l) m = LINE_CHARS[l] > m ? LINE_CHARS[l] : m;
    return m;
}
constexpr int BOX_W = maxChars() * CELL - 1 + 2 * MARGIN, BOX_H = LINES * PITCH - 1 + 2 * MARGIN;
constexpr int BOX_X = RIGHT - BOX_W, BOX_Y = TOP;

// the worst case: every variable digit its costliest glyph, every fixed part as drawn (the targets 30 / 25 alike)
constexpr int MAX_RECTS = 1 + rectsOf("FPS /") + FPS_W * maxDigitRects() +
                          (rectsOf("30") > rectsOf("25") ? rectsOf("30") : rectsOf("25")) + rectsOf("RAM /K") +
                          RAM_W * maxDigitRects() + rectsOfNum(RAM_KB) + rectsOf("VRAM /K") + VRAM_W * maxDigitRects() +
                          rectsOfNum(VRAM_KB) + rectsOf("SPU /K") + SPU_W * maxDigitRects() + rectsOfNum(SPU_KB) +
                          rectsOf("CD S E G") + 7 * maxDigitRects();
constexpr int PER_FRAG = 4; // 12 words: fragments stay <= 14 (PCSX-Redux's order quirk; psyqo's chain threshold)
constexpr int FRAGS    = (MAX_RECTS + PER_FRAG - 1) / PER_FRAG;

// One fragment as psyqo's chain(first, last) takes it: its header word, then up to four rectangles. The headers
// between fragments are written here (words << 24 | the next header's address); the last one psyqo writes when the
// next chain call links what follows.
struct Frag {
    uintptr_t head; // (psyqo chains uintptr_t words)
    uint32_t w[3 * PER_FRAG];
    uint32_t words; // the words after head the GPU reads (read by psyqo for the last fragment only)
    size_t getActualFragmentSize() const { return words; }
};
Frag s_list[2][FRAGS]; // one list per buffer parity
} // namespace
extern "C" const uint16_t g_srDbgBox[4] = {BOX_X, BOX_Y, BOX_W, BOX_H}; // (the box's pixels, for picture checks)
namespace {
int s_lastFrag[2] = {-1, -1}; // the list's last fragment (-1: not built yet)
bool s_dirty[2]   = {true, true};
char s_text[LINES][maxChars() + 1];
bool s_started   = false;
bool s_comboHeld = false;
// the [PERF] line: formatted on one frame, written over the next ones in chunks (the TTY write is the slow part)
constexpr int LOG_CHUNK = 96;
char s_log[384];
int s_logLen = 0, s_logPos = 0;
int s_logStep = 0; // 0: nothing to do, 1 / 2: to format (its two halves, a frame each), 3: writing
uint32_t s_lastVbl = 0;
uint32_t s_winVbl = 0xFFFFFFFF, s_winFrames = 0, s_winSteps = 0, s_winLoads = 0;

// --- VRAM occupancy: 32-halfword x 1-row cells, one word a row (bit c = x 32c .. 32c + 31). The resident set is fixed;
// the shared pages' map lasts while they are valid; the scene's map starts again with each scene.
constexpr int VRAM_ROWS = 512, CELL_HW = 32, CELL_BYTES = CELL_HW * 2;
uint32_t s_vramShared[VRAM_ROWS], s_vramScene[VRAM_ROWS];
int s_vramSharedOn = 0;
// psyqo's buffers: 320 x 240 at (0, 0) and (0, 256), cells 0-9; the system slot (960, 0) 64 x 256, cells 30-31
constexpr uint32_t residentRow(int y)
{
    return ((y < 240 || (y >= 256 && y < 496)) ? 0x3FFu : 0u) | (y < 256 ? 0xC0000000u : 0u);
}
constexpr uint32_t VRAM_FB = 2 * 320 * 240 * 2, VRAM_SYS = 64 * 256 * 2;
constexpr uint32_t residentBytes()
{
    uint32_t n = 0;
    for (int y = 0; y < VRAM_ROWS; ++y) n += (uint32_t)__builtin_popcount(residentRow(y));
    return n * CELL_BYTES;
}
static_assert(residentBytes() == VRAM_FB + VRAM_SYS, "the resident cells are the two buffers and the system slot");

// v right-aligned in `width` cells (blank cells before it); clamped to what fits
char *putNum(char *p, uint32_t v, int width)
{
    uint32_t lim = 1;
    for (int i = 0; i < width; ++i) lim *= 10;
    if (v >= lim) v = lim - 1;
    char d[10];
    int n = 0;
    do d[n++] = (char)('0' + v % 10);
    while ((v /= 10) && n < 10);
    for (int i = n; i < width; ++i) *p++ = ' ';
    while (n) *p++ = d[--n];
    return p;
}
constexpr uint32_t kb(uint32_t bytes) { return (bytes + 512) / 1024; }
constexpr uint32_t pct(uint32_t part, uint32_t whole) { return whole ? part / 64 * 100 / (whole / 64) : 0; } // rounded down

// Main RAM in use (see the top): all of it less psyqo's free heap and the course arena's free part. With `parts`,
// the arena's parts for the window's values too.
uint32_t ramUsed(bool parts)
{
    // the heap as alloc.c lays it out at its first malloc: from __heap_start aligned to 8, up to __stack_start less
    // one 8-byte block header (no __stack_reserve: the stack is in .bss)
    const uint32_t start    = ((uint32_t)(uintptr_t)&__heap_start + 7) & ~7u, live = g_srHeapUsed;
    const uint32_t heapSpan = ((uint32_t)(uintptr_t)&__stack_start - start - 8 + 7) & ~7u;
    const uint32_t heapFree = heapSpan > live ? heapSpan - live : 0;
    const uint32_t course = sr_dbgCourseBytes(), front = sr_dbgFrontBytes(), ovl = sr_dbgOverlayBytes();
    uint32_t arena = course + front + ovl;
    if (arena > SR_ARENA_COURSE_BYTES) arena = SR_ARENA_COURSE_BYTES;
    if (parts) g_srDbgArena = arena, g_srDbgCourse = course, g_srDbgFront = front, g_srDbgOvl = ovl;
    return RAM_KB * 1024 - heapFree - (SR_ARENA_COURSE_BYTES - arena);
}

// bits set in a word (SWAR: libgcc's __popcountsi2 is a call a word; the first count took 29 lines of the second's
// measuring frame with it)
inline uint32_t bits(uint32_t v)
{
    v = v - (v >> 1 & 0x55555555u);
    v = (v & 0x33333333u) + (v >> 2 & 0x33333333u);
    v = (v + (v >> 4)) & 0x0F0F0F0Fu;
    return (v * 0x01010101u) >> 24;
}
bool s_vramDirty = true; // a mark or a reset since the last count: count again (the maps change only at loads)
uint32_t vramUsed()
{
    if (s_vramDirty) {
        s_vramDirty     = false;
        uint32_t shared = 0, scene = 0;
        for (int y = 0; y < VRAM_ROWS; ++y) {
            const uint32_t res = residentRow(y), sh = s_vramShared[y] & ~res;
            shared += bits(sh);
            scene += bits(s_vramScene[y] & ~res & ~sh);
        }
        g_srDbgVramShared = shared * CELL_BYTES;
        g_srDbgVramScene  = scene * CELL_BYTES;
    }
    return VRAM_FB + VRAM_SYS + g_srDbgVramShared + g_srDbgVramScene; // the three sets do not overlap
}

// SPU RAM in use: the bank and the clip, plus the reverb work area beyond the silent block if reverb is on (SPUCNT
// 1F801DAAh bit 7, mBASE 1F801DA2h in 8-byte units; 16-bit reads through KSEG1)
uint32_t spuUsed()
{
    uint16_t cnt = *(volatile uint16_t *)0xBF801DAA, base = *(volatile uint16_t *)0xBF801DA2;
    uint32_t work  = cnt & 0x80 ? 0x80000 - (uint32_t)base * 8 : 0;
    g_srDbgReverb = work;
    return sr_dbgSpuBytes() + (work > 512 * 1024 - PS1_SPU_SAMPLE_END ? work - (512 * 1024 - PS1_SPU_SAMPLE_END) : 0);
}

// WP-HW1: the CD runs that went wrong in any way but a healed skip
uint32_t cdTrouble()
{
    return g_srCdStat[SRCD_FAILS] + g_srCdStat[SRCD_ABORTS] + g_srCdStat[SRCD_PACKRETRY] + g_srCdStat[SRCD_AUDIOWAIT];
}

char *putStr(char *p, const char *s)
{
    while (*s) *p++ = *s++;
    return p;
}

void format()
{
    char *p = s_text[0];
    p       = putStr(p, "FPS ");
    p       = putNum(p, g_srDbgFps, FPS_W);
    *p++    = '/';
    p       = putNum(p, g_srDbgTarget, digitsOf(g_srDbgTarget));
    *p      = 0;
    p       = putStr(s_text[1], "RAM ");
    p       = putNum(p, kb(g_srDbgRamUsed), RAM_W);
    *p++    = '/';
    p       = putNum(p, RAM_KB, digitsOf(RAM_KB));
    p       = putStr(p, "K");
    *p      = 0;
    p       = putStr(s_text[2], "VRAM ");
    p       = putNum(p, kb(g_srDbgVram), VRAM_W);
    *p++    = '/';
    p       = putNum(p, VRAM_KB, digitsOf(VRAM_KB));
    p       = putStr(p, "K");
    *p      = 0;
    p       = putStr(s_text[3], "SPU ");
    p       = putNum(p, kb(g_srDbgSpu), SPU_W);
    *p++    = '/';
    p       = putNum(p, SPU_KB, digitsOf(SPU_KB));
    p       = putStr(p, "K");
    *p      = 0;
    p       = putStr(s_text[4], "CD S");
    p       = putNum(p, g_srCdStat[SRCD_SKIPS], 3);
    p       = putStr(p, " E");
    p       = putNum(p, cdTrouble(), 2);
    p       = putStr(p, " G");
    p       = putNum(p, (g_srCdStat[SRCD_GAPMAX] * 636 + 5000) / 10000, 2);
    *p      = 0;
}

// One parity's list from s_text: the box, then each glyph's rectangles, four to a fragment (each header linking to
// the next). The FPS line in yellow while the rate is under the target.
__attribute__((optimize("O2"))) void rebuild(unsigned parity)
{
    Frag *f = s_list[parity];
    int k = PER_FRAG, fi = -1, n = 0;
    auto put = [&](uint32_t cmd, uint32_t xy, uint32_t wh) {
        if (k == PER_FRAG) {
            if (fi >= 0) f[fi].head = (uint32_t)(3 * PER_FRAG) << 24 | ((uintptr_t)&f[fi + 1].head & 0xFFFFFF);
            ++fi, k = 0;
        }
        uint32_t *w = &f[fi].w[3 * k];
        w[0] = cmd, w[1] = xy, w[2] = wh;
        ++k, ++n;
    };
    const uint32_t box = 0x60000000 | BOX_BGR;
    put(box, (uint32_t)BOX_Y << 16 | BOX_X, (uint32_t)BOX_H << 16 | BOX_W);
    for (int l = 0; l < LINES; ++l) {
        const bool warn     = (l == 0 && g_srDbgFps < g_srDbgTarget) || (l == 4 && (g_srCdStat[SRCD_SKIPS] || cdTrouble()));
        const uint32_t text = 0x60000000 | (warn ? SLOW_BGR : TEXT_BGR);
        uint32_t xy         = (uint32_t)(BOX_Y + MARGIN + l * PITCH) << 16 | (BOX_X + MARGIN);
        for (const char *c = s_text[l]; *c; ++c, xy += CELL) {
            unsigned i = (unsigned)(uint8_t)*c - 32;
            int g      = i < 96 ? kGlyphIndex.of[i] : kDbgGlyphCount - 1;
            for (int r = kDbgGlyphStart[g]; r < kDbgGlyphStart[g + 1]; ++r) {
                uint32_t v = kGlyphWords.of[r];
                put(v >> 31 ? box : text, xy + (v & 0x70007), v >> 3 & 0x70007);
            }
        }
    }
    for (int j = 0; j < fi; ++j) f[j].words = 3 * PER_FRAG;
    f[fi].words        = (uint32_t)(3 * k);
    s_lastFrag[parity] = fi;
    g_srDbgPrims       = (uint32_t)n;
    // the list holds GP0 60h rectangles and nothing else (no texture, CLUT, texpage or drawing-mode command)
    uint32_t bad = 0;
    for (int j = 0; j <= fi; ++j)
        for (uint32_t r = 0; r < f[j].words / 3; ++r) bad += (f[j].w[3 * r] >> 24) != 0x60;
    g_srDbgBadPrims = bad;
}

// L2 + R2 pressed together (the pair's rising edge) toggles the overlay (pad bits: psyqo AdvancedPad L2 = 8, R2 = 9)
void pollToggle()
{
    const uint32_t pad = g_srPad;
    const bool both    = (pad & 0x80000000u) && (pad & 0x300u) == 0x300u;
    if (both && !s_comboHeld) g_srDbgVisible = !g_srDbgVisible;
    s_comboHeld = both;
}

// The window's values (vblanks >= the refresh rate): frames and logic ticks a second, rounded
void measure(uint32_t vblanks, uint32_t rate)
{
    g_srDbgFps      = (s_winFrames * rate + vblanks / 2) / vblanks;
    g_srDbgLogic    = ((g_srFiber[1] - s_winSteps) * rate + vblanks / 2) / vblanks;
    g_srDbgTarget   = rate / 2;
    g_srDbgRamUsed  = ramUsed(true);
    g_srDbgVram     = vramUsed();
    g_srDbgSpu      = spuUsed();
}

// The [PERF] line: integers only, no printf. A format string's %u takes the next value, %k the next value in bytes
// as KiB (rounded); the rest is copied.
char *logPut(char *p, const char *f, const uint32_t *v)
{
    char *end = s_log + sizeof(s_log) - 1;
    while (*f && p < end) {
        if (f[0] != '%' || (f[1] != 'u' && f[1] != 'k')) {
            *p++ = *f++;
            continue;
        }
        uint32_t x = f[1] == 'k' ? kb(*v++) : *v++;
        char d[10];
        int n = 0;
        do d[n++] = (char)('0' + x % 10);
        while ((x /= 10) && n < 10);
        while (n && p < end) *p++ = d[--n];
        f += 2;
    }
    return p;
}

// The line in two halves, a frame each: its start (frames, main RAM), then the rest (VRAM, SPU, the overlay's own).
// (KiB unless B; text / data / bss: the EXE's, data = rodata + data; stackfree: the .bss stack's bytes never written;
// fiber: the game fiber's stack low-water; reverb: its work area's bytes, 0 = off)
void logStart()
{
    const uint32_t ram = g_srDbgRamUsed;
    const uint32_t v[] = {g_srDbgSeconds,
                          g_srDbgFps,
                          g_srDbgTarget,
                          g_srDbgLogic,
                          ram,
                          RAM_KB,
                          pct(ram, RAM_KB * 1024),
                          g_srDbgRamPeak,
                          (uint32_t)(uintptr_t)&__ftext_start - 0x80000000,
                          (uint32_t)(&__text_end - &__ftext_start),
                          (uint32_t)(&__data_end - &__fdata_start),
                          (uint32_t)(&__bss_end - &__bss_start),
                          g_srHeapUsed,
                          g_srDbgHeapPeak,
                          g_srDbgArena,
                          SR_ARENA_COURSE_BYTES,
                          g_srDbgCourse,
                          g_srDbgFront,
                          g_srDbgOvl,
                          g_srPerf[sr::kPfStackFree],
                          g_srFiber[3]};
    s_logLen = (int)(logPut(s_log,
                            "[PERF] t=%u fps=%u/%u logic=%u ram=%k/%uK %u% peak=%k kern=%k text=%k data=%k bss=%k heap=%k "
                            "hpeak=%k arena=%k/%k course=%k front=%k ovl=%k stackfree=%uB fiberfree=%uB",
                            v) -
                     s_log);
}

void logRest()
{
    const uint32_t v[] = {g_srDbgVram,      VRAM_KB,      pct(g_srDbgVram, VRAM_KB * 1024), VRAM_FB,         VRAM_SYS,
                          g_srDbgVramShared, g_srDbgVramScene, g_srDbgSpu,                  SPU_KB,          pct(g_srDbgSpu, SPU_AVAIL),
                          SPU_RESERVED,     g_srDbgReverb, g_srDbgPrims,                    MAX_RECTS,       sizeof(s_list),
                          g_srDbgHblMeasure, g_srDbgHblRebuild, g_srDbgHblLog,              g_srDbgHblMax};
    s_logLen = (int)(logPut(s_log + s_logLen,
                            " vram=%k/%uK %u% fb=%k sys=%k shared=%k scene=%k spu=%k/%uK %u% spures=%uB reverb=%u "
                            "overlay_vram=0 overlay_prims=%u/%u overlay_buf=%uB overlay_lines=%u/%u/%u/%u\n",
                            v) -
                     s_log);
    s_logPos = 0;
}

} // namespace

// --- the hooks (debug_overlay.h)
extern "C" void sr_dbgVramMark(int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0 || x < 0 || y < 0 || x >= 1024 || y >= VRAM_ROWS) return;
    if (x + w > 1024) w = 1024 - x;
    if (y + h > VRAM_ROWS) h = VRAM_ROWS - y;
    const int c0 = x / CELL_HW, c1 = (x + w - 1) / CELL_HW;
    const uint32_t cells = (c1 == 31 ? 0xFFFFFFFFu : (2u << c1) - 1u) & ~((1u << c0) - 1u);
    uint32_t *map = s_vramSharedOn ? s_vramShared : s_vramScene;
    for (int r = y; r < y + h; ++r) map[r] |= cells;
    s_vramDirty = true;
}
extern "C" void sr_dbgVramScene(void)
{
    __builtin_memset(s_vramScene, 0, sizeof(s_vramScene));
    s_vramDirty = true;
}
extern "C" void sr_dbgVramShared(int on) { s_vramSharedOn = on; }
extern "C" void sr_dbgVramSharedLost(void)
{
    __builtin_memset(s_vramShared, 0, sizeof(s_vramShared));
    s_vramDirty = true;
}

// demo.cpp, at the end of frame(), after everything else of the frame. One call a frame shown.
void sr::debugOverlayFrame(psyqo::GPU &gpu, unsigned parity)
{
    const uint16_t t0 = sr::lines();
    pollToggle();
    // psyqo's vblank count, latched at each flip
    const uint32_t vbl = gpu.getFrameCount(), rate = gpu.getRefreshRate();
    bool measured = false, rebuilt = false, logged = false;
    if (!s_started) {
        s_started       = true;
        g_srDbgTarget   = rate / 2;
        g_srDbgRamUsed  = ramUsed(true);
        g_srDbgVram     = vramUsed();
        g_srDbgSpu      = spuUsed();
        format();
    }
    const uint32_t ram = ramUsed(false);
    if (ram > g_srDbgRamPeak) g_srDbgRamPeak = ram;
    if (g_srHeapUsed > g_srDbgHeapPeak) g_srDbgHeapPeak = g_srHeapUsed;
    // a window starts again after a load (a file wait since the last frame) or any frame longer than a second. It
    // counts the frames shown after its first one.
    const bool stall = vbl - s_lastVbl > rate;
    s_lastVbl        = vbl;
    if (s_winLoads != g_srFiber[2] || s_winVbl == 0xFFFFFFFF || stall)
        s_winVbl = vbl, s_winFrames = 0, s_winSteps = g_srFiber[1], s_winLoads = g_srFiber[2];
    else
        ++s_winFrames;
    if (vbl - s_winVbl >= rate) {
        measure(vbl - s_winVbl, rate);
        g_srDbgSeconds = g_srDbgSeconds + 1;
        format();
        s_dirty[0] = s_dirty[1] = true, measured = true;
        s_logStep = g_srDbgLog ? 1 : 0; // (a line still being written is cut short: the newer one wins)
        s_winVbl = vbl, s_winFrames = 0, s_winSteps = g_srFiber[1];
    }
    if (g_srDbgVisible) {
        if (s_dirty[parity] && (!measured || s_lastFrag[parity] < 0)) {
            rebuild(parity);
            s_dirty[parity] = false, rebuilt = true;
        }
        if (s_lastFrag[parity] >= 0) gpu.chain(&s_list[parity][0], &s_list[parity][s_lastFrag[parity]]);
    }
    if (!measured && !rebuilt && s_logStep) { // the log line's part for this frame
        if (s_logStep < 3) {
            if (s_logStep == 1)
                logStart();
            else
                logRest();
            s_logStep = s_logStep + 1;
        } else {
            int n = s_logLen - s_logPos < LOG_CHUNK ? s_logLen - s_logPos : LOG_CHUNK;
            syscall_write(1, s_log + s_logPos, n);
            s_logPos += n;
            if (s_logPos >= s_logLen) s_logStep = 0;
        }
        logged = true;
    }
    const uint32_t hbl = (uint16_t)(sr::lines() - t0);
    g_srDbgHbl         = hbl;
    if (hbl > g_srDbgHblMax) g_srDbgHblMax = hbl;
    if (measured) g_srDbgHblMeasure = hbl;
    if (rebuilt) g_srDbgHblRebuild = hbl;
    if (logged && hbl > g_srDbgHblLog) g_srDbgHblLog = hbl;
}
