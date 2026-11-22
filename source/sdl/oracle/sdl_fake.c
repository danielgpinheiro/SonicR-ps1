/* The mixer behind oracle/shim/SDL_mixer.h: plays nothing, logs what the game
 * starts, and answers "is the music still playing" from the virtual clock. */
#include <SDL.h>
#include <SDL_mixer.h>
#include "oracle.h"
#include <stdio.h>
#include <stdlib.h>
#ifdef SONICR_PS1_CONSOLE
#include "audio/sr_sound.h" /* P10: the calls below also drive the SPU (source/ps1/audio) */
#endif

struct Mix_Music {
    uint32_t lengthMs;
    char name[64];
};

static Mix_Music *s_playing;
static uint32_t s_musicStartMs;
static int s_musicLoops;

SDL_RWops *SDL_AllocRW(void)
{
    return calloc(1, sizeof(SDL_RWops));
}

void SDL_FreeRW(SDL_RWops *rw)
{
    free(rw);
}

static uint32_t rd32(const unsigned char *p)
{
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

/* Reads only the header: the chunk gets the length the real mixer would give it
 * after conversion to 44.1 kHz 16-bit stereo, and silent samples. */
Mix_Chunk *Mix_LoadWAV(const char *file)
{
#ifdef SONICR_PS1_CONSOLE
    /* P11 WP7: the console knows every effect's length from the converter (gen/srsound.h): no header reads at boot */
    {
        const long known = sr_sndWavLen(file);
        if (known >= 0) {
            Mix_Chunk *chunk = calloc(1, sizeof(*chunk));
            chunk->alen = (Uint32)known;
            chunk->abuf = NULL;
            chunk->allocated = 1;
            chunk->volume = MIX_MAX_VOLUME;
            return chunk;
        }
    }
#endif
    FILE *f = fopen(file, "rb");
    if (!f) return NULL;
    unsigned char h[12], c[8], fmt[16];
    uint32_t rate = 0, channels = 0, bits = 0, dataLen = 0;
    int ok = fread(h, 1, 12, f) == 12 && rd32(h) == 0x46464952u && rd32(h + 8) == 0x45564157u;
    while (ok && fread(c, 1, 8, f) == 8) {
        uint32_t len = rd32(c + 4);
        if (rd32(c) == 0x20746D66u && len >= 16) {
            if (fread(fmt, 1, 16, f) != 16) break;
            channels = (uint32_t)fmt[2] | ((uint32_t)fmt[3] << 8);
            rate = rd32(fmt + 4);
            bits = (uint32_t)fmt[14] | ((uint32_t)fmt[15] << 8);
            fseek(f, (long)(len - 16 + (len & 1)), SEEK_CUR);
        } else if (rd32(c) == 0x61746164u) {
            dataLen = len;
            break;
        } else {
            fseek(f, (long)(len + (len & 1)), SEEK_CUR);
        }
    }
    fclose(f);
    if (!rate || !channels || !bits || !dataLen) return NULL;
    uint64_t frames = dataLen / (channels * (bits / 8));
    Mix_Chunk *chunk = calloc(1, sizeof(*chunk));
    chunk->alen = (Uint32)(frames * 44100u / rate) * 4u;
#ifdef SONICR_PS1_CONSOLE
    /* P07 console: no mixer runs, and nothing but the audio-thread resampler (never called there) reads the
     * silent samples, which would not fit in 2 MiB (176 KiB a second); alen is kept for the logged lengths */
    chunk->abuf = NULL;
#else
    chunk->abuf = calloc(1, chunk->alen ? chunk->alen : 4);
#endif
    chunk->allocated = 1;
    chunk->volume = MIX_MAX_VOLUME;
    return chunk;
}

void Mix_FreeChunk(Mix_Chunk *chunk)
{
    if (chunk) {
        free(chunk->abuf);
        free(chunk);
    }
}

int Mix_AllocateChannels(int n)
{
#ifdef SONICR_PS1_CONSOLE
    sr_sndInit(); /* InitDirectSound's first call: the effects bank into SPU RAM */
#endif
    return n;
}

int Mix_PlayChannel(int channel, Mix_Chunk *chunk, int loops)
{
    oracle_sound_log("sfx slot=0x%02X loops=%d ms=%u\n", channel, loops, chunk ? (unsigned)((uint64_t)chunk->alen * 10u / 1764u) : 0);
#ifdef SONICR_PS1_CONSOLE
    sr_sndPlay(channel, loops);
#endif
    return channel;
}

int Mix_HaltChannel(int channel)
{
#ifdef SONICR_PS1_CONSOLE
    sr_sndHalt(channel);
#endif
    (void)channel;
    return 0;
}

int Mix_Volume(int channel, int volume)
{
#ifdef SONICR_PS1_CONSOLE
    sr_sndVolume(channel, volume);
#endif
    (void)channel;
    return volume;
}

int Mix_SetPanning(int channel, Uint8 left, Uint8 right)
{
#ifdef SONICR_PS1_CONSOLE
    sr_sndPan(channel, left, right);
#endif
    (void)channel; (void)left; (void)right;
    return 1;
}

int Mix_RegisterEffect(int chan, Mix_EffectFunc_t f, Mix_EffectDone_t d, void *arg)
{
    (void)chan; (void)f; (void)d; (void)arg;
    return 1;
}

int Mix_UnregisterAllEffects(int channel)
{
    (void)channel;
    return 1;
}

int Mix_QuerySpec(int *frequency, Uint16 *format, int *channels)
{
    *frequency = 44100;
    *format = AUDIO_S16;
    *channels = 2;
    return 1;
}

const char *Mix_GetError(void)
{
    return "oracle: no mixer";
}

Mix_Music *oracle_Mix_LoadMUS_RW(SDL_RWops *src, int freesrc, const char *name)
{
    Mix_Music *m = calloc(1, sizeof(*m));
    Sint64 size = src->size ? src->size(src) : 0;
    /* The upstream shims present a 44-byte WAV header + 44.1 kHz 16-bit stereo. */
    m->lengthMs = size > 44 ? (uint32_t)((size - 44) * 10 / 1764) : 0;
    const char *base = name;
    for (const char *p = name; *p; p++) if (*p == '/' || *p == '\\') base = p + 1;
    snprintf(m->name, sizeof(m->name), "%s", base);
    if (freesrc && src->close) src->close(src);
    return m;
}

Mix_Music *Mix_LoadMUS(const char *file)
{
    (void)file;
    return NULL;        /* only .son / .adx / .adp sources are modelled */
}

void Mix_FreeMusic(Mix_Music *music)
{
    if (music == s_playing) s_playing = NULL;
    free(music);
}

int Mix_PlayMusic(Mix_Music *music, int loops)
{
    s_playing = music;
    s_musicLoops = loops;
    s_musicStartMs = oracle_now_ms();
    oracle_sound_log("music %s loops=%d ms=%u\n", music->name, loops, music->lengthMs);
#ifdef SONICR_PS1_CONSOLE
    {
        int track = 0;
        for (const char *p = music->name; *p; p++) if (*p >= '0' && *p <= '9') track = track * 10 + (*p - '0');
        sr_cdaPlay(track, loops < 0);
    }
#endif
    return 0;
}

int Mix_HaltMusic(void)
{
    if (s_playing) oracle_sound_log("music stop\n");
#ifdef SONICR_PS1_CONSOLE
    sr_cdaHalt();
#endif
    s_playing = NULL;
    return 0;
}

int Mix_PlayingMusic(void)
{
    if (!s_playing) return 0;
    if (s_musicLoops < 0) return 1;
    return oracle_now_ms() - s_musicStartMs < s_playing->lengthMs;
}

int Mix_VolumeMusic(int volume)
{
#ifdef SONICR_PS1_CONSOLE
    sr_cdaVolume(volume);
#endif
    return volume;
}
