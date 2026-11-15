/*
 * Sonic R -> PlayStation, P03 skeleton (PS1/docs/ports/sonic-r/execution/p03-psyqo-skeleton-and-harness.md).
 *
 * No game code yet. Boot: build stamp, arenas, then TEST.BIN read from the disc twice (the second time after a long
 * seek) and checked against the CRC tools/ps1/mkdisc.sh baked in. The demo scene (demo.cpp) then runs at the game's
 * 30 Hz. Everything the headless runner checks is in RAM words (g_sr*): printf from frame() is lost under psyqo, so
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
#include "platform/arena.hh"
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
volatile uint32_t g_srPad = 0; /* pad 1: bit n = psyqo AdvancedPad::Button n pressed; bit 31 = connected */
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

uint32_t crc32(const uint8_t *data, uint32_t size) {
    uint32_t crc = 0xffffffffu;
    for (uint32_t i = 0; i < size; i++) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; bit++) crc = (crc >> 1) ^ (0xedb88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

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
    g_ps1GPU = &gpu();
    g_ps1CDRom = &m_cdrom;
    PS1IrqGuardInstall();
    sr::arenaInit();
}

void SrApp::createScene() {
    m_font.uploadSystemFont(gpu());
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

    uint8_t *const buffer = sr::g_arena[sr::kArCourse].allocOrStop(kTestBytes, "course arena: TEST.BIN");
    int tries = 0;
    while (!co_await m_cdrom.reset() && ++tries < 10) co_await gpu().delay(1_s);
    while (!co_await m_iso.initialize() && ++tries < 10) co_await gpu().delay(1_s);
    psyqo::ISO9660Parser::DirEntry entry, pad;
    /* mkpsxiso writes ISO9660 level-1 names with the ";1" version (the parser compares raw names). */
    const bool found = tries < 10 && co_await m_iso.getDirentry("TEST.BIN;1", &entry) &&
                       entry.type == psyqo::ISO9660Parser::DirEntry::FILE && entry.size == kTestBytes;
    bool ok1 = false, ok2 = false;
    if (!found) {
        printf("SONICR CD: TEST.BIN missing (tries %d)\n", tries);
    } else {
        ok1 = m_cdrom.readSectorsBlocking(entry.LBA, kTestBytes / 2048, buffer, gpu());
        const uint32_t crc = ok1 ? crc32(buffer, kTestBytes) : 0;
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
                  crc32(buffer, kTestBytes) == SR_TEST_CRC;
            printf("SONICR CD: seek to LBA %u and back: %s\n", (unsigned)far, ok2 ? "OK" : "BAD");
        } else {
            printf("SONICR CD: PAD.BIN missing\n");
        }
    }
    sr::g_arena[sr::kArCourse].reset();
    test(sr::kTestCdCrc, ok1);
    test(sr::kTestCdSeek, ok2);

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
    }
    for (;;) gpu.pumpCallbacks();
}

}  // namespace sr

/* The application runs on its own .bss stack, out of the heap's way (platform/stack.hh). */
int main() {
    PS1StackPaint();
    return PS1RunOnStack(appMain, g_ps1Stack + PS1_STACK_BYTES / 4);
}
