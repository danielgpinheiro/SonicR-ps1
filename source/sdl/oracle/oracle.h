/* Host oracle (PS1 port, P01): the desktop game as a headless, deterministic
 * reference. See ports/SonicR-ps1/docs/ps1/oracle-fields.md. */
#ifndef ORACLE_H
#define ORACLE_H
#include <stdint.h>

typedef struct {
    char game[1024];        /* data folder the game runs in (a private clone) */
    char out[1024];         /* folder for the logs, traces and pictures */
    long frames;            /* stop after this many presented frames (0 = no limit) */
    long ticks;             /* stop after this many race logic steps (0 = no limit) */
    char input[1024];       /* input script */
    char record[1024];      /* write the pad words of the run as an input script */
    char trace[1024];       /* state trace */
    char poses[1024];       /* camera pose trace */
    char dump[1024];        /* comma list of frames to write as PNG */
    long seed;              /* Random() seed (-1 = the game's own) */
    int race;               /* 1 = direct start with the fields below */
    int course, character, mode, weather, tod, laps, players, autopilot, demo;
    int stop_at_finish;
    char path[1024];        /* autopilot line (x z per line) */
    int lookahead, deadband;
} OracleCfg;

const OracleCfg *oracle_cfg(void);            /* reads the run file on first use */
void oracle_log(const char *fmt, ...);        /* <out>/oracle.log */
void oracle_sound_log(const char *fmt, ...);  /* <out>/sound.log, prefixed with the frame */
void oracle_exit(int status, const char *why);

uint32_t oracle_now_ms(void);                 /* virtual clock */
uint32_t oracle_clock_peek(void);             /* the same, not counted by the stall guard */
void oracle_sleep_ms(int ms);                 /* the only thing that advances it */
long oracle_frame(void);                      /* presented frames so far */
void oracle_pads(unsigned short pad[4]);      /* pad words of the current frame */
unsigned short oracle_bot_pad(void);          /* autopilot (bot.c) */
void oracle_frame_end(const uint32_t *fb, int w, int h);

void oracle_race_setup(void);                 /* before a course is loaded (main.c) */
void oracle_menu_watch(void);                 /* once per frame: menu.log on state changes */
void oracle_race_begin(void);                 /* a race loop starts (main.c) */
void oracle_trace_tick(void);                 /* once per race logic step (trace.c) */
void oracle_trace_flush(void);                /* the frame of the last tick was drawn */
void oracle_trace_close(void);
int oracle_in_race(void);

int oracle_png_write(const char *path, const uint32_t *argb, int w, int h);
#endif
