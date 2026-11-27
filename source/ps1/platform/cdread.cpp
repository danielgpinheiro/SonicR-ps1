/*
 * P16 WP3.5: the port's own sector read.
 *
 * psyqo's read action (cdrom-device-readsectors.cpp) aborts on a Complete before its own Pause ("got CDROM complete
 * in wrong state"). The stock PCSX-Redux app (before its October 2026 CD rewrite) posts a response that arrives while
 * another one is queued (upstream fix 7d3bf4bd0 "a CD response queued behind an older one is not posted"), so the play
 * our music's Pause leaves armed lands inside the next read's SETLOC interrupt and is served to the read in state
 * SETMODE; platform/irq_guard.cpp runs at interrupt entry only and cannot see it (P12b "PCSX-Redux runs"). A console
 * and DuckStation never send that Complete.
 *
 * This is psyqo's action, copied, with the one change: a Complete in the read's early states is dropped and counted
 * (g_ps1CdReadStray) instead of aborting; the read's own Complete, in PAUSE_ACK, is untouched. The rest - commands,
 * the DMA of each sector, the Pause at the end, the dataReady handling - is psyqo's, verbatim.
 */
#include <EASTL/atomic.h>

#include <common/hardware/dma.h>
#include <psyqo/cdrom-device.hh>
#include <psyqo/hardware/cdrom.hh>
#include <psyqo/hardware/sbus.hh>
#include <psyqo/kernel.hh>
#include <psyqo/msf.hh>

#include "platform/cdread.hh"

extern psyqo::CDRomDevice *g_ps1CDRom; /* main.cpp */

volatile uint32_t g_ps1CdReadStray;

namespace {

enum class SrReadState : uint8_t {
    IDLE,
    SETLOC,
    SETMODE,
    READ,
    READ_ACK,
    PAUSE,
    PAUSE_ACK,
};

class SrReadAction : public psyqo::CDRomDevice::Action<SrReadState> {
  public:
    SrReadAction() : Action("SrReadAction") {}
    void start(psyqo::CDRomDevice *device, uint32_t sector, uint32_t count, void *buffer,
               eastl::function<void(bool)> &&callback) {
        psyqo::Kernel::assert(device->isIdle(), "sr_cdReadSectors called while another action is in progress");
        registerMe(device);
        setCallback(eastl::move(callback));
        setState(SrReadState::SETLOC);
        m_count = count;
        m_ptr = reinterpret_cast<uint8_t *>(buffer);
        m_mode = device->isDoubleSpeed() ? 0x80 : 0;
        eastl::atomic_signal_fence(eastl::memory_order_release);
        psyqo::MSF msf(sector + 150);
        uint8_t bcd[3];
        msf.toBCD(bcd);
        psyqo::Hardware::CDRom::Command.send(psyqo::Hardware::CDRom::CDL::SETLOC, bcd[0], bcd[1], bcd[2]);
    }
    bool dataReady(const psyqo::CDRomDevice::Response &) override {
        // A sector can land behind the Pause when the last interrupt was served late.
        if (getState() == SrReadState::PAUSE || getState() == SrReadState::PAUSE_ACK) {
            psyqo::Hardware::CDRom::Ctrl.throwAway();
            psyqo::Hardware::CDRom::DataRequest = 0;
            psyqo::Hardware::CDRom::InterruptControl.throwAway();
            return false;
        }
        psyqo::Kernel::assert(getState() == SrReadState::READ_ACK, "SrReadAction got CDROM dataReady in wrong state");
        psyqo::Hardware::CDRom::Ctrl.throwAway();
        psyqo::Hardware::CDRom::DataRequest = 0;
        psyqo::Hardware::CDRom::InterruptControl.throwAway();
        psyqo::Hardware::CDRom::DataRequest = 0x80;
        psyqo::Hardware::SBus::Dev5Ctrl = 0x20943;
        psyqo::Hardware::SBus::ComCtrl = 0x132c;
        DMA_CTRL[DMA_CDROM].MADR = reinterpret_cast<uintptr_t>(m_ptr);
        DMA_CTRL[DMA_CDROM].BCR = 512 | 0x10000;
        psyqo::Kernel::dmaReleaseBarrier();
        DMA_CTRL[DMA_CDROM].CHCR = 0x11000000;
        m_ptr += 2048;
        if (--m_count == 0) {
            setState(SrReadState::PAUSE);
            psyqo::Hardware::CDRom::Command.send(psyqo::Hardware::CDRom::CDL::PAUSE);
        }
        eastl::atomic_signal_fence(eastl::memory_order_release);
        return false;
    }
    bool complete(const psyqo::CDRomDevice::Response &) override {
        // P16 WP3.5: the old PCSX-Redux model's stray, before the read's own Pause. Dropped: the read's sectors
        // still come and its Pause's Complete, in PAUSE_ACK, finishes it.
        if (getState() != SrReadState::PAUSE_ACK) {
            g_ps1CdReadStray = g_ps1CdReadStray + 1;
            return false;
        }
        setSuccess(true);
        return true;
    }
    bool acknowledge(const psyqo::CDRomDevice::Response &) override {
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
            default:
                psyqo::Kernel::abort("SrReadAction got CDROM acknowledge in wrong state");
                break;
        }
        return false;
    }

  private:
    uint32_t m_count = 0;
    uint8_t *m_ptr = nullptr;
    uint8_t m_mode = 0x80;
};

SrReadAction s_read;

}  // namespace

void sr_cdReadSectors(uint32_t lba, uint32_t count, void *dst, eastl::function<void(bool)> &&callback) {
    psyqo::Kernel::assert(g_ps1CDRom && g_ps1CDRom->isIdle(), "sr_cdReadSectors called with a pending action");
    s_read.start(g_ps1CDRom, lba, count, dst, eastl::move(callback));
}
