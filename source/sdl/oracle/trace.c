/* State trace of the host oracle: one fixed-width row of integers per race
 * logic step. Format: docs/ps1/oracle-fields.md, reader: tools/ps1/trace.py.
 *
 *   "SRTRACE1" | u32 header length | header text | rows
 *
 * The header text names every field of a row in order ("name:type", comma
 * separated; types i32 u32 i16 u16, little endian, no padding).
 *
 * A row is taken after UpdateGameLogic() and written when that frame has been
 * drawn, so its camera fields are the camera of the same frame. */
#include "oracle.h"
#include "sonicr_types.h"
#include "sonicr_globals.h"
#include "player_struct.h"
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern unsigned int OracleRandomState(void);
extern void Srand(unsigned int seed);
extern int g_raceElapsedSec;

#define RACERS 5

typedef struct { const char *name; size_t off; int size; } PField;
#define F32(m) { #m, offsetof(Player, m), 4 }
#define F16(m) { #m, offsetof(Player, m), 2 }
static const PField s_pf[] = {
    F32(posX), F32(posY), F32(posZ), F32(anglePitch), F32(angleYaw), F32(angleRoll),
    F32(velX), F32(velY), F32(velZ), F32(forwardSpeed), F32(lateralSpeed), F32(groundHeight),
    F32(trackProgress), F32(progressHighWater), F32(lap1Time), F32(lap2Time), F32(lap3Time),
    F32(animFrameIdx), F32(aiSegmentIdx), F32(waypointIdx), F32(lapCounter), F32(collisionLayer),
    F16(ringCount), F16(racePosition), F16(lapsCompleted), F16(groundedFlag), F16(airTimer),
    F16(animId), F16(loopMode), F16(itemEffectId), F16(itemEffectState), F16(abilityTimer),
    F16(abilityState), F16(invincTimer), F16(jumpCounter), F16(finishState), F16(charId),
    F16(moveMode),
};
#define NPF ((int)(sizeof(s_pf) / sizeof(s_pf[0])))

static FILE *s_trace, *s_poses;
static unsigned char s_head[256], s_body[RACERS * 256];
static int s_headLen, s_bodyLen, s_pending;
static uint32_t s_tick, s_pendingTick;
static int s_races;
static long s_lastTickFrame = -10;
static int s_sawFinish;

/* True while a race loop is running (a logic step happened last frame). */
int oracle_in_race(void)
{
    return oracle_frame() - s_lastTickFrame <= 1;
}

static void put(unsigned char *buf, int *len, const void *p, int n)
{
    memcpy(buf + *len, p, (size_t)n);
    *len += n;
}

static void h32(int32_t v) { put(s_head, &s_headLen, &v, 4); }
static void h16(uint16_t v) { put(s_head, &s_headLen, &v, 2); }

static FILE *open_out(const char *name)
{
    char path[2100];
    snprintf(path, sizeof(path), "%s/%s", oracle_cfg()->out, name);
    FILE *f = fopen(path, "wb");
    if (!f) {
        fprintf(stderr, "oracle: cannot open %s\n", path);
        exit(2);
    }
    return f;
}

static void write_header(FILE *f, const char *text)
{
    uint32_t len = (uint32_t)strlen(text);
    fwrite("SRTRACE1", 1, 8, f);
    fwrite(&len, 4, 1, f);
    fwrite(text, 1, len, f);
}

static void open_files(void)
{
    static int done;
    if (done) return;
    done = 1;
    const OracleCfg *c = oracle_cfg();
    if (c->trace[0]) {
#ifdef SONICR_PS1_CONSOLE
        /* P10: borrowed from the heap at the start of the run (8 KiB of RAM back) */
        enum { HN = 8192 };
        char *h = (char *)malloc(HN);
        if (!h) oracle_exit(2, "no heap for the trace header");
#else
        enum { HN = 8192 };
        static char h[HN];
#endif
        int n = snprintf(h, HN,
            "tick:u32,frame:u32,clock_ms:u32,race:u32,rng:u32,race_sec:i32,intro_countdown:i32,"
            "race_finished:i32,race_result:i32,track:i32,num_players:i32,num_humans:i32,demo_mode:i32,"
            "paused:i32,pad0:u16,pad1:u16,pad2:u16,pad3:u16,"
            "cam_x:i32,cam_y:i32,cam_z:i32,cam_ox:i32,cam_oy:i32,cam_oz:i32");
        for (int p = 0; p < RACERS; p++)
            for (int i = 0; i < NPF; i++)
                n += snprintf(h + n, HN - (size_t)n, ",p%d_%s:%s", p, s_pf[i].name,
                              s_pf[i].size == 4 ? "i32" : "i16");
        s_trace = open_out(c->trace);
        write_header(s_trace, h);
#ifdef SONICR_PS1_CONSOLE
        free(h);
#endif
    }
    if (c->poses[0]) {
        static char h[1024];
        int n = snprintf(h, sizeof(h), "tick:u32,frame:u32,cam_x:i32,cam_y:i32,cam_z:i32,"
                         "cam_ox:i32,cam_oy:i32,cam_oz:i32,far_clip:i32,clip_far:i32");
        for (int i = 0; i < 16; i++) n += snprintf(h + n, sizeof(h) - (size_t)n, ",view%d:i32", i);
        s_poses = open_out(c->poses);
        write_header(s_poses, h);
    }
}

/* menu.log: one line whenever the selection state changes. It is how menu
 * input scripts are written and checked without a picture. */
void oracle_menu_watch(void)
{
    /* stop_at_finish: the race was won or lost and its loop has ended. */
    if (s_sawFinish && !oracle_in_race()) oracle_exit(0, "race finished");
    static FILE *f;
    static int32_t last[10];
    static int first = 1;
    int32_t now[10] = {
        g_nextScreenId, g_menuCursor, g_trackId, g_raceType, g_raceSubMode, g_weatherType,
        g_timeOfDay, g_playerBase ? g_playerBase[0].charId : -1, g_numHumans, g_fadeState
    };
    /* The cursor doubles as an animation counter on some screens and the fade
     * runs on every transition: they are printed, not watched. */
    int32_t key[10];
    memcpy(key, now, sizeof(key));
    key[1] = key[9] = 0;
    static int32_t lastKey[10];
    if (!first && memcmp(key, lastKey, sizeof(key)) == 0) return;
    memcpy(lastKey, key, sizeof(key));
    if (!f) f = open_out("menu.log");
    first = 0;
    memcpy(last, now, sizeof(now));
    fprintf(f, "%ld screen=%d cursor=%d track=%d type=%d sub=%d weather=%d tod=%d char0=%d humans=%d fade=%d\n",
            oracle_frame(), now[0], now[1], now[2], now[3], now[4], now[5], now[6], now[7], now[8], now[9]);
    fflush(f);
}

void oracle_race_setup(void)
{
    const OracleCfg *c = oracle_cfg();
    if (c->weather >= 0) g_weatherType = c->weather;
    if (c->tod >= 0) g_timeOfDay = c->tod;
}

void oracle_race_begin(void)
{
    const OracleCfg *c = oracle_cfg();
    s_races++;
    if (c->seed >= 0) Srand((unsigned int)c->seed);
    oracle_log("oracle: race %d begins at frame %ld: track %d, type %d, sub %d, players %d, humans %d, "
               "demo %d, weather %d, tod %d, chars %d %d %d %d %d\n",
               s_races, oracle_frame(), g_trackId, g_raceType, g_raceSubMode, g_numPlayers, g_numHumans,
               g_demoMode, g_weatherType, g_timeOfDay, g_playerBase[0].charId, g_playerBase[1].charId,
               g_playerBase[2].charId, g_playerBase[3].charId, g_playerBase[4].charId);
}

int oracle_trace_pending(uint32_t *tick) { if (tick) *tick = s_pendingTick; return s_pending; }
int oracle_race_number(void) { return s_races; }

void oracle_trace_flush(void)
{
    if (!s_pending) return;
    s_pending = 0;
    /* The frame of that tick has been drawn: these are its camera values. */
    int32_t cam[6] = { g_camIntX, g_camIntY, g_camIntZ, g_camOrientX, g_camOrientY, g_camOrientZ };
    if (s_trace) {
        fwrite(s_head, 1, (size_t)s_headLen, s_trace);
        fwrite(cam, 4, 6, s_trace);
        fwrite(s_body, 1, (size_t)s_bodyLen, s_trace);
    }
    if (s_poses) {
        int32_t row[2] = { (int32_t)s_pendingTick, (int32_t)oracle_frame() };
        int32_t clip[2] = { g_farClipDepth, g_clipFar };
        fwrite(row, 4, 2, s_poses);
        fwrite(cam, 4, 6, s_poses);
        fwrite(clip, 4, 2, s_poses);
        fwrite(g_viewMtx, 4, 16, s_poses);
    }
    const OracleCfg *c = oracle_cfg();
    if (c->ticks > 0 && (long)s_pendingTick + 1 >= c->ticks) oracle_exit(0, "tick limit");
    if (c->stop_at_finish && g_demoMode == DEMO_NONE && g_raceFinished != 0) s_sawFinish = 1;
}

/* P13 WP2 (plan D50): the warp= key. The trigger test (camera_per_track.c) compares the object's X / Y / Z (+0x20 ..
 * +0x28) with posX >> 12, (charHeight - posY) >> 12, posZ >> 12: the player is put exactly there, and given back its
 * own position two steps later (its speed and state are left alone); T:@R copies racer R's position and keeps it */
void oracle_warp(void)
{
    static int32_t saved[3];
    static long back = -1;
    const OracleCfg *c = oracle_cfg();
    if (!c->nwarp || !g_playerBase || !g_objectStructArray) return;
    Player *p = &g_playerBase[0];
    if ((long)s_tick == back) {
        p->posX = saved[0], p->posY = saved[1], p->posZ = saved[2];
        oracle_log("warp: row %ld: player 0 back at (%d, %d, %d)\n", back, saved[0] >> 12, saved[1] >> 12,
                   saved[2] >> 12);
        back = -1;
    }
    for (int i = 0; i < c->nwarp; i++) {
        if (c->warpTick[i] != (long)s_tick) continue;
        if (c->warpObj[i] < 0) { /* T:@R: racer R's place, kept */
            const Player *r = &g_playerBase[-1 - c->warpObj[i]];
            p->posX = r->posX, p->posY = r->posY, p->posZ = r->posZ;
            oracle_log("warp: row %ld: player 0 on racer %d at (%d, %d, %d)\n", (long)s_tick, -1 - c->warpObj[i],
                       r->posX >> 12, r->posY >> 12, r->posZ >> 12);
            continue;
        }
        const char *o = (const char *)g_objectStructArray + c->warpObj[i] * 0x44;
        const int x = *(const int *)(o + 0x20), y = *(const int *)(o + 0x24), z = *(const int *)(o + 0x28);
        saved[0] = p->posX, saved[1] = p->posY, saved[2] = p->posZ;
        p->posX = x << 12, p->posZ = z << 12, p->posY = g_modelMeta[p->charId].charHeight - (y << 12);
        back = (long)s_tick + 2;
        oracle_log("warp: row %ld: player 0 on object 0x%X at (%d, %d, %d)\n", (long)s_tick, c->warpObj[i], x, y, z);
    }
}

void oracle_trace_tick(void)
{
    open_files();
    oracle_trace_flush();       /* a tick whose frame was never drawn */
    s_headLen = s_bodyLen = 0;
    h32((int32_t)s_tick);
    h32((int32_t)oracle_frame());
    h32((int32_t)oracle_clock_peek());
    h32(s_races);
    h32((int32_t)OracleRandomState());
    h32(g_raceElapsedSec);
    h32(g_introCountdown);
    h32(g_raceFinished);
    h32(g_raceResult);
    h32(g_trackId);
    h32(g_numPlayers);
    h32(g_numHumans);
    h32(g_demoMode);
    h32(g_isPaused);
    for (int k = 0; k < 4; k++) h16(g_perPlayerInput[k]);
    for (int p = 0; p < RACERS; p++) {
        const unsigned char *pl = (const unsigned char *)&g_playerBase[p];
        for (int i = 0; i < NPF; i++) put(s_body, &s_bodyLen, pl + s_pf[i].off, s_pf[i].size);
    }
    s_pendingTick = s_tick++;
    s_pending = 1;
    s_lastTickFrame = oracle_frame();
}

void oracle_trace_close(void)
{
    oracle_trace_flush();
    if (s_trace) fclose(s_trace);
    if (s_poses) fclose(s_poses);
}
