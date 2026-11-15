/* Stand-in <SDL_mixer.h> for the host oracle build: a mixer that plays nothing,
 * keeps the state the game can observe (is the music still playing, how long is
 * a clip) on the oracle's virtual clock, and logs what was started. */
#ifndef ORACLE_SHIM_SDL_MIXER_H
#define ORACLE_SHIM_SDL_MIXER_H
#include "SDL.h"

#define MIX_MAX_VOLUME 128
typedef struct Mix_Chunk { int allocated; Uint8 *abuf; Uint32 alen; Uint8 volume; } Mix_Chunk;
typedef struct Mix_Music Mix_Music;
typedef void (*Mix_EffectFunc_t)(int chan, void *stream, int len, void *udata);
typedef void (*Mix_EffectDone_t)(int chan, void *udata);

Mix_Chunk *Mix_LoadWAV(const char *file);
void Mix_FreeChunk(Mix_Chunk *chunk);
int Mix_AllocateChannels(int n);
int Mix_PlayChannel(int channel, Mix_Chunk *chunk, int loops);
int Mix_HaltChannel(int channel);
int Mix_Volume(int channel, int volume);
int Mix_SetPanning(int channel, Uint8 left, Uint8 right);
int Mix_RegisterEffect(int chan, Mix_EffectFunc_t f, Mix_EffectDone_t d, void *arg);
int Mix_UnregisterAllEffects(int channel);
int Mix_QuerySpec(int *frequency, Uint16 *format, int *channels);
const char *Mix_GetError(void);

Mix_Music *oracle_Mix_LoadMUS_RW(SDL_RWops *src, int freesrc, const char *name);
/* `path` is the local of load_track() in sound/music_sdl.c: it names the track
 * in the oracle's sound log. A compile error here means that function changed. */
#define Mix_LoadMUS_RW(src, freesrc) oracle_Mix_LoadMUS_RW((src), (freesrc), path)
Mix_Music *Mix_LoadMUS(const char *file);
void Mix_FreeMusic(Mix_Music *music);
int Mix_PlayMusic(Mix_Music *music, int loops);
int Mix_HaltMusic(void);
int Mix_PlayingMusic(void);
int Mix_VolumeMusic(int volume);
#endif
