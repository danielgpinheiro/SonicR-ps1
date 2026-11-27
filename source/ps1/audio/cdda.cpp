/*
 * The soundtrack as CD audio (P10 WP3; audio/sr_sound.h, docs/ps1/music-map.md).
 *
 * The game's music stays logical: its clock and "is it playing" are the mixer stand-in's (oracle/sdl_fake.c), so the
 * traces keep the oracle's. This file only makes the drive follow it: Mix_PlayMusic plays track N (CDDA.TOC: its
 * exact start and length, written by tools/ps1/mkdisc.sh), Mix_HaltMusic stops it, a looping track starts again at
 * its end (the drive's AutoPause ends the play: psyqo calls the play's callback a second time).
 *
 * The drive does one thing at a time, and the game's files come from it too. A read stops the music first and
 * remembers where it was (the play's start sector + the vertical blanks since, 75 sectors a second); the music
 * comes back there when no read has come for kIdleFrames, or at the DC port's load brackets (PauseCD / ResumeCD,
 * which hold it across a whole load). A position past the track's end means it ended meanwhile: a loop starts
 * again, a once-only track stays finished, as the DC port's ResumeCD.
 *
 * Everything runs in the main context (psyqo's callbacks and the scene's sr_cdaFrame) or on the game's fiber, which
 * only runs between frames: no lock is needed. The fiber waits through sr_consoleFileWait, never a psyqo wait.
 */
#include <EASTL/atomic.h>
#include <psyqo/cdrom-device.hh>
#include <psyqo/hardware/cdrom.hh>
#include <psyqo/gpu.hh>
#include <psyqo/msf.hh>

#include "audio/spu.hh"
#include "audio/sr_sound.h"
#include "game/sr_console.h"
#include "srbuild.h"

extern psyqo::GPU *g_ps1GPU;          /* main.cpp */
extern psyqo::CDRomDevice *g_ps1CDRom; /* main.cpp */

#if SR_TEST
/* plays started, plays failed, loops (a looping track's end), once-only ends, stops for an unbracketed read, stops for
 * a hold (PauseCD), longest start (vertical blanks from the play command to the drive playing), the last start */
volatile uint32_t g_srCda[8];
/* P16 WP3.5: what the settle after a music Pause drained, and its cost in vertical blanks */
volatile uint32_t g_ps1CdSettleDrains, g_ps1CdSettleVb;
/* the first 64 play commands: track << 24 | sectors from the track's start << 8 (16 bits) | 1 when a resume */
volatile uint32_t g_srCdaLog[64], g_srCdaLogN;
volatile uint8_t g_srCdaStart[64];       /* each logged play's start, vertical blanks */
volatile uint32_t g_srCdaAt[64];         /* each logged play's command, live vertical blank (tools/ps1/sndcheck.py) */
volatile uint32_t g_srCdaStop[64];       /* each logged play's end: the pause command or the drive's end, vertical blank */
volatile uint32_t g_srCdaReadLba[8];     /* the first reads that stopped the music outside a hold: their sector */
#endif

namespace {

constexpr uint32_t kIdleFrames = 4, kArmFrames = 8;
/* P16 WP3.5, settleDrive: one quiet vertical blank after the last response at most, three in all */
constexpr uint32_t kSettleQuietVb = 1, kSettleMaxVb = 3;
enum Phys : uint8_t { kIdle, kStarting, kPlaying, kStopping, kMode };

/* Setmode (psx-spx: command 0Eh -> INT3): the drive at audio speed (normal speed, AutoPause) while it waits, so a
 * play needs only its seek: from double speed the change took ~45 vertical blanks of the ~65 a play took after a
 * load (DuckStation). The next read sets double speed again (psyqo's read sets its mode). */
enum class ModeState : uint8_t { IDLE, MODE };
class ModeAction : public psyqo::CDRomDevice::Action<ModeState> {
  public:
    ModeAction() : Action("SrSetmode") {}
    void start(psyqo::CDRomDevice *device, uint8_t mode, eastl::function<void(bool)> &&callback) {
        registerMe(device);
        setCallback(eastl::move(callback));
        setState(ModeState::MODE);
        eastl::atomic_signal_fence(eastl::memory_order_release);
        psyqo::Hardware::CDRom::Command.send(psyqo::Hardware::CDRom::CDL::SETMODE, mode);
    }
    bool acknowledge(const psyqo::CDRomDevice::Response &) override {
        setSuccess(true);
        return true;
    }
};
ModeAction s_mode;
bool s_armed;

struct Toc {
    uint32_t lba, sectors;
};
Toc s_toc[22];
bool s_tocRead;
volatile uint8_t s_phys = kIdle;
uint8_t s_track, s_loop, s_done, s_hold, s_reading, s_stopAfterStart, s_resume;
uint32_t s_pos, s_playLba, s_playVb, s_cmdVb, s_lastReadVb;

inline uint32_t now() { return g_ps1GPU->getLiveFrameCount(); }

void stopPhys() {
    if (s_phys == kStarting) {
        s_stopAfterStart = 1;
        return;
    }
    if (s_phys != kPlaying) return;
    s_pos = s_playLba + (now() - s_playVb) * 5 / 4; /* 75 sectors a second at 60 vertical blanks */
    s_phys = kStopping;
#if SR_TEST
    if (g_srCdaLogN && g_srCdaLogN <= 64) g_srCdaStop[g_srCdaLogN - 1] = now();
#endif
    g_ps1CDRom->pauseCDDA();
}

void onPlay(bool ok) {
    if (s_phys == kStarting) {
        if (!ok) {
            s_phys = kIdle;
#if SR_TEST
            g_srCda[1]++;
#endif
            return;
        }
        s_phys = kPlaying;
        s_playVb = now();
#if SR_TEST
        g_srCda[0]++;
        g_srCda[7] = s_playVb - s_cmdVb;
        if (g_srCdaLogN && g_srCdaLogN <= 64) g_srCdaStart[g_srCdaLogN - 1] = (uint8_t)(g_srCda[7] > 255 ? 255 : g_srCda[7]);
        if (g_srCda[7] > g_srCda[6]) g_srCda[6] = g_srCda[7];
#endif
        if (s_stopAfterStart) {
            s_stopAfterStart = 0;
            stopPhys();
        }
        return;
    }
    const bool ours = s_phys == kStopping;
    s_phys = kIdle;
#if SR_TEST
    if (!ours && g_srCdaLogN && g_srCdaLogN <= 64) g_srCdaStop[g_srCdaLogN - 1] = now();
#endif
    if (!ours && s_track) { /* the drive reached the track's end */
        if (s_loop) {
            s_pos = s_toc[s_track].lba;
            s_resume = 0;
        } else {
            s_done = 1;
        }
#if SR_TEST
        g_srCda[s_loop ? 2 : 3]++;
#endif
    }
}

void kick() {
    if (!s_track || s_done || s_hold || s_reading || s_phys != kIdle || !g_ps1CDRom->isIdle()) return;
    if (s_lastReadVb && now() - s_lastReadVb < kIdleFrames) return;
    const Toc &t = s_toc[s_track];
    if (!t.sectors) return;
    if (s_pos + 38 >= t.lba + t.sectors) { /* ended while stopped (half a second left: not worth a seek) */
        if (!s_loop) {
            s_done = 1;
            return;
        }
        s_pos = t.lba;
        s_resume = 0;
    }
#if SR_TEST
    if (g_srCdaLogN < 64) {
        g_srCdaLog[g_srCdaLogN] = (uint32_t)s_track << 24 | ((s_pos - t.lba) & 0xffff) << 8 | s_resume;
        g_srCdaAt[g_srCdaLogN] = now();
    }
    g_srCdaLogN = g_srCdaLogN + 1;
#endif
    s_phys = kStarting;
    s_playLba = s_pos;
    s_cmdVb = now();
    g_ps1CDRom->playCDDATrack(psyqo::MSF(s_pos + 150), onPlay);
}

void readToc() {
    if (s_tocRead) return;
    s_tocRead = true;
    /* a disc without music has none: every track then has no sectors and nothing plays */
    if (sr_sndReadFile("CDDA.TOC", s_toc, sizeof(s_toc)) != (long)sizeof(s_toc)) __builtin_memset(s_toc, 0, sizeof(s_toc));
}

}  // namespace

extern "C" void sr_cdaPlay(int track, int loop) {
    readToc();
    stopPhys();
    s_track = track >= 2 && track <= 21 ? (uint8_t)track : 0;
    s_loop = loop ? 1 : 0;
    s_done = 0;
    s_resume = 0;
    s_pos = s_toc[s_track].lba;
    kick();
}

extern "C" void sr_cdaHalt(void) {
    s_track = 0;
    stopPhys();
}

extern "C" void sr_cdaVolume(int volume) {
    if (volume < 0) return;
    const uint32_t v = (uint32_t)(volume > 128 ? 128 : volume) * 0x7fff / 128;
    PS1SpuSetCdVolume((uint16_t)v, (uint16_t)v);
}

/* P16 WP3.5: PCSX-Redux before its October 2026 CD rewrite posts a response that arrives while another is queued
 * (upstream fix 7d3bf4bd0 "a CD response queued behind an older one is not posted"). The play our Pause leaves armed
 * then lands inside the next read's SETLOC/SETMODE interrupt, where psyqo's loop serves it to the read action in a
 * state that aborts - platform/irq_guard.cpp runs at interrupt entry only and cannot see it. While the drive has no
 * action registered, let it land and drain it: a Getstat round trip and a bounded quiet wait, the responses acked
 * here or by the guard's idle branch (an unmasked CD interrupt reaches it). A console and DuckStation present the
 * Getstat's own acknowledge and nothing else. */
static void settleDrive() {
    using namespace psyqo::Hardware;
    if (!g_ps1CDRom || !g_ps1CDRom->isIdle()) return;
    CDRom::Command.send(CDRom::CDL::NOP);
    const uint32_t start = now();
    uint32_t last = start;
    for (;;) {
        const uint8_t cause = CDRom::Cause;
        if (cause & 7) {
            CDRom::Cause = 7;
            while (CDRom::Ctrl.access() & 0x20) CDRom::Response.throwAway();
            if (cause & 0x18) CDRom::Cause = 0x18;
            last = now();
#if SR_TEST
            g_ps1CdSettleDrains = g_ps1CdSettleDrains + 1;
#endif
        } else if (cause & 0x18) {
            CDRom::Cause = 0x18;
        }
        const uint32_t t = now();
        if (t - last >= kSettleQuietVb || t - start >= kSettleMaxVb) break;
    }
#if SR_TEST
    g_ps1CdSettleVb = g_ps1CdSettleVb + (now() - start);
#endif
}

/* game/cdfile.cpp, on the fiber, around each sector read */
extern "C" void sr_cdaBeforeRead(uint32_t lba) {
    (void)lba;
    s_reading = 1;
    s_armed = false;
    if (s_phys != kIdle) {
#if SR_TEST
        /* music the game still wants, outside a hold (a halted track whose pause is still completing is not) */
        if (s_track && !s_done && !s_hold) {
            if (g_srCda[4] < 8) g_srCdaReadLba[g_srCda[4]] = lba;
            g_srCda[4]++;
        }
#endif
        stopPhys();
        while (s_phys != kIdle) sr_consoleFileWait();
        s_resume = 1;
        settleDrive(); /* P16 WP3.5: the Pause's armed play response, before it can meet the read */
    }
}

extern "C" void sr_cdaAfterRead(void) {
    s_reading = 0;
    s_lastReadVb = now();
    if (!s_lastReadVb) s_lastReadVb = 1;
}

/* the scene, once a frame */
extern "C" void sr_cdaFrame(void) {
    kick();
    /* only once the game has music (its first Mix_PlayMusic): before that the boot reads the disc's directories
     * through psyqo's ISO parser, outside game/cdfile.cpp */
    if (!s_tocRead || s_armed || s_hold || s_phys != kIdle || s_reading || !g_ps1CDRom->isIdle()) return;
    if (s_lastReadVb && now() - s_lastReadVb < kArmFrames) return;
    s_phys = kMode;
    s_mode.start(g_ps1CDRom, 0x02, [](bool) {
        s_phys = kIdle;
        s_armed = true;
        kick();
    });
}

/* The DC port's brackets around loads (shared code, SONICR_DC || SONICR_PS1_CONSOLE): hold the music for the whole
 * load instead of stopping and restarting it between its files. */
extern "C" void PauseCD(void) {
    s_hold = 1;
    if (s_phys != kIdle) {
#if SR_TEST
        g_srCda[5]++;
#endif
        stopPhys();
        s_resume = 1;
    }
}

extern "C" void ResumeCD(void) {
    s_hold = 0;
    kick();
}

extern "C" int RunningFromSlowMedia(void) { return 1; }

extern "C" int sr_cdaHoldPush(void) {
    const int held = s_hold;
    PauseCD();
    return held;
}

extern "C" void sr_cdaHoldPop(int held) {
    if (!held) ResumeCD();
}
