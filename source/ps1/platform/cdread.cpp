/*
 * The port's own sector read (P16 WP3.5, then WP-HW1 / plan D69 for real consoles).
 *
 * It began as psyqo's read action (cdrom-device-readsectors.cpp), copied so that a Complete before the read's own
 * Pause could be dropped: the stock PCSX-Redux app (before its October 2026 CD rewrite) serves a play interrupt our
 * music's Pause left armed to the next read (upstream fix 7d3bf4bd0). A console and DuckStation never send it.
 *
 * WP-HW1: a real drive does not queue sectors (psx-spx cdromdrive.md "Incoming Data / Buffer Overrun Timings",
 * "Sector Buffer"). A data ready served more than one sector period late is followed by the newest sector, the ones
 * between are skipped without any error. psyqo's action stores whatever comes next, so a late interrupt shifted the
 * file and the pack CRCs failed on the console (user report 2026-12-09: CD-R at every burn speed and the PSIO), while
 * the emulators, which queue every sector, never showed it. So the read now checks each sector:
 *   - mode 0xA0 (double speed, 924h-byte sectors): the 4-byte header (BCD minute, second, frame, mode) and the 8-byte
 *     subheader come first; 3 words go by DMA to s_hdr, the sector's MSF is compared with the expected one;
 *   - the expected sector: its 2048 data bytes go by DMA to the destination (the 280-byte EDC/ECC tail stays in the
 *     FIFO; the next Data Request = 0 clears it, as psyqo's late-sector path relies on);
 *   - an earlier one is dropped; a later one (a skip) pauses the drive and seeks the expected sector again
 *     (RESEEK -> RESEEK_ACK -> SETLOC ...), the destination untouched; at most kMaxReseeks per run, then it fails and
 *     game/cdfile.cpp's retry takes over;
 *   - psx-spx: after BFRD wait for DRQSTS before reading RDDATA (bounded: a missing flag is counted, not waited on).
 * And it can be aborted (docs/ports/rsdk-common/40): when the drive stays silent, game/cdfile.cpp calls sr_cdReadAbort,
 * which sends a Pause; the next response of any kind ends the run with success false; the Pause's late Complete is
 * drained by platform/irq_guard.cpp (no action registered).
 */
#include <EASTL/atomic.h>

#include <common/hardware/dma.h>
#include <psyqo/cdrom-device.hh>
#include <psyqo/hardware/cdrom.hh>
#include <psyqo/hardware/sbus.hh>
#include <psyqo/kernel.hh>
#include <psyqo/msf.hh>
#include <psyqo/xprintf.h>

#include "platform/cdread.hh"
#include "platform/cdstat.h"
#include "platform/irq_guard.hh"
#include "srbuild.h"

extern psyqo::CDRomDevice *g_ps1CDRom; /* main.cpp */

volatile uint32_t g_ps1CdReadStray;
extern "C" {
volatile uint32_t g_srCdStat[SRCD_N];
#if SR_TEST
/* test hooks (tools/ps1/ps1_trace.sh SR_CD_TEST): the next N data readies are treated as skips (the re-seek path) /
 * wait about 3 sector periods in the handler before the Data Request (a late interrupt) / acknowledges swallowed (a
 * silent drive: the abort path) */
volatile uint32_t g_srCdTestSkip, g_srCdTestStall, g_srCdTestDrop;
/* game/testmode.c (SRTEST/CDTEST.TXT): arm one of them at every g_srCdTestEvery-th run ('S', 'L', 'D') */
volatile uint32_t g_srCdTestKind, g_srCdTestEvery;
volatile uint32_t g_srCdTestNoCheck; /* 'l': the header ignored, as the read before WP-HW1 (the proof run) */
#endif
}

namespace {

constexpr uint32_t kMaxReseeks = 16, kMaxBehind = 64;
constexpr uint16_t kLateLines = 160; /* 1.5 sector periods at double speed (150 sectors/s, 15,734 lines/s) */

enum class SrReadState : uint8_t {
    IDLE,
    SETLOC,
    SETMODE,
    READ,
    READ_ACK,
    PAUSE,
    PAUSE_ACK,
    RESEEK,     /* a skip: the Pause sent, its acknowledge awaited (after PAUSE_ACK: irq_guard's stray filter is 1..4) */
    RESEEK_ACK, /* its Complete awaited, then Setloc at the expected sector */
};

/* root counter 1 (horizontal blanks): a single read can be wrong on hardware, read until two agree */
inline uint16_t lines()
{
    volatile uint16_t *const c = reinterpret_cast<volatile uint16_t *>(0xbf801110u);
    uint16_t a, b;
    do {
        a = *c;
        b = *c;
    } while (a != b);
    return a;
}

inline void bump(int i) { g_srCdStat[i] = g_srCdStat[i] + 1; }

inline uint32_t bcd(uint8_t v) { return (v >> 4) * 10u + (v & 15u); }

uint32_t s_hdr[3]; /* the sector's header and subheader */

/* a burst DMA out of the data FIFO, waited for (the CPU stops at its next RAM read anyway) */
void fifoDma(void *dst, uint32_t words)
{
    DMA_CTRL[DMA_CDROM].MADR = reinterpret_cast<uintptr_t>(dst);
    DMA_CTRL[DMA_CDROM].BCR = words | 0x10000;
    psyqo::Kernel::dmaReleaseBarrier();
    DMA_CTRL[DMA_CDROM].CHCR = 0x11000000;
    while (DMA_CTRL[DMA_CDROM].CHCR & 0x01000000) {
    }
    psyqo::Kernel::dmaAcquireBarrier();
}

void sendSetloc(uint32_t lba)
{
    psyqo::MSF msf(lba + 150);
    uint8_t b[3];
    msf.toBCD(b);
    psyqo::Hardware::CDRom::Command.send(psyqo::Hardware::CDRom::CDL::SETLOC, b[0], b[1], b[2]);
}

class SrReadAction : public psyqo::CDRomDevice::Action<SrReadState> {
  public:
    SrReadAction() : Action("SrReadAction") {}
    void start(psyqo::CDRomDevice *device, uint32_t sector, uint32_t count, void *buffer,
               eastl::function<void(bool)> &&callback) {
        psyqo::Kernel::assert(device->isIdle(), "sr_cdReadSectors called while another action is in progress");
        registerMe(device);
        setCallback(eastl::move(callback));
        setState(SrReadState::SETLOC);
        m_lba = sector;
        m_count = count;
        m_ptr = reinterpret_cast<uint8_t *>(buffer);
        m_mode = device->isDoubleSpeed() ? 0xa0 : 0x20;
        m_reseeks = 0;
        m_behind = 0;
        m_fail = false;
        m_abort = false;
        m_timed = false;
        m_active = true;
        bump(SRCD_READS);
#if SR_TEST
        if (g_srCdTestKind && g_srCdTestEvery && g_srCdStat[SRCD_READS] % g_srCdTestEvery == 0) {
            if (g_srCdTestKind == 'S') g_srCdTestSkip = 1;
            if (g_srCdTestKind == 'L' && count > 2) g_srCdTestStall = 1;
            if (g_srCdTestKind == 'D') g_srCdTestDrop = 1;
        }
#endif
        eastl::atomic_signal_fence(eastl::memory_order_release);
        sendSetloc(m_lba);
    }
    /* main context: the drive stayed silent. A Pause always answers (INT3, or INT5 when it cannot); whatever comes
     * next ends the run with success false. */
    void abort() {
        psyqo::Kernel::fastEnterCriticalSection();
        if (m_active) {
            m_abort = true;
            bump(SRCD_ABORTS);
            psyqo::Hardware::CDRom::Command.send(psyqo::Hardware::CDRom::CDL::PAUSE);
        }
        psyqo::Kernel::fastLeaveCriticalSection();
    }
    bool dataReady(const psyqo::CDRomDevice::Response &) override {
        using namespace psyqo::Hardware;
        if (m_abort || getState() != SrReadState::READ_ACK) {
            /* a sector behind a Pause (ours, a re-seek's, an abort's) or out of turn: not ours, leave it */
            CDRom::Ctrl.throwAway();
            CDRom::DataRequest = 0;
            CDRom::InterruptControl.throwAway();
            if (m_abort) return finish(false);
            if (getState() != SrReadState::PAUSE && getState() != SrReadState::PAUSE_ACK &&
                getState() != SrReadState::RESEEK && getState() != SrReadState::RESEEK_ACK)
                bump(SRCD_ODD);
            return false;
        }
        /* the gap since the previous data ready of this run (the first one waits for the seek: not counted) */
        const uint16_t t = lines();
        if (m_timed) {
            const uint16_t gap = (uint16_t)(t - m_last);
            if (gap > kLateLines) bump(SRCD_LATE);
            if (gap > g_srCdStat[SRCD_GAPMAX]) g_srCdStat[SRCD_GAPMAX] = gap;
        }
#if SR_TEST
        if (g_srCdTestStall && m_timed) { /* the second data ready on: the first one's gap is the seek */
            g_srCdTestStall = g_srCdTestStall - 1;
            const uint16_t s = lines();
            while ((uint16_t)(lines() - s) < 330) {
            }
        }
#endif
        m_last = t;
        m_timed = true;
        CDRom::Ctrl.throwAway();
        CDRom::DataRequest = 0;
        CDRom::InterruptControl.throwAway();
        CDRom::DataRequest = 0x80;
        SBus::Dev5Ctrl = 0x20943;
        SBus::ComCtrl = 0x132c;
        /* psx-spx RDDATA: after BFRD, wait until DRQSTS (index/status bit 6) is set */
        unsigned n = 4096;
        while (!(CDRom::Ctrl.access() & 0x40) && --n) {
        }
        if (!n) bump(SRCD_NODRQ);
        fifoDma(s_hdr, 3);
        const uint8_t *h = reinterpret_cast<const uint8_t *>(s_hdr);
        uint32_t got = (bcd(h[0]) * 60u + bcd(h[1])) * 75u + bcd(h[2]) - 150u;
#if SR_TEST
        if (g_srCdTestSkip) {
            g_srCdTestSkip = g_srCdTestSkip - 1;
            got = m_lba + 1;
        }
        if (g_srCdTestNoCheck) got = m_lba;
#endif
        if (got == m_lba) {
            fifoDma(m_ptr, 512);
            CDRom::DataRequest = 0; /* the EDC/ECC tail */
            bump(SRCD_SECTORS);
            m_ptr += 2048;
            m_lba++;
            if (--m_count == 0) {
                setState(SrReadState::PAUSE);
                CDRom::Command.send(CDRom::CDL::PAUSE);
            }
        } else {
            CDRom::DataRequest = 0;
            const bool before = (int32_t)(got - m_lba) < 0;
            bump(before ? SRCD_BEHIND : SRCD_SKIPS);
            if (!before || ++m_behind > kMaxBehind) {
                if (++m_reseeks > kMaxReseeks) m_fail = true;
                m_behind = 0;
                m_timed = false;
                setState(SrReadState::RESEEK);
                CDRom::Command.send(CDRom::CDL::PAUSE);
            }
        }
        eastl::atomic_signal_fence(eastl::memory_order_release);
        return false;
    }
    bool complete(const psyqo::CDRomDevice::Response &) override {
        if (m_abort) return finish(false);
        if (getState() == SrReadState::PAUSE_ACK) return finish(true);
        if (getState() == SrReadState::RESEEK_ACK) {
            if (m_fail) return finish(false);
            bump(SRCD_RESEEKS);
            setState(SrReadState::SETLOC);
            sendSetloc(m_lba);
            return false;
        }
        // P16 WP3.5: the old PCSX-Redux model's stray, before the read's own Pause. Dropped: the read's sectors
        // still come and its Pause's Complete, in PAUSE_ACK, finishes it.
        g_ps1CdReadStray = g_ps1CdReadStray + 1;
        return false;
    }
    bool acknowledge(const psyqo::CDRomDevice::Response &) override {
        if (m_abort) return finish(false);
#if SR_TEST
        if (g_srCdTestDrop) {
            g_srCdTestDrop = g_srCdTestDrop - 1;
            return false;
        }
#endif
        switch (getState()) {
            case SrReadState::SETLOC:
                setState(SrReadState::SETMODE);
                psyqo::Hardware::CDRom::Command.send(psyqo::Hardware::CDRom::CDL::SETMODE, m_mode);
                break;
            case SrReadState::SETMODE:
                setState(SrReadState::READ);
                psyqo::Hardware::CDRom::Command.send(psyqo::Hardware::CDRom::CDL::READN);
                break;
            case SrReadState::READ:
                setState(SrReadState::READ_ACK);
                break;
            case SrReadState::PAUSE:
                setState(SrReadState::PAUSE_ACK);
                break;
            case SrReadState::RESEEK:
                setState(SrReadState::RESEEK_ACK);
                break;
            default:
                bump(SRCD_ODD);
                break;
        }
        return false;
    }
    /* DataEnd during a read (a drive's late end of the music's play): psyqo's base aborts on it; ignored */
    bool end(const psyqo::CDRomDevice::Response &) override {
        bump(SRCD_ENDS);
        if (m_abort) return finish(false);
        return false;
    }
    /* psyqo ends the run on a drive error (INT5) itself: the callback then sees false */
    bool ended() {
        const bool was = m_active;
        m_active = false;
        return was;
    }

  private:
    bool finish(bool ok) {
        m_abort = false;
        m_active = false;
        if (!ok) bump(SRCD_FAILS);
        setSuccess(ok);
        return true;
    }
    uint32_t m_lba = 0, m_count = 0, m_reseeks = 0, m_behind = 0;
    uint8_t *m_ptr = nullptr;
    uint8_t m_mode = 0xa0;
    uint16_t m_last = 0;
    volatile bool m_abort = false, m_active = false;
    bool m_fail = false, m_timed = false;
};

SrReadAction s_read;

}  // namespace

namespace {

eastl::function<void(bool)> s_done; /* the caller's callback (kept here: a capturing wrapper would allocate) */

}  // namespace

void sr_cdReadSectors(uint32_t lba, uint32_t count, void *dst, eastl::function<void(bool)> &&callback) {
    psyqo::Kernel::assert(g_ps1CDRom && g_ps1CDRom->isIdle(), "sr_cdReadSectors called with a pending action");
    s_done = eastl::move(callback);
    s_read.start(g_ps1CDRom, lba, count, dst, [](bool ok) {
        /* still active: psyqo ended the run on a drive error (INT5) without the action's own finish() */
        if (s_read.ended() && !ok) bump(SRCD_FAILS);
        auto cb = eastl::move(s_done);
        s_done = nullptr;
        cb(ok);
    });
}

void sr_cdReadAbort() { s_read.abort(); }

/* the stop screen's two lines (main.cpp sr::stop): reads / sectors / skips / re-seeks / sectors behind / failed runs /
 * aborts; the largest gap (lines) / late data readies / no DRQ / DataEnds / out of turn / packs read again / CD audio
 * waits / lost edges kicked / strays / orphans */
extern "C" void sr_cdStatLines(char *a, char *b, unsigned size)
{
    const volatile uint32_t *c = g_srCdStat;
    snprintf(a, size, "CD r%u s%u k%u q%u b%u f%u a%u", (unsigned)c[SRCD_READS], (unsigned)c[SRCD_SECTORS],
             (unsigned)c[SRCD_SKIPS], (unsigned)c[SRCD_RESEEKS], (unsigned)c[SRCD_BEHIND], (unsigned)c[SRCD_FAILS],
             (unsigned)c[SRCD_ABORTS]);
    snprintf(b, size, "g%u l%u d%u e%u o%u p%u w%u i%u/%u/%u", (unsigned)c[SRCD_GAPMAX], (unsigned)c[SRCD_LATE],
             (unsigned)c[SRCD_NODRQ], (unsigned)c[SRCD_ENDS], (unsigned)c[SRCD_ODD], (unsigned)c[SRCD_PACKRETRY],
             (unsigned)c[SRCD_AUDIOWAIT], (unsigned)g_ps1CdIrqKicks, (unsigned)g_ps1CdIrqStray2,
             (unsigned)g_ps1CdIrqOrphans);
}
