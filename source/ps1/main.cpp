/*
 * Sonic R -> PlayStation, P03 skeleton (PS1/docs/ports/sonic-r/execution/p03-psyqo-skeleton-and-harness.md).
 *
 * No game code yet. Boot: build stamp, arenas, then TEST.BIN read from the disc twice (the second time after a long
 * seek) and checked against the CRC tools/ps1/mkdisc.sh baked in. The demo scene (demo.cpp) then runs at the game's
 * 30 Hz. P04-A adds the load test: Resort Island's texture pack, its day / clear sky and its course pack read
 * into the course arena, checked (pack.hh), the first two uploaded to VRAM by the frame loop; load times in vertical
 * blanks and (TEST build) a CRC of the VRAM read back, in g_srLoad. Everything the headless runner checks is in RAM words (g_sr*): printf from frame() is lost under psyqo, so
 * only the boot coroutine writes to the TTY.
 */
#include <stdint.h>

#include "srbuild.h"

#include <psyqo/alloc.h>
#include <psyqo/application.hh>
#include <psyqo/cdrom-device.hh>
#include <psyqo/coroutine.hh>
#include <psyqo/font.hh>
#include <psyqo/gpu.hh>
#include <psyqo/hardware/gpu.hh>
#include <psyqo/iso9660-parser.hh>
#include <psyqo/kernel.hh>
#include <psyqo/xprintf.h>

#include "demo.hh"
#include "fiber.hh"
#include "game/sr_console.h"
#if SR_GAME
#include "save/card.hh"
#include "save/storage.h"
#include "game/cdfile.hh"
#include "libc/include/sr_fdev.h"
#endif
#if SR_PERF
extern volatile uint32_t g_srExp;
#endif
#if SR_TEST || SR_PERF
extern volatile uint32_t g_srWorldFade;
extern volatile uint32_t g_srFlatPct;
extern volatile uint32_t g_srLodPct;
extern volatile uint32_t g_srImpPct;
#endif
#include "gen/srpack.h"
#include "pack.hh"
#include "platform/arena.hh"
#include "platform/cdstat.h"
#include "platform/irq_guard.hh"
#include "platform/pad.hh"
#include "platform/perf.hh"
#include "platform/stack.hh"

#include "test_crc.h" /* build/ps1/<kind>/test_crc.h: TEST.BIN's CRC-32, written by tools/ps1/mkdisc.sh (0 before) */

/* The IRQ guard (platform/irq_guard.cpp) reads these. */
psyqo::GPU *g_ps1GPU = nullptr;
psyqo::CDRomDevice *g_ps1CDRom = nullptr;

/* Headless evidence (tools/ps1/headless.sh --watch). */
volatile uint32_t g_srFrame = 0;
volatile uint32_t g_srBootDone = 0; /* 1 once every boot test has reported */
volatile uint32_t g_srPass = 0, g_srFail = 0; /* one bit per sr::Test */
volatile uint32_t g_srCrc = 0;
volatile uint32_t g_srGame = 0; /* 1: the game runs on its fiber (P07); 2: its main() returned */
volatile uint32_t g_srPad = 0; /* pad 1: bit n = psyqo AdvancedPad::Button n pressed; bit 31 = connected */
volatile uint32_t g_srPad2 = 0; /* pad 2 (P15b WP1): same bit layout for port 2 */
const char g_srStamp[] = SR_STAMP; /* mkdisc.sh finds this string in the EXE */
#if SR_TEST
volatile uint32_t g_srTestBuild = 1; /* `make dist` refuses an EXE with this symbol */
volatile uint32_t g_srTestStop = 0;  /* the runner pokes 1: take the allocation-failure path (sr::stop) */
#endif
#if SR_PERF
volatile uint32_t g_srPerfBuild = 1; /* `make dist` refuses an EXE with this symbol */
#endif

namespace {

constexpr uint32_t kTestBytes = 65536;

#if SR_GAME
/* the game's stdout / stderr: to the TTY (psyqo's printf; seen in the headless runner's log) */
void ttyOut(const char *s, int n) { printf("%.*s", n, s); }
#endif

class SrApp final : public psyqo::Application {
    void prepare() override;
    void createScene() override;

  public:
    psyqo::CDRomDevice m_cdrom;
    psyqo::ISO9660Parser m_iso = psyqo::ISO9660Parser(&m_cdrom);
    psyqo::Font<8> m_font;
    PS1Pad m_pad;
    psyqo::Coroutine<> m_boot;
    psyqo::Coroutine<> boot();
};

SrApp g_app;
sr::DemoScene g_scene;

void SrApp::prepare() {
    psyqo::GPU::Configuration config;
    config.set(psyqo::GPU::Resolution::W320)
        .set(psyqo::GPU::VideoMode::NTSC)
        .set(psyqo::GPU::ColorMode::C15BITS)
        .set(psyqo::GPU::Interlace::PROGRESSIVE);
    gpu().initialize(config);
    m_cdrom.prepare();
#if SR_GAME
    sr_cardRegister();
#endif
    g_ps1GPU = &gpu();
    g_ps1CDRom = &m_cdrom;
    PS1IrqGuardInstall();
    sr::arenaInit();
}

void SrApp::createScene() {
    m_font.uploadSystemFont(gpu(), {{.x = 960, .y = 0}}); /* the system slot: course packs never use it */
    m_pad.initialize();
    g_scene.m_font = &m_font;
    g_scene.m_pad = &m_pad;
    pushScene(&g_scene);
    m_boot = boot();
    m_boot.resume();
}

void test(sr::Test t, bool ok) {
    if (ok) g_srPass = g_srPass | (1u << t);
    else g_srFail = g_srFail | (1u << t);
}

psyqo::Coroutine<> SrApp::boot() {
    using namespace psyqo::timer_literals;
    printf("SONICR %s\n", SR_STAMP);

    /* Arenas: the three pools exist, an allocation lands inside its pool, an oversized one is refused and counted. */
    {
        sr::Arena &a = sr::g_arena[sr::kArScreen];
        uint8_t *p = a.alloc(1024, 16);
        const bool placed = p && ((uintptr_t)p & 15) == 0 && g_srArena[sr::kArScreen][sr::kAsUsed] >= 1024;
        const bool refused = a.alloc(sr::kArenaBytes[sr::kArScreen]) == nullptr &&
                             g_srArena[sr::kArScreen][sr::kAsFailed] == 1;
        a.reset();
        test(sr::kTestArena, placed && refused && g_srArena[sr::kArScreen][sr::kAsUsed] == 0);
    }

    int tries = 0;
    while (!co_await m_cdrom.reset() && ++tries < 10) co_await gpu().delay(1_s);
    while (!co_await m_iso.initialize() && ++tries < 10) co_await gpu().delay(1_s);
    /* P11 WP7: the game kinds skip the bench's CD checks, load test and camera path (P03-P05; about 5 s of a cold
     * boot): the game never uses them (demo.cpp), and the test kinds keep them */
#if !SR_GAME
    uint8_t *const buffer = sr::g_arena[sr::kArCourse].allocOrStop(kTestBytes, "course arena: TEST.BIN");
    psyqo::ISO9660Parser::DirEntry entry, pad;
    /* mkpsxiso writes ISO9660 level-1 names with the ";1" version (the parser compares raw names). */
    const bool found = tries < 10 && co_await m_iso.getDirentry("TEST.BIN;1", &entry) &&
                       entry.type == psyqo::ISO9660Parser::DirEntry::FILE && entry.size == kTestBytes;
    bool ok1 = false, ok2 = false;
    if (!found) {
        printf("SONICR CD: TEST.BIN missing (tries %d)\n", tries);
    } else {
        ok1 = m_cdrom.readSectorsBlocking(entry.LBA, kTestBytes / 2048, buffer, gpu());
        const uint32_t crc = ok1 ? sr::crc32(buffer, kTestBytes) : 0;
        g_srCrc = crc;
        ok1 = ok1 && crc == SR_TEST_CRC && SR_TEST_CRC != 0u;
        printf("SONICR CD: TEST.BIN %u bytes at LBA %u, crc %08x %s (expected %08x)\n", (unsigned)entry.size,
               (unsigned)entry.LBA, (unsigned)crc, ok1 ? "OK" : "BAD", (unsigned)SR_TEST_CRC);
        /* Long seek: PAD.BIN is mastered last, megabytes away; read its last sector, then TEST.BIN again. */
        if (co_await m_iso.getDirentry("PAD.BIN;1", &pad) && pad.type == psyqo::ISO9660Parser::DirEntry::FILE) {
            uint8_t *const sector = sr::g_arena[sr::kArCourse].allocOrStop(2048, "course arena: sector");
            const uint32_t far = pad.LBA + pad.size / 2048 - 1;
            const bool padOk = m_cdrom.readSectorsBlocking(far, 1, sector, gpu());
            __builtin_memset(buffer, 0, kTestBytes);
            ok2 = padOk && m_cdrom.readSectorsBlocking(entry.LBA, kTestBytes / 2048, buffer, gpu()) &&
                  sr::crc32(buffer, kTestBytes) == SR_TEST_CRC;
            printf("SONICR CD: seek to LBA %u and back: %s\n", (unsigned)far, ok2 ? "OK" : "BAD");
        } else {
            printf("SONICR CD: PAD.BIN missing\n");
        }
    }
    sr::g_arena[sr::kArCourse].reset();
    test(sr::kTestCdCrc, ok1);
    test(sr::kTestCdSeek, ok2);

    /* P04-A load test. The disc carries the packs only when the converter's output exists (tools/ps1/mkdisc.sh);
     * without them kTestPack stays unset (neither pass nor fail) and run.sh expects that. */
    {
        struct Item {
            const char *name;
            uint16_t kind;
        };
        static const Item items[sr::kLoadRows] = {
            {"TEX1N.PAK;1", SRPK_KIND_TEX}, {"SKY1DC.PAK;1", SRPK_KIND_SKY}, {"CRS1.PAK;1", SRPK_KIND_COURSE}};
        sr::Arena &arena = sr::g_arena[sr::kArCourse];
        unsigned present = 0, good = 0;
        const uint8_t *course = nullptr;
        for (unsigned row = 0; row < sr::kLoadRows; row++) {
            volatile uint32_t *w = g_srLoad[row];
            arena.reset();
            psyqo::ISO9660Parser::DirEntry e;
            if (!(co_await m_iso.getDirentry(items[row].name, &e)) || e.type != psyqo::ISO9660Parser::DirEntry::FILE)
                continue;
            present++;
            w[sr::kLdBytes] = e.size;
            const uint32_t sectors = (e.size + 2047) / 2048;
            uint8_t *buf = arena.alloc(sectors * 2048, 4);
            sr::PackStatus st = sr::kPkRoom;
            if (buf) {
                const uint32_t t0 = gpu().getLiveFrameCount();
                const bool read = m_cdrom.readSectorsBlocking(e.LBA, sectors, buf, gpu());
                const uint32_t t1 = gpu().getLiveFrameCount();
                w[sr::kLdReadVbl] = t1 - t0;
                st = read ? sr::packCheck(buf, e.size, items[row].kind) : sr::kPkRead;
                w[sr::kLdCheckVbl] = gpu().getLiveFrameCount() - t1;
            }
            w[sr::kLdArenaMost] = g_srArena[sr::kArCourse][sr::kAsMost];
            if (st == sr::kPkOk && items[row].kind != SRPK_KIND_COURSE) {
                co_await sr::packUpload(buf, row); /* the frame loop uploads (pack.hh: never a timer here) */
                if (items[row].kind == SRPK_KIND_SKY) g_scene.setSky(buf); /* P05: page, CLUT, texel (0,0) */
            }
            if (st == sr::kPkOk && items[row].kind == SRPK_KIND_COURSE) course = buf;
            w[sr::kLdStatus] = st;
            good += st == sr::kPkOk;
            printf("SONICR load: %s %u bytes, status %u, read %u vbl, check %u vbl, upload %u vbl, vram crc %08x, "
                   "arena most %u\n",
                   items[row].name, (unsigned)e.size, (unsigned)st, (unsigned)w[sr::kLdReadVbl],
                   (unsigned)w[sr::kLdCheckVbl], (unsigned)w[sr::kLdUploadVbl], (unsigned)w[sr::kLdVramCrc],
                   (unsigned)w[sr::kLdArenaMost]);
        }
        /* P05: the course pack (loaded last) stays resident for the world bench; textures and sky are in VRAM */
        if (course) g_scene.m_course = course;
        else arena.reset();
        if (present) test(sr::kTestPack, good == present && present == sr::kLoadRows);
    }
    /* P05 lap sweep: the oracle's camera over lap 1 (tools/ps1/campath.py), when the disc has it */
    {
        psyqo::ISO9660Parser::DirEntry e;
        if ((co_await m_iso.getDirentry("CAM1.BIN;1", &e)) && e.type == psyqo::ISO9660Parser::DirEntry::FILE) {
            const uint32_t sectors = (e.size + 2047) / 2048;
            uint8_t *buf = sr::g_arena[sr::kArScreen].alloc(sectors * 2048, 4);
            uint32_t count = 0;
            if (buf && m_cdrom.readSectorsBlocking(e.LBA, sectors, buf, gpu())) {
                __builtin_memcpy(&count, buf + 4, 4);
                if (__builtin_memcmp(buf, "SRCM", 4) == 0 && 16 + 32 * count <= e.size) {
                    g_scene.m_camPath = buf;
                    uint32_t flags = 0;
                    __builtin_memcpy(&flags, buf + 12, 4);
                    if (flags & 1) g_srPose = kPoseLap; /* start-at-boot copy (world_sweep.sh --emu ds: no pokes there) */
#if SR_PERF
                    g_srExp = (flags >> 8) & 0xff;      /* ... and its experiment number (--exp) */
#endif
#if SR_TEST || SR_PERF
                    if ((flags >> 16) & 0xff) g_srFarPct = (flags >> 16) & 0xff;     /* --far */
                    if ((flags >> 24) & 0xff) g_srWorldFade = (flags >> 24) & 0xff; /* --fade */
                    g_srFlatPct = buf[10];                                          /* --flat (course word, byte 2) */
                    if (buf[11]) g_srLodPct = buf[11];                              /* --lod (byte 3) */
                    if (buf[9]) g_srImpPct = buf[9];                                /* --imp (byte 1) */
#endif
                }
            }
            printf("SONICR cam path: %u bytes, %u poses, %s\n", (unsigned)e.size, (unsigned)count,
                   g_scene.m_camPath ? "ok" : "REFUSED");
        }
    }

#endif /* !SR_GAME */

    sr::perfMemory();
    test(sr::kTestStack, g_srPerf[sr::kPfStackGuard] == 0 && g_srPerf[sr::kPfStackFree] > 1024);
    printf("SONICR mem: stack %u of %u bytes never written, guard %s; heap %u bytes; .bss ends %08x\n",
           (unsigned)g_srPerf[sr::kPfStackFree], (unsigned)PS1_STACK_BYTES,
           g_srPerf[sr::kPfStackGuard] ? "BROKEN" : "intact", (unsigned)g_srPerf[sr::kPfHeapUsed],
           (unsigned)(uintptr_t)psyqo_heap_start());
    for (unsigned k = 0; k < sr::kArCount; k++)
        printf("SONICR mem: arena %u: %u bytes, most used %u, refused %u\n", k, (unsigned)g_srArena[k][sr::kAsBytes],
               (unsigned)g_srArena[k][sr::kAsMost], (unsigned)g_srArena[k][sr::kAsFailed]);
    printf("SONICR boot: pass %02x fail %02x\n", (unsigned)g_srPass, (unsigned)g_srFail);
    g_srBootDone = 1;

    /* P07: the game's main() on its fiber, when the disc carries the game's files (tools/ps1/mkdisc.sh --game);
     * the scene resumes it once a frame (demo.cpp). */
#if SR_GAME
    {
        psyqo::ISO9660Parser::DirEntry e;
        const bool scanned = co_await sr::cdFilesScan(m_iso);
        printf("SONICR files: %u in %u directories%s\n", (unsigned)g_srCd[0], (unsigned)g_srCd[1],
               scanned ? "" : ", scan FAILED");
        if (scanned && (co_await m_iso.getDirentry("GENERAL/SONICR.BIT;1", &e)) &&
            e.type == psyqo::ISO9660Parser::DirEntry::FILE) {
            static char arg0[] = "sonicr";
            static char *argv[] = {arg0, nullptr};
            sr_stdioSetConsole(ttyOut);
            sr::fiberStart(SR_TEST ? sr_testMain : sr_game_main, 1, argv);
            g_srGame = 1;
            printf("SONICR game: started\n");
        }
    }
#endif
}

int appMain() { return g_app.run(); }

}  // namespace

namespace sr {

/*
 * The last stop: a red screen in both framebuffers with the message, also on the TTY and in g_srStopMessage. Raw
 * GP0 words, so it works whatever the frame was doing: fill (GP0 02h ignores the drawing area), then the drawing
 * area and offset of each buffer in turn and the text through the font's immediate path.
 */
void stop(const char *message) {
    g_srStopMessage = message;
    printf("SONICR STOP: %s\n", message);
    /* WP-HW1: the CD counters (platform/cdstat.h) under the message, so a photo of a console's stop is evidence */
    static char cdA[48], cdB[48];
    sr_cdStatLines(cdA, cdB, sizeof(cdA));
    printf("SONICR STOP: %s\nSONICR STOP: %s\n", cdA, cdB);
    psyqo::GPU &gpu = g_app.gpu();
    gpu.waitChainIdle();
    gpu.waitReady();
    for (int buf = 0; buf < 2; buf++) {
        const uint32_t y = buf * 256u;
        psyqo::Hardware::GPU::Data = 0x02000090u; /* fill, colour BGR = 000090 (dark red) */
        psyqo::Hardware::GPU::Data = (y << 16) | 0u;
        psyqo::Hardware::GPU::Data = (240u << 16) | 320u;
        psyqo::Hardware::GPU::Data = 0xe3000000u | (y << 10);                 /* drawing area top-left */
        psyqo::Hardware::GPU::Data = 0xe4000000u | ((y + 239u) << 10) | 319u; /* bottom-right */
        psyqo::Hardware::GPU::Data = 0xe5000000u | (y << 11);                 /* drawing offset */
        g_app.m_font.print(gpu, "The game has stopped.", {{.x = 24, .y = 96}}, {{.r = 0xff, .g = 0xff, .b = 0xff}});
        g_app.m_font.print(gpu, message, {{.x = 24, .y = 120}}, {{.r = 0xff, .g = 0xff, .b = 0xff}});
        g_app.m_font.print(gpu, cdA, {{.x = 8, .y = 160}}, {{.r = 0xff, .g = 0xd0, .b = 0x80}});
        g_app.m_font.print(gpu, cdB, {{.x = 8, .y = 176}}, {{.r = 0xff, .g = 0xd0, .b = 0x80}});
    }
    for (;;) gpu.pumpCallbacks();
}

}  // namespace sr

/* The application runs on its own .bss stack, out of the heap's way (platform/stack.hh). */
int main() {
    PS1StackPaint();
    return PS1RunOnStack(appMain, g_ps1Stack + PS1_STACK_BYTES / 4);
}
