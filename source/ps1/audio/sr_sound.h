/*
 * The sound hardware behind the game's sound calls (P10), console only. The shared code calls these from its mixer
 * stand-in (source/sdl/oracle/sdl_fake.c), from sound/sfx_sdl.c (the pitched voices) and from sound/replay_voice.c,
 * each under SONICR_PS1_CONSOLE. They only drive the SPU: nothing returns into the game, so its logic and its sound
 * log stay the oracle's. Implemented in audio/sound.cpp; docs/ps1/sfx-banks.md.
 */
#ifndef SR_SOUND_H
#define SR_SOUND_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* effects (the game's 64 DirectSound slots) */
void sr_sndInit(void);                                  /* SPU on, the effects bank SFX.BNK uploaded (the fiber) */
void sr_sndPlay(int slot, int loops);                   /* Mix_PlayChannel: key on (loops -1: the slot's voice mode) */
void sr_sndHalt(int slot);                              /* Mix_HaltChannel: key off (-1: every slot) */
void sr_sndVolume(int slot, int volume);                /* Mix_Volume, 0..128 */
void sr_sndPan(int slot, int left, int right);          /* Mix_SetPanning, 0..255 each */
void sr_sndVoice(int slot, int freqHz, int gain256, int loop); /* SFX_PlayVoice: the next play is pitched */
void sr_sndVoiceFreq(int slot, int freqHz);             /* a pitched voice's live pitch */
void sr_sndVoiceGain(int slot, int gain256);            /* a pitched voice's live volume, 0..256 */
/* the replay commentary (plan D35): REPLAYn.WAV as RPLn.BNK on its own voice */
void sr_sndClipLoad(int clip);                          /* 0..5 (the fiber: reads the disc) */
void sr_sndClipPlay(void);
void sr_sndClipStop(void);
void sr_sndFrame(void);                                 /* once a frame (the scene): deferred key offs */
/* the soundtrack as CD audio (audio/cdda.cpp): the mixer stand-in's music calls drive the drive */
void sr_cdaPlay(int track, int loop);                   /* Mix_PlayMusic: track 2..21, loop: forever (loops -1) */
void sr_cdaHalt(void);                                  /* Mix_HaltMusic */
void sr_cdaVolume(int volume);                          /* Mix_VolumeMusic, 0..128: the SPU's CD input volume */
void sr_cdaBeforeRead(uint32_t lba);                    /* game/cdfile.cpp: stops the music (the fiber waits) */
void sr_cdaAfterRead(void);
void sr_cdaFrame(void);                                 /* once a frame (the scene): starts / resumes the music */
int sr_cdaHoldPush(void);                               /* a console load's hold (PauseCD); returns the hold before */
void sr_cdaHoldPop(int held);                           /* ends it unless an outer load holds (ResumeCD) */
/* audio/sound_io.c: a disc file streamed through a heap buffer into `sink` in pieces of at most `piece` bytes
 * (a multiple of 64); returns the bytes streamed, -1 when the file is missing */
long sr_sndStreamFile(const char *path, void (*sink)(const void *data, uint32_t n, void *ctx), void *ctx,
                      uint32_t piece);
long sr_sndStreamFileWith(const char *path, void (*sink)(const void *data, uint32_t n, void *ctx), void *ctx,
                          void *buf, uint32_t piece); /* the same with the caller's buffer (piece: whole sectors) */
long sr_sndWavLen(const char *path); /* an effect file's Mix_Chunk.alen from gen/srsound.h, -1 if absent */
long sr_sndReadFile(const char *path, void *dst, long n); /* a whole small file; bytes read, -1 when missing */
#ifdef __cplusplus
}
#endif
#endif
