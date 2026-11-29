/*
 * The bridge between the shared game code (C, on the game's fiber) and the psyqo program (C++), P07.
 * Implemented in game_glue.cpp. Only these calls cross; the game never calls psyqo directly.
 */
#ifndef SR_CONSOLE_H
#define SR_CONSOLE_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
uint8_t *sr_consoleCourseArena(uint32_t *bytes);       /* the course arena (platform/arena kArCourse), whole */
void sr_consoleStop(const char *message) __attribute__((noreturn)); /* the stop screen (sr::stop) */
void sr_consoleVramUpload(const void *data, int x, int y, int w, int h); /* P08: halfwords into VRAM, blocking */
/* P08: the sky the course load uploaded, for the world renderer (game/draw_frame.cpp): its VRAM place, CLUT, the
 * index of texel (0, 0) and a histogram of every 4th texel's index (World::setSkyStats) */
struct SrSkyStats {
    int valid;
    uint16_t x, y, clut_x, clut_y;
    uint8_t texel0;
    uint16_t clut[256];
    uint16_t hist[256];
};
const struct SrSkyStats *sr_courseSky(void);
/* P12b (plan D42): GP0(80h) VRAM-to-VRAM copies of the texture animation frames whose step changed since the last
 * call (4 words each, no tag); the words written, at most room */
unsigned sr_courseTexAnim(uint32_t *words, unsigned room);
/* P12c (plan D44): the ring doors' faces take the TexRef of the game's door state (each race frame, before the world
 * is drawn) */
void sr_courseDoors(void);
int sr_consolePadCircle(void);                          /* P11 WP5: Circle held (the PC's ESC on the console) */
uint16_t sr_consolePadBits(int port);                  /* pad 1/2 (port 0/1) as the game's PAD_* bits (pad_bits.h) */
int sr_consolePadConnected(int port);                  /* 1 when a controller is present on port 0 or 1 */
void sr_consoleYield(void);                            /* end of a game frame: back to the psyqo frame loop */
void sr_consoleFileWait(void);                         /* the CD device waits: back to the frame loop until it answers */
int sr_game_main(int argc, char *argv[]);              /* main.c under SONICR_PS1_CONSOLE */
int sr_testMain(int argc, char *argv[]);               /* gametest: the run from the disc's SRTEST (testmode.c) */
#ifdef __cplusplus
}
#endif
#endif
