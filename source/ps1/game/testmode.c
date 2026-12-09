/*
 * gametest (P07 WP4): the oracle's input-log runs on the console, and their trace as CRCs.
 *
 * The disc's SRTEST directory (tools/ps1/ps1_trace.sh) carries one run: RUN.TXT (the oracle's run file, as
 * tools/ps1/oracle.sh writes it, with game=. and out=OUT), INPUT.TXT (the input script, when the log has one),
 * ARGS.TXT (the game's command line: --unlock or nothing) and RING.TXT (optional: the first trace row the ring
 * keeps), PROF.TXT (optional: arms the PC sampler, game/pc_sampler.cpp). sr_testMain reads them, then runs the game's main() exactly as the twin does: the oracle layer is linked
 * unchanged (oracle.c, trace.c, platform_oracle.c), so the trace rows are the same bytes.
 *
 * Its outputs (OUT/...) go to a write device here instead of files:
 *   OUT/t.bin      the trace: header CRC, then a running CRC-32 over the rows, kept every kTraceStep rows
 *                  (g_srTraceCk), and a ring of kRingRows full rows from g_srTrace[kTrRingAt] on (g_srTraceRing)
 *   OUT/sound.log  the sound log: a running CRC-32 over its bytes, kept at every kSoundStep frames (the CRC of the
 *                  lines of the frames before; g_srSoundCk)
 *   OUT/menu.log   the menu log (P11): the same checkpoints as the sound log (g_srMenuCk, g_srMenuLog)
 *   anything else  counted and dropped (oracle.log)
 * tools/ps1/trace.py ck computes the same numbers from the oracle's trace and sound log.
 * The run ends in exit() (oracle_exit): g_srTrace[kTrDone] = 0x100 | status; the game's fiber then only yields.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pack_core.h"
#include "game/sr_console.h"

enum { kTraceStep = 8, kTraceCks = 1100, kSoundStep = 256, kSoundCks = 80, kRingRows = 2, kRingBytes = 1536 };
enum {
    kTrDone,      /* 0x100 | exit status once the run has ended */
    kTrHeaderCrc, /* CRC-32 of the trace header text */
    kTrRowBytes,  /* bytes per row (from the header) */
    kTrRows,      /* rows written */
    kTrCrc,       /* running CRC of every row */
    kTrRingAt,    /* first row of the ring (RING.TXT) */
    kTrRingRows,  /* rows in the ring */
    kTrSoundBytes,
    kTrSoundLines,
    kTrSoundCrc,
    kTrDropped,   /* bytes written to other OUT/ files */
    kTrCount
};
volatile uint32_t g_srTrace[kTrCount];
volatile uint32_t g_srTraceCk[kTraceCks]; /* [k] = running row CRC after rows 0 .. (k+1)*kTraceStep - 1 */
volatile uint32_t g_srSoundCk[kSoundCks]; /* [k] = sound CRC of the lines of frames < (k+1)*kSoundStep */
volatile uint32_t g_srMenuCk[kSoundCks];  /* P11: the same for menu.log */
volatile uint32_t g_srMenuLog[3];         /* P11: menu.log bytes, lines, CRC */
uint8_t g_srTraceRing[kRingRows][kRingBytes];
/* The logic's cost (P07 WP6): scanlines in the game's fiber per race tick (from one trace row to the next; the
 * row and its CRC are included, a few lines), as a histogram and worst / sum / ticks. */
enum { kTickBins = 1024 };
extern volatile uint32_t g_srFiberLines; /* fiber.cpp */
volatile uint16_t g_srTickHist[kTickBins];
volatile uint32_t g_srTick[3]; /* worst, sum, ticks */
static uint32_t s_tickAt;
/* Memory marks (P07 WP5): heap top's peak above its start, read at every trace row and at the end. The stacks'
 * low-water marks are read from the dump (g_srFiber[3], the main stack's paint). */
void *libc_heap_start(void);
void *libc_heap_end(void);
volatile uint32_t g_srHeapPeak;
/* P08 pictures (tools/ps1/ps1_shots.sh): SRTEST/SHOTS.TXT lists trace rows; when one is written the scene holds the
 * picture (demo.cpp, g_srShotHold = shot + 1) with the shot's tag drawn, and records the camera it drew with. */
enum { kMaxShots = 16 };
static uint32_t s_shotRow[kMaxShots];
static unsigned s_shots, s_shotNext;
static int s_shotByFrame;
extern volatile uint32_t g_srShotRows[];
extern volatile uint32_t g_srShotHold;
long oracle_frame(void);

/* P11: called at each present (game/front.c, before oracle_frame_end counts it): a frame-numbered shot */
void sr_testPresent(void)
{
    const uint32_t f = (uint32_t)oracle_frame();
    if (s_shotByFrame && s_shotNext < s_shots && f == s_shotRow[s_shotNext]) {
        g_srShotRows[s_shotNext] = f;
        g_srShotHold = ++s_shotNext;
    }
}
volatile uint32_t g_srShotHold;
/* P08 WP7: one game tick per scene frame (two vertical blanks), the GPU tail waited out and each race frame's costs
 * recorded (demo.cpp g_srPerfRec) instead of the ticks run back to back */
volatile uint32_t g_srPaced;
volatile uint32_t g_srShotRows[kMaxShots];
extern volatile uint32_t g_srPcGate; /* pc_sampler.cpp: bit 1 = a race is being traced */
/* P11 WP4: the bytes the heap's blocks hold (each block's size is in its header, the word before the pointer: nugget
 * common/libc/alloc.c), counted by wrapping the allocator's entry points in this kind (build.mk), and at each load of
 * the front end's overlay (ui/overlay.c): the heap in use, its break and the load's vertical blanks. Round trips leak
 * nothing when the in-use figure is the same at every return to the menus. */
#include "platform/heapcount.h" /* g_srHeapUsed and the wrappers (P12e: shared with the debug overlay's kind) */
volatile uint32_t g_srOvlLoads[16][4]; /* in use, break above the start, vertical blanks, course arena marks */
volatile uint32_t g_srOvlCount;
static uint32_t s_ovlT0;
uint32_t sr_consoleLiveFrames(void);
extern volatile uint32_t g_srArena[][4];
void sr_testOverlay(int done)
{
    if (!done) {
        s_ovlT0 = sr_consoleLiveFrames();
        return;
    }
    volatile uint32_t *e = g_srOvlLoads[g_srOvlCount % 16];
    e[0] = g_srHeapUsed;
    e[1] = (uint32_t)((uintptr_t)libc_heap_end() - (uintptr_t)libc_heap_start());
    e[2] = sr_consoleLiveFrames() - s_ovlT0;
    e[3] = g_srArena[1][1]; /* kArCourse, kAsUsed */
    g_srOvlCount = g_srOvlCount + 1;
}

static void heapMark(void)
{
    const uint32_t used = (uint32_t)((uintptr_t)libc_heap_end() - (uintptr_t)libc_heap_start());
    if (used > g_srHeapPeak) g_srHeapPeak = used;
}

/* Transient heap break while a card operation has outstanding sectors. */
volatile uint32_t g_srCardHeapPeak;
void sr_markCardHeap(void)
{
    uint32_t bytes = (uintptr_t)libc_heap_end() - (uintptr_t)libc_heap_start();
    if (bytes > g_srCardHeapPeak) g_srCardHeapPeak = bytes;
}

/* ---- the sink device ---- */
enum { kSinkTrace = 1, kSinkSound, kSinkMenu, kSinkOther };
static struct {
    uint8_t hdr[12];
    unsigned hdrHave, textLen, textHave;
    uint32_t textCrc;
    unsigned rowHave;
    uint32_t rowCrc;
    int parsing; /* the header text is being read: parse the field sizes as it comes */
    char field[16];
    unsigned fieldLen;
} s_tr;
/* a log whose lines start with their frame number (sound.log, menu.log): a running CRC with checkpoints by frame */
struct LineLog {
    uint32_t crc;
    long lineFrame; /* frame number of the line being written (-1: at a line start) */
    unsigned nextCk;
    int inNumber;
    volatile uint32_t *ck;    /* the checkpoints */
    volatile uint32_t *bytes, *lines, *crcOut;
};
static struct LineLog s_snd = {0, -1, 0, 0, g_srSoundCk, &g_srTrace[kTrSoundBytes], &g_srTrace[kTrSoundLines],
                               &g_srTrace[kTrSoundCrc]};
static struct LineLog s_menu = {0, -1, 0, 0, g_srMenuCk, &g_srMenuLog[0], &g_srMenuLog[1], &g_srMenuLog[2]};

static void *sinkOpen(const char *path, int write, long *size)
{
    (void)size;
    if (!write || strncmp(path, "OUT/", 4) != 0) return NULL;
    if (!strcmp(path + 4, "t.bin")) return (void *)(uintptr_t)kSinkTrace;
    if (!strcmp(path + 4, "sound.log")) return (void *)(uintptr_t)kSinkSound;
    if (!strcmp(path + 4, "menu.log")) return (void *)(uintptr_t)kSinkMenu;
    return (void *)(uintptr_t)kSinkOther;
}

static void headerField(void)
{
    /* "name:u32" etc.: the row size is the sum of the types */
    s_tr.field[s_tr.fieldLen] = 0;
    char *t = strchr(s_tr.field, ':');
    if (t) g_srTrace[kTrRowBytes] += (t[2] == '3') ? 4 : 2;
    s_tr.fieldLen = 0;
}

static void traceRowByte(const uint8_t *p, unsigned n)
{
    while (n) {
        const unsigned rowBytes = g_srTrace[kTrRowBytes];
        unsigned take = rowBytes - s_tr.rowHave;
        if (take > n) take = n;
        const uint32_t row = g_srTrace[kTrRows];
        if (row >= g_srTrace[kTrRingAt] && row < g_srTrace[kTrRingAt] + kRingRows && rowBytes <= kRingBytes)
            memcpy(&g_srTraceRing[row - g_srTrace[kTrRingAt]][s_tr.rowHave], p, take);
        g_srTrace[kTrCrc] = sr_crc32(p, take, g_srTrace[kTrCrc]);
        s_tr.rowHave += take;
        p += take;
        n -= take;
        if (s_tr.rowHave == rowBytes) {
            s_tr.rowHave = 0;
            g_srTrace[kTrRows] = row + 1;
            const uint32_t now = g_srFiberLines, d = now - s_tickAt;
            s_tickAt = now;
            heapMark();
            g_srPcGate |= 2;
            if (row > 0) { /* the first row's interval holds the load */
                g_srTickHist[d < kTickBins ? d : kTickBins - 1]++;
                if (d > g_srTick[0]) g_srTick[0] = d;
                g_srTick[1] += d;
                g_srTick[2]++;
            }
            if (row >= g_srTrace[kTrRingAt] && row < g_srTrace[kTrRingAt] + kRingRows) g_srTrace[kTrRingRows]++;
            if (!s_shotByFrame && s_shotNext < s_shots && row == s_shotRow[s_shotNext]) {
                g_srShotRows[s_shotNext] = row;
                g_srShotHold = ++s_shotNext;
            }
            if ((row + 1) % kTraceStep == 0 && (row + 1) / kTraceStep - 1 < kTraceCks)
                g_srTraceCk[(row + 1) / kTraceStep - 1] = g_srTrace[kTrCrc];
        }
    }
}

static void traceWrite(const uint8_t *p, unsigned n)
{
    while (n) {
        if (s_tr.hdrHave < 12) { /* "SRTRACE1" + text length */
            s_tr.hdr[s_tr.hdrHave++] = *p++;
            n--;
            if (s_tr.hdrHave == 12) memcpy(&s_tr.textLen, s_tr.hdr + 8, 4);
            continue;
        }
        if (s_tr.textHave < s_tr.textLen) {
            char c = (char)*p;
            g_srTrace[kTrHeaderCrc] = sr_crc32(p, 1, g_srTrace[kTrHeaderCrc]);
            s_tr.textHave++;
            p++;
            n--;
            if (c == ',') headerField();
            else if (c == ':') s_tr.fieldLen = 0, s_tr.field[s_tr.fieldLen++] = c; /* keep ":type" only */
            else if (s_tr.fieldLen < sizeof(s_tr.field) - 1) s_tr.field[s_tr.fieldLen++] = c;
            if (s_tr.textHave == s_tr.textLen) headerField();
            continue;
        }
        if (!g_srTrace[kTrRowBytes]) sr_consoleStop("trace: no fields in the header");
        traceRowByte(p, n);
        return;
    }
}

static void logCheckpoints(struct LineLog *l, long frame)
{
    while (frame >= (long)(l->nextCk + 1) * kSoundStep && l->nextCk < kSoundCks) l->ck[l->nextCk++] = l->crc;
}

static void logWrite(struct LineLog *l, const uint8_t *p, unsigned n)
{
    for (unsigned i = 0; i < n; i++) {
        const uint8_t c = p[i];
        if (l->lineFrame < 0) { /* a line starts: its frame number decides the checkpoints before it */
            l->lineFrame = 0;
            l->inNumber = 1;
        }
        if (l->inNumber) {
            if (c >= '0' && c <= '9') l->lineFrame = l->lineFrame * 10 + (c - '0');
            else {
                l->inNumber = 0;
                logCheckpoints(l, l->lineFrame);
                /* the line's bytes so far (its number) were not yet in the CRC: add them now */
                char num[16];
                int k = snprintf(num, sizeof(num), "%ld", l->lineFrame);
                l->crc = sr_crc32((const uint8_t *)num, (uint32_t)k, l->crc);
            }
        }
        if (!l->inNumber) l->crc = sr_crc32(&c, 1, l->crc);
        (*l->bytes)++;
        if (c == '\n') {
            (*l->lines)++;
            l->lineFrame = -1;
        }
    }
    *l->crcOut = l->crc;
}

/* D63: lines spent in the sink (the trace's and sound log's CRCs, the ring copy), all of it inside the logic's fiber
 * window: a paced run reports it (demo.cpp's record) so the logic column can be read without the test's own work */
volatile uint32_t g_srSinkLines;
static void sinkWriteBody(void *h, const void *buf, long n);
static inline uint16_t sinkLines(void)
{
    volatile uint16_t *const c = (volatile uint16_t *)0xbf801110u;
    uint16_t a, b;
    do {
        a = *c;
        b = *c;
    } while (a != b);
    return a;
}

static long sinkWrite(void *h, const void *buf, long n)
{
    const uint16_t l0 = sinkLines();
    sinkWriteBody(h, buf, n);
    g_srSinkLines += (uint16_t)(sinkLines() - l0);
    return n;
}

/* D63: the oracle's per-tick trace copy (oracle/trace.c, called from the game's main loop) is test work as well */
void __real_oracle_trace_tick(void);
void __wrap_oracle_trace_tick(void)
{
    const uint16_t l0 = sinkLines();
    __real_oracle_trace_tick();
    g_srSinkLines += (uint16_t)(sinkLines() - l0);
}

static void sinkWriteBody(void *h, const void *buf, long n)
{
    switch ((uintptr_t)h) {
    case kSinkTrace: traceWrite((const uint8_t *)buf, (unsigned)n); break;
    case kSinkSound: logWrite(&s_snd, (const uint8_t *)buf, (unsigned)n); break;
    case kSinkMenu: logWrite(&s_menu, (const uint8_t *)buf, (unsigned)n); break;
    default: g_srTrace[kTrDropped] += (uint32_t)n; break;
    }
}

static const sr_fdev kSink = {sinkOpen, NULL, sinkWrite, NULL};

/* ---- the run ---- */
extern int sr_testGameSlot(int write);
int sr_cardFailAfter;
static char cardAction;
/* These menu functions live in FRONT.OVL, just like the normal Load/Save screen. */
static int __attribute__((noinline)) __wrap_sr_testSlot(int write)
{
    extern void sr_frontOverlay(void);
    sr_frontOverlay();
    return sr_testGameSlot(write);
}
static void cardRoundTrip(int *status)
{
    extern int g_saveBlock[554], g_srUiLang, g_optMusicVolume;
    extern void sr_frontOverlay(void), SaveGameSettings(void), SavePadTypesImpl(void);
    extern int LoadGameSettings(void);
    sr_frontOverlay();
    if (cardAction == 'D' || cardAction == 'F') {
        if (cardAction == 'F') sr_cardFailAfter = 4;
        /* Three incompressible recordings exceed the Dreamcast bundle budget. */
        for (int i = 0; i < (cardAction == 'F' ? 1 : 3); ++i) {
            char path[] = "GHOST/G00.GHO";
            path[8] += i;
            FILE *f = fopen(path, "wb");
            if (!f) { *status = 14; return; }
            uint32_t header[3] = {1000 + i, 300, 4000};
            fwrite(header, sizeof(header), 1, f);
            uint32_t seed = i + 1;
            for (int j = 0; j < 4000; ++j) {
                seed = seed*1664525u + 1013904223u;
                uint16_t v = seed >> 16;
                fwrite(&v, sizeof(v), 1, f);
            }
            fclose(f);
        }
    } else if (cardAction == 'C') {
        FILE *f = fopen("SAVE/R01.SAV", "rb");
        if (f) { fclose(f); *status = 15; }
    } else if (cardAction == 'W') {
        g_srUiLang = 2;
        g_optMusicVolume = 3;
        SaveGameSettings();
        SavePadTypesImpl();
        if (!__wrap_sr_testSlot(1)) *status = 10;
    } else {
        int expect[554];
        FILE *f = fopen("SRTEST/EXPECT.BIN", "rb");
        if (!f || fread(expect, sizeof(expect), 1, f) != 1) *status = 11;
        if (f) fclose(f);
        memset(g_saveBlock, 0, sizeof(g_saveBlock));
        if (!__wrap_sr_testSlot(0) || memcmp(expect, g_saveBlock, sizeof(expect))) *status = 12;
        g_srUiLang = g_optMusicVolume = -1;
        LoadGameSettings();
        if (g_srUiLang != 2 || g_optMusicVolume != 3) *status = 13;
    }
}

static void endRun(int status)
{
    g_srPcGate &= ~2u;
    logCheckpoints(&s_snd, 1L << 30); /* the checkpoints after the last line */
    logCheckpoints(&s_menu, 1L << 30);
    if (cardAction) cardRoundTrip(&status);
    heapMark();
    g_srTrace[kTrDone] = 0x100u | (uint32_t)(status & 0xff);
    for (;;) sr_consoleYield();
}

static long readSmall(const char *path, char *buf, long cap)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    long n = (long)fread(buf, 1, (size_t)cap - 1, f);
    fclose(f);
    buf[n < 0 ? 0 : n] = 0;
    return n;
}

int sr_cardTimingRequested(void) { char buf[4]; return readSmall("SRTEST/CARDTIME.TXT", buf, sizeof(buf)) > 0; }

void sr_pcSamplerInstall(void); /* pc_sampler.cpp */

int sr_testMain(int argc, char *argv[])
{
    static char args[64], ring[16];
    static char *av[6];
    static const char *const env[] = {"SR_ORACLE_RUN=SRTEST/RUN.TXT", NULL};
    (void)argc;
    sr_setExitHandler(endRun);
    sr_stdioAddDevice(&kSink);
    sr_setEnv(env);
    if (readSmall("SRTEST/CARDTEST.TXT", ring, sizeof(ring)) > 0) cardAction = ring[0];
    if (readSmall("SRTEST/RING.TXT", ring, sizeof(ring)) > 0) g_srTrace[kTrRingAt] = (uint32_t)atoi(ring);
    if (readSmall("SRTEST/PROF.TXT", ring, sizeof(ring)) >= 0) {
        extern volatile uint32_t g_srPcWant;
        if (ring[0] == '2') g_srPcWant = 2; /* ps1_trace.sh --prof-scene: the drawing side of race frames */
        if (ring[0] == '3') g_srPcWant = 1; /* ps1_trace.sh --prof-fiber: the game's fiber outside race ticks (loads, menus) */
        sr_pcSamplerInstall();
    }
    /* P08 WP7: tools/ps1/ps1_perf.sh; "2" = paced with the racers' A/B hash (racers_ab.sh); "3" = P15b WP3 real-time
     * overlapped CPU+GPU with D64/D66 frameskip */
    if (readSmall("SRTEST/PACED.TXT", ring, sizeof(ring)) >= 0)
        g_srPaced = ring[0] == '3' ? 3 : ring[0] == '2' ? 2 : 1;
    {
        /* P08 WP7 (ps1_perf.sh SR_LOOK="far flat imp [water [lod [racerMid [racerMidCut [precipStep [nearShadows [skySimple]]]]]]]"):
         * the world's look switches for a measurement run (0 keeps a switch's default) */
        extern volatile uint32_t g_srFarPct, g_srFlatPct, g_srImpPct, g_srWaterRows, g_srLodPct;
        extern volatile uint32_t g_srRacerMid, g_srRacerMidCut; /* D63: fields 6 / 7, game/racers.c */
        extern volatile uint32_t g_srPrecipStep, g_srNearShadows, g_srSkySimple; /* P15b WP4: fields 8..10, demo.cpp */
        static char look[64];
        if (readSmall("SRTEST/LOOK.TXT", look, sizeof(look)) > 0) {
            char *t = look;
            const uint32_t far = (uint32_t)strtoul(t, &t, 10), flat = (uint32_t)strtoul(t, &t, 10),
                           imp = (uint32_t)strtoul(t, &t, 10), water = (uint32_t)strtoul(t, &t, 10),
                           lod = (uint32_t)strtoul(t, &t, 10);
            g_srRacerMid = (uint32_t)strtoul(t, &t, 10);
            g_srRacerMidCut = (uint32_t)strtoul(t, &t, 10);
            g_srPrecipStep = (uint32_t)strtoul(t, &t, 10);
            g_srNearShadows = (uint32_t)strtoul(t, &t, 10);
            g_srSkySimple = (uint32_t)strtoul(t, &t, 10);
            if (water) g_srWaterRows = water;
            if (lod) g_srLodPct = lod;
            if (far) g_srFarPct = far;
            if (flat) g_srFlatPct = flat;
            if (imp) g_srImpPct = imp;
        }
    }
    {
        /* P11 WP6 (ps1_trace.sh / ps1_shots.sh SR_LANG=0..4): the front end's language from boot, for the pictures of
         * each language (the logs never use the console's language item: on the PC it is Exit to Windows) */
        extern int g_srUiLang;
        static char lang[8];
        if (readSmall("SRTEST/LANG.TXT", lang, sizeof(lang)) > 0 && lang[0] >= '0' && lang[0] <= '4')
            g_srUiLang = lang[0] - '0';
    }
    {
        /* WP-HW1 (plan D69, ps1_trace.sh SR_CD_TEST="K N"): a CD fault in every Nth read run from here on: K = S (the
         * first sector reads as a skip: the re-seek), L (the second data ready served about 3 sector periods late),
         * D (the first acknowledge swallowed: the silent drive's abort and retry) */
        extern volatile uint32_t g_srCdTestKind, g_srCdTestEvery, g_srCdTestNoCheck;
        static char cdt[16];
        if (readSmall("SRTEST/CDTEST.TXT", cdt, sizeof(cdt)) > 0 &&
            (cdt[0] == 'S' || cdt[0] == 'L' || cdt[0] == 'D' || cdt[0] == 'l')) {
            g_srCdTestEvery = (uint32_t)atoi(cdt + 1);
            g_srCdTestNoCheck = cdt[0] == 'l'; /* the read before WP-HW1: every sector taken as the expected one */
            g_srCdTestKind = cdt[0] == 'l' ? 'L' : (uint32_t)cdt[0];
        }
    }
    {
        /* P16 (D64, ps1_trace.sh SR_FSKIP=1): Options > Graphics > Frameskip on from boot */
        extern int g_srFrameskip;
        static char fskip[4];
        if (readSmall("SRTEST/FSKIP.TXT", fskip, sizeof(fskip)) > 0 && fskip[0] == '1') g_srFrameskip = 1;
    }
    {
        static char shots[160];
        if (readSmall("SRTEST/SHOTS.TXT", shots, sizeof(shots)) > 0)
            for (char *t = shots; *t && s_shots < kMaxShots;) {
                while (*t && (*t < '0' || *t > '9')) {
                    if (*t == 'f') s_shotByFrame = 1; /* P11: f<N> = the oracle's presented frame N (menu frames) */
                    t++;
                }
                if (!*t) break;
                s_shotRow[s_shots++] = (uint32_t)strtoul(t, &t, 10); /* ascending */
            }
    }
    int n = 0;
    av[n++] = argv[0];
    if (readSmall("SRTEST/ARGS.TXT", args, sizeof(args)) > 0) {
        for (char *t = args; *t && n < 5;) {
            while (*t == ' ' || *t == '\r' || *t == '\n') *t++ = 0;
            if (!*t) break;
            av[n++] = t;
            while (*t && *t != ' ' && *t != '\r' && *t != '\n') t++;
        }
    }
    av[n] = NULL;
    exit(sr_game_main(n, av));
}
