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
uint16_t sr_consolePadBits(void);                      /* pad 1 as the game's PAD_* bits (pad_bits.h, docs/ps1/controls.md) */
void sr_consoleYield(void);                            /* end of a game frame: back to the psyqo frame loop */
void sr_consoleFileWait(void);                         /* the CD device waits: back to the frame loop until it answers */
int sr_game_main(int argc, char *argv[]);              /* main.c under SONICR_PS1_CONSOLE */
int sr_testMain(int argc, char *argv[]);               /* gametest: the run from the disc's SRTEST (testmode.c) */
#ifdef __cplusplus
}
#endif
#endif
