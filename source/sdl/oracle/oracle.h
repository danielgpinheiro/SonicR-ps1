/* Host oracle (PS1 port, P01): the desktop game as a headless, deterministic
 * reference. See ports/SonicR-ps1/docs/ps1/oracle-fields.md. */
#ifndef ORACLE_H
#define ORACLE_H
#include <stdint.h>

#ifdef SONICR_PS1_CONSOLE
#define ORACLE_PATH 128  /* P10: the console's run file names short CD paths (8 KiB of RAM back); longer stops */
#else
#define ORACLE_PATH 1024
#endif

typedef struct {
    char game[ORACLE_PATH];        /* data folder the game runs in (a private clone) */
    char out[ORACLE_PATH];         /* folder for the logs, traces and pictures */
    long frames;            /* stop after this many presented frames (0 = no limit) */
    long ticks;             /* stop after this many race logic steps (0 = no limit) */
    char input[ORACLE_PATH];       /* input script */
    char record[ORACLE_PATH];      /* write the pad words of the run as an input script */
    char trace[ORACLE_PATH];       /* state trace */
    char poses[ORACLE_PATH];       /* camera pose trace */
    char dump[ORACLE_PATH];        /* comma list of frames to write as PNG */
    long seed;              /* Random() seed (-1 = the game's own) */
    int race;               /* 1 = direct start with the fields below */
    int course, character, mode, weather, tod, laps, players, autopilot, demo, ghostslots;
    int stop_at_finish;
    char path[ORACLE_PATH];        /* autopilot line (x z per line) */
    int lookahead, deadband;
    char census[ORACLE_PATH];      /* per-tick draw census (CSV) */
    int far_pct;            /* scale the course's far distance (percent; 0 = unchanged) */
    /* P13 WP2 (plan D50): warp=T:OBJ[,T:OBJ...] = at trace row T, before the logic step, player 0 stands on object OBJ
     * (g_objectStructArray: a Sonic Token, an emerald), and two steps later where it was; T:@R = player 0 takes racer
     * R's place for good (the challenge race the autopilot loses by a few steps). A test aid for the unlock path the
     * autopilot cannot reach: the oracle, the twin and gametest apply it alike (trace.c oracle_warp) */
    int nwarp;
    long warpTick[8];
    int warpObj[8];
#ifndef SONICR_PS1_CONSOLE
    /* P13 WP0 autopilot modes (bot.c; host only) */
    char targets[256];      /* object indices (g_objectStructArray) to detour through: tokens, emeralds */
    int detour, reach;      /* detour radius, reach distance (world units) */
    int balloons, chase;    /* 1 = steer to the nearest balloon / the nearest untagged racer */
    char jump[64];          /* ability presses: "P:a-b[,c-d]" = jump held at those race frames mod P */
    long from;              /* the autopilot starts at this frame (an input prefix drives before it) */
    int approach;           /* 1 + the line index where the first target is driven to directly (0 = unset) */
    int tjump;              /* jump (8 frames on, 8 off) while within this distance of the target (world units) */
    /* P15b WP0: second autopilot for player 2 (pad 1) */
    int autopilot2;
    char path2[ORACLE_PATH];
#endif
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
unsigned short oracle_bot_pad(void);          /* autopilot for pad 0 (bot.c) */
unsigned short oracle_bot_pad_for(int playerIdx); /* autopilot for pad playerIdx (bot.c) */
void oracle_frame_end(const uint32_t *fb, int w, int h);

void oracle_race_setup(void);                 /* before a course is loaded (main.c) */
void oracle_menu_watch(void);                 /* once per frame: menu.log on state changes */
void oracle_race_begin(void);                 /* a race loop starts (main.c) */
void oracle_trace_tick(void);                 /* once per race logic step (trace.c) */
void oracle_warp(void);                       /* before each race logic step: the warp= key (trace.c) */
void oracle_trace_flush(void);                /* the frame of the last tick was drawn */
void oracle_trace_close(void);
int oracle_in_race(void);

/* Census (census.c). Classes of what is being drawn; set by the caller, counted in the backend. */
enum { ORC_OTHER, ORC_SKY, ORC_WATER, ORC_GRID, ORC_HUD, ORC_PART, ORC_DEC, ORC_RING, ORC_CHAR, ORC_ITEM,
       ORC_SHADOW, ORC_PARTICLE, ORC_COUNT };
enum { ORC_OBJ_TESTED, ORC_OBJ_HIDDEN, ORC_OBJ_FAR, ORC_OBJ_SIDE, ORC_OBJ_DRAWN_PART, ORC_OBJ_DRAWN_DEC,
       ORC_POLY_SEEN, ORC_POLY_FAR, ORC_POLY_NOTEX, ORC_OBJ_COUNT };
void oracle_census_class(int c);
void oracle_census_obj(int what);
void oracle_census_prim(const float *xy, int n, unsigned alphaMin, unsigned alphaMax,
                        int clipX0, int clipY0, int clipX1, int clipY1, int fbW, int fbH);
/* One view's water band: horizon line, clip rectangle and band height in the game's screen units. */
void oracle_census_view(int horizon, int top, int bottom, int left, int right, double bandH,
                        int screenW, int screenH, int hasWater);
void oracle_census_frame_end(void);
void oracle_census_close(void);
int oracle_far(int farClip);                  /* far distance after the far_pct run key */
int oracle_trace_pending(uint32_t *tick);     /* 1 when a race tick awaits its frame */
int oracle_race_number(void);

int oracle_png_write(const char *path, const uint32_t *argb, int w, int h);
#endif
