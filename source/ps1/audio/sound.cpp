/*
 * The game's sound slots on the SPU (P10 WP2; audio/sr_sound.h, docs/ps1/sfx-banks.md).
 *
 *   - The effects bank SFX.BNK (srconv sound) is uploaded once, from the game's InitDirectSound (its
 *     Mix_AllocateChannels call), to SR_SND_BANK_ADDR; gen/srsound.h says where each slot's sample is.
 *   - A slot plays on one of voices 0..22; voice 23 is the replay commentary's (D35). Playing a slot again re-keys
 *     its voice (DirectSound: a buffer restarts). Otherwise a free voice: no owner, or a one-shot whose envelope is
 *     0 (the sample's end block released it; keyed at least a frame ago). Otherwise the oldest one-shot is taken.
 *     A loop is never taken; with every voice a loop the play is dropped and counted.
 *   - Pitch: the stored rate at 0x1000 = 44.1 kHz; a pitched voice (sfx_sdl.c SFX_PlayVoice) plays at freq / 22050
 *     of normal, as the PC port's resampler (SFX_BASE_RATE).
 *   - Volume: the PC port's values as they reach the mixer (Mix_Volume 0..128, a voice's gain 0..256), linear like
 *     the SPU's; pan as Mix_SetPanning's L / R (the game never pans: the original's pan call is a ret).
 *   - Key off is deferred to the frame (sr_sndFrame): the game halts a slot and plays it again at once
 *     (SFX_PlayVoice), and a key off and a key on in the same sample period are not safe on the hardware.
 */
#include "audio/sr_sound.h"

#include <psyqo/gpu.hh>

#include <psyqo/alloc.h>
#include <EASTL/atomic.h>
#include <psyqo/cdrom-device.hh>
#include <psyqo/hardware/cdrom.hh>

#include "audio/spu.hh"
#include "pack_core.h"
#include "srbuild.h"
#define SR_SND_DEFINE
#include "gen/srsound.h"

extern "C" {
uint8_t *sr_consoleCourseArena(uint32_t *bytes); /* game/game_glue.cpp */
void sr_courseDrop(void);                        /* game/sr_course.c */
void sr_frontOverlayLost(void);                  /* ui/overlay.c */
}

extern psyqo::GPU *g_ps1GPU;            /* main.cpp */
extern psyqo::CDRomDevice *g_ps1CDRom;  /* main.cpp */
extern "C" void sr_consoleFileWait(void);

#if SR_TEST
/* keys on, most voices busy at a key on, voices taken from a one-shot, plays dropped (every voice a loop), bank bytes
 * uploaded, the bank's CRC-32 read back from SPU RAM, clip loads, clip plays */
volatile uint32_t g_srSnd[8];
volatile uint32_t g_srSndSlotKeys[64]; /* keys on per slot: equal to the sound log's sfx lines per slot */
/* the first 1024 keys on of the run, slot << 24 | live vertical blank (tools/ps1/sndcheck.py renders them against an
 * audio capture; race_course1 has 834) */
volatile uint32_t g_srSndRing[1024], g_srSndRingN;
volatile uint32_t g_srSndClipAt[2]; /* the last clip play: clip + 1, live vertical blank */
#endif

namespace {

/* Demute (psx-spx: command 0Ch -> INT3 only). psyqo's unmute at this nugget pin waits for an INT2 the drive never
 * sends and aborts on the INT3 ("acknowledge() not implemented"); this action ends on the INT3. */
enum class DemuteState : uint8_t { IDLE, DEMUTE };
class DemuteAction : public psyqo::CDRomDevice::Action<DemuteState> {
  public:
    DemuteAction() : Action("SrDemute") {}
    void start(psyqo::CDRomDevice *device, eastl::function<void(bool)> &&callback) {
        registerMe(device);
        setCallback(eastl::move(callback));
        setState(DemuteState::DEMUTE);
        eastl::atomic_signal_fence(eastl::memory_order_release);
        psyqo::Hardware::CDRom::Command.send(psyqo::Hardware::CDRom::CDL::UNMUTE);
    }
    bool acknowledge(const psyqo::CDRomDevice::Response &) override {
        setSuccess(true);
        return true;
    }
};
DemuteAction s_demute;

constexpr int kVoices = 23, kClipVoice = 23;
constexpr uint32_t kNone = 0xff;

/* a slot's state: 10 bytes, set at sr_sndInit (bss, not .data) */
struct Slot {
    uint16_t vol;          /* Mix_Volume, as SPU volume */
    uint16_t gain;         /* a pitched voice's volume */
    uint16_t freq;         /* a pitched voice's rate, Hz (the PC port's 22050 = normal) */
    uint8_t pan;           /* Mix_SetPanning: L (high nibble) / R (low) in 16ths of 15 */
    uint8_t voice;         /* its voice, or kNone */
    uint8_t voiceMode, voiceLoop;
};
struct Voice {
    uint8_t slot, loop;
    uint16_t frame;        /* the live vertical blank of its key on (low half) */
    uint32_t serial;
};
Slot s_slot[64];
Voice s_voice[kVoices];
uint32_t s_serial, s_koffPending;
bool s_ready;
int s_clip = -1;

inline uint32_t frameNow() { return g_ps1GPU ? g_ps1GPU->getLiveFrameCount() : 0; }

uint32_t pitchOf(int slot) {
    const uint32_t base = srSndSlot[slot].pitch;
    return s_slot[slot].voiceMode ? base * s_slot[slot].freq / 22050u : base;
}

void volumes(int slot, uint16_t &l, uint16_t &r) {
    const Slot &s = s_slot[slot];
    const uint32_t v = s.voiceMode ? s.gain : s.vol;
    l = (uint16_t)(v * (s.pan >> 4) / 15u), r = (uint16_t)(v * (s.pan & 15) / 15u);
}

bool busy(int v) {
    const Voice &x = s_voice[v];
    if (x.slot == kNone) return false;
    if (x.loop || x.frame == (uint16_t)frameNow()) return true;
    return PS1SpuVoiceEnvelope(v) != 0;
}

int pick(int slot) {
    const uint8_t own = s_slot[slot].voice;
    if (own != kNone && s_voice[own].slot == slot) return own;
    int oldest = -1;
    for (int v = 0; v < kVoices; v++) {
        if (!busy(v)) return v;
        if (!s_voice[v].loop && (oldest < 0 || s_voice[v].serial < s_voice[oldest].serial)) oldest = v;
    }
#if SR_TEST
    if (oldest >= 0) g_srSnd[2]++;
#endif
    return oldest;
}

void release(int v) {
    Voice &x = s_voice[v];
    if (x.slot != kNone && s_slot[x.slot].voice == v) s_slot[x.slot].voice = kNone;
    x.slot = kNone;
    x.loop = 0;
    s_koffPending |= 1u << v;
}

void bankSink(const void *data, uint32_t n, void *ctx) {
    uint32_t &addr = *static_cast<uint32_t *>(ctx);
    PS1SpuWrite(addr, data, n);
    addr += n;
}

}  // namespace

/* P11 WP7: an effect file's mixer length from the converter's table (gen/srsound.h), by its name after the last
 * separator, any case; -1 when the table lacks it (the caller reads the file as before) */
extern "C" long sr_sndWavLen(const char *path) {
    const char *b = path;
    for (const char *p = path; *p; p++)
        if (*p == '/' || *p == '\\') b = p + 1;
    for (unsigned i = 0; i < SR_SND_WAVS; i++) {
        const char *n = srSndWav[i].name, *q = b;
        for (; *n && *q; n++, q++) {
            const char c = *q >= 'a' && *q <= 'z' ? (char)(*q - 32) : *q;
            if (c != *n) break;
        }
        if (!*n && !*q) return (long)srSndWav[i].alen;
    }
    return -1;
}

extern "C" void sr_sndInit(void) {
    if (s_ready) return;
    for (Slot &s : s_slot) s.vol = s.gain = 0x3fff, s.freq = 22050, s.pan = 0xff, s.voice = kNone;
    for (Voice &x : s_voice) x.slot = kNone;
    PS1SpuInit();
    /* CD audio (audio/cdda.cpp): the drive's mixer straight through, its audio on, the SPU's CD input at full */
    g_ps1CDRom->setVolume(0x80, 0, 0x80, 0);
    volatile bool done = false;
    s_demute.start(g_ps1CDRom, [&done](bool) { done = true; });
    while (!done) sr_consoleFileWait();
    PS1SpuSetCdVolume(0x7fff, 0x7fff);
    uint32_t addr = SR_SND_BANK_ADDR;
    /* P11 WP7: InitDirectSound runs at boot, before any course or the front end's overlay holds the course arena:
     * the bank goes through it in whole pieces (two reads; 30 with 16 KiB pieces: about 2 s of seeks and pauses),
     * then the arena is given back as empty */
    uint32_t room = 0;
    uint8_t *const big = sr_consoleCourseArena(&room);
    const long n = big && room >= 65536 ? sr_sndStreamFileWith("SND/SFX.BNK", bankSink, &addr, big, room)
                                        : sr_sndStreamFile("SND/SFX.BNK", bankSink, &addr, 16384);
    sr_courseDrop();
    sr_frontOverlayLost();
#if SR_TEST
    g_srSnd[4] = n > 0 ? (uint32_t)n : 0;
    uint8_t *buf = n == (long)SR_SND_BANK_BYTES ? (uint8_t *)psyqo_malloc(1024) : nullptr;
    if (buf) {
        uint32_t crc = 0;
        for (uint32_t o = 0; o < SR_SND_BANK_BYTES; o += 1024) {
            const uint32_t k = SR_SND_BANK_BYTES - o < 1024 ? SR_SND_BANK_BYTES - o : 1024;
            PS1SpuRead(SR_SND_BANK_ADDR + o, buf, k);
            crc = sr_crc32(buf, k, crc);
        }
        psyqo_free(buf);
        g_srSnd[5] = crc;
    }
#endif
    s_ready = n == (long)SR_SND_BANK_BYTES;
}

extern "C" void sr_sndPlay(int slot, int loops) {
    if (!s_ready || slot < 0 || slot >= 64 || !srSndSlot[slot].addr8) return;
    Slot &s = s_slot[slot];
    if (loops == 0) s.voiceMode = 0;
    const int v = pick(slot);
    if (v < 0) {
#if SR_TEST
        g_srSnd[3]++;
#endif
        return;
    }
    if (s_voice[v].slot != kNone && s_voice[v].slot != slot) s_slot[s_voice[v].slot].voice = kNone;
    s_koffPending &= ~(1u << v);
    Voice &x = s_voice[v];
    x.slot = (uint8_t)slot;
    x.loop = s.voiceMode && s.voiceLoop;
    x.serial = ++s_serial;
    x.frame = (uint16_t)frameNow();
    s.voice = (uint8_t)v;
    uint16_t l, r;
    volumes(slot, l, r);
    PS1SpuVoicePlay(v, (uint32_t)srSndSlot[slot].addr8 << 3, pitchOf(slot), l, r);
#if SR_TEST
    g_srSnd[0]++;
    g_srSndSlotKeys[slot]++;
    if (g_srSndRingN < 1024) g_srSndRing[g_srSndRingN] = (uint32_t)slot << 24 | (frameNow() & 0xffffff);
    g_srSndRingN = g_srSndRingN + 1;
    uint32_t n = 0;
    for (int k = 0; k < kVoices; k++) n += busy(k);
    if (n > g_srSnd[1]) g_srSnd[1] = n;
#endif
}

extern "C" void sr_sndHalt(int slot) {
    if (!s_ready) return;
    if (slot < 0) {
        for (int v = 0; v < kVoices; v++) release(v);
        sr_sndClipStop();
        return;
    }
    if (slot >= 64) return;
    const uint8_t v = s_slot[slot].voice;
    if (v != kNone && s_voice[v].slot == slot) release(v);
}

extern "C" void sr_sndVolume(int slot, int volume) {
    if (slot < 0 || slot >= 64 || volume < 0) return;
    Slot &s = s_slot[slot];
    s.vol = (uint16_t)((volume > 128 ? 128 : volume) * 0x3fff / 128);
    if (s_ready && !s.voiceMode && s.voice != kNone && s_voice[s.voice].slot == slot) {
        uint16_t l, r;
        volumes(slot, l, r);
        PS1SpuVoiceVolume(s.voice, l, r);
    }
}

extern "C" void sr_sndPan(int slot, int left, int right) {
    if (slot < 0 || slot >= 64) return;
    s_slot[slot].pan = (uint8_t)((left * 15 + 127) / 255 << 4 | (right * 15 + 127) / 255);
}

extern "C" void sr_sndVoice(int slot, int freqHz, int gain256, int loop) {
    if (slot < 0 || slot >= 64) return;
    Slot &s = s_slot[slot];
    s.voiceMode = 1;
    s.voiceLoop = loop ? 1 : 0;
    s.freq = (uint16_t)(freqHz > 0 && freqHz < 65536 ? freqHz : 22050);
    s.gain = (uint16_t)((gain256 < 0 ? 0 : gain256 > 256 ? 256 : gain256) * 0x3fff / 256);
}

extern "C" void sr_sndVoiceFreq(int slot, int freqHz) {
    if (slot < 0 || slot >= 64 || freqHz <= 0 || freqHz >= 65536) return;
    Slot &s = s_slot[slot];
    s.freq = (uint16_t)freqHz;
    if (s_ready && s.voiceMode && s.voice != kNone && s_voice[s.voice].slot == slot) PS1SpuVoicePitch(s.voice, pitchOf(slot));
}

extern "C" void sr_sndVoiceGain(int slot, int gain256) {
    if (slot < 0 || slot >= 64) return;
    Slot &s = s_slot[slot];
    s.gain = (uint16_t)((gain256 < 0 ? 0 : gain256 > 256 ? 256 : gain256) * 0x3fff / 256);
    if (s_ready && s.voiceMode && s.voice != kNone && s_voice[s.voice].slot == slot) {
        uint16_t l, r;
        volumes(slot, l, r);
        PS1SpuVoiceVolume(s.voice, l, r);
    }
}

extern "C" void sr_sndClipLoad(int clip) {
    if (!s_ready || clip < 0 || clip > 5) return;
    sr_sndClipStop();
    char path[] = "SND/RPL1.BNK";
    path[7] = (char)('1' + clip);
    uint32_t addr = SR_SND_CLIP_ADDR;
    const long n = sr_sndStreamFile(path, bankSink, &addr, 16384);
    s_clip = n == (long)srSndClip[clip].bytes ? clip : -1;
#if SR_TEST
    g_srSnd[6]++;
#endif
}

extern "C" void sr_sndClipPlay(void) {
    if (!s_ready || s_clip < 0) return;
    PS1SpuVoicePlay(kClipVoice, SR_SND_CLIP_ADDR, SR_SND_CLIP_PITCH, 0x3fff, 0x3fff);
#if SR_TEST
    g_srSnd[7]++;
    g_srSndClipAt[0] = (uint32_t)s_clip + 1;
    g_srSndClipAt[1] = frameNow();
#endif
}

extern "C" void sr_sndClipStop(void) {
    if (s_ready) PS1SpuVoiceStop(1u << kClipVoice);
}

/* once a frame from the scene (main context): the key offs the game asked for since the last frame */
extern "C" void sr_sndFrame(void) {
    if (!s_koffPending) return;
    uint32_t m = 0;
    for (int v = 0; v < kVoices; v++) {
        if ((s_koffPending & (1u << v)) && s_voice[v].slot == kNone) m |= 1u << v;
    }
    s_koffPending = 0;
    if (m) PS1SpuVoiceStop(m);
}

#if SR_DEBUG_OVERLAY
#include "platform/debug_overlay.h"
/* P12e: SPU RAM the effects take: SFX.BNK once loaded, and the replay clip loaded at SR_SND_CLIP_ADDR */
extern "C" uint32_t sr_dbgSpuBytes(void)
{
    return (s_ready ? SR_SND_BANK_BYTES : 0u) + (s_clip >= 0 ? (uint32_t)srSndClip[s_clip].bytes : 0u);
}
#endif
