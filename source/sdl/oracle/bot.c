/* Autopilot of the host oracle: produces pad words for player 1 (and, in P15b,
 * player 2 via autopilot2=1 path2=...) that follow a recorded line around the
 * course (a polyline taken from a computer racer's trace by `trace.py path`).
 * It reads game state and writes only pad words, so a run recorded with it
 * replays as a plain input script. It exists to obtain full-race input logs
 * without a person at a window; it is not game logic.
 *
 * P13 WP0 modes (run keys, all optional; a recorded log replays without them):
 *   targets=I,J,...  object indices of g_objectStructArray (tokens, emeralds) to collect
 *   balloons=1       the balloons still up (g_balloonArray state 0x5F) too
 *                    Each such point is approached on the line: at the line point nearest it, and within
 *                    detour= world units (default 2600), the bot drives to it (pick_target)
 *   chase=1          steer to the nearest computer racer not yet tagged (finishState != 2)
 *   autopilot_from=F the bot is quiet before frame F (an input prefix drives the start: tools/ps1/route.py)
 *   approach=I       the first target is driven to when the line reaches index I, at any distance
 *   jump=P:a-b,c-d   hold jump on race frames whose (frame mod P) falls in [a,b) or [c,d): the
 *                    characters' abilities (double jump, flight, glide, hover, Amy's boost)
 * A path given with reversed lines (`tail -r`) drives Reverse. */
#include "oracle.h"
#include "pad_bits.h"
#include "sonicr_types.h"
#include "sonicr_globals.h"
#include "player_struct.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { MAX_TARGETS = 32 };

typedef struct {
    int (*path)[2];
    int points, at;
    int tgt[MAX_TARGETS], ntgt;
    int cur, curFrames, rejoin, dir;
    int jumpP, jumpR[4];
    long raceFrame;
    int skipAt[MAX_TARGETS + 17];
    int lastX, lastZ, still, listed, ret, retX, retY, retZ, retFrames;
} BotState;

static BotState s_bot[2];

static double dist2w(const Player *p, int x, int z);

static void load_path(BotState *b, const char *pathFile)
{
    const OracleCfg *c = oracle_cfg();
    FILE *f = fopen(pathFile, "r");
    if (!f) {
        fprintf(stderr, "oracle: cannot open path %s\n", pathFile);
        exit(2);
    }
    b->at = -1;
    b->cur = -1;
    b->dir = 1;
    int x, z, cap = 0;
    while (fscanf(f, "%d %d", &x, &z) == 2) {
        if (b->points == cap) {
            cap = cap ? cap * 2 : 1024;
            b->path = realloc(b->path, (size_t)cap * sizeof(*b->path));
        }
        b->path[b->points][0] = x;
        b->path[b->points][1] = z;
        b->points++;
    }
    fclose(f);
    if (b->points < 8) {
        fprintf(stderr, "oracle: path %s is too short\n", pathFile);
        exit(2);
    }
    for (const char *t = c->targets; *t && b->ntgt < MAX_TARGETS;) {
        char *e;
        long v = strtol(t, &e, 0);
        if (e == t) break;
        b->tgt[b->ntgt++] = (int)v;
        t = *e == ',' ? e + 1 : e;
    }
    if (c->jump[0]) {
        int a = 0, b1 = 0, cc = 0, d = 0;
        int n = sscanf(c->jump, "%d:%d-%d,%d-%d", &b->jumpP, &a, &b1, &cc, &d);
        if (n < 3 || b->jumpP <= 0) {
            fprintf(stderr, "oracle: jump=%s: want P:a-b[,c-d]\n", c->jump);
            exit(2);
        }
        b->jumpR[0] = a, b->jumpR[1] = b1, b->jumpR[2] = n >= 5 ? cc : 0, b->jumpR[3] = n >= 5 ? d : 0;
    }
}

static double dist2(const BotState *b, const Player *p, int i)
{
    double dx = (double)b->path[i][0] - p->posX, dz = (double)b->path[i][1] - p->posZ;
    return dx * dx + dz * dz;
}

/* World units (objects, balloons) -> the players' fixed point. */
static double dist2w(const Player *p, int x, int z)
{
    double dx = (double)x * 4096.0 - p->posX, dz = (double)z * 4096.0 - p->posZ;
    return dx * dx + dz * dz;
}

static int obj_x(int i) { return *(int *)((char *)g_objectStructArray + i * 0x44 + 0x20); }
static int obj_z(int i) { return *(int *)((char *)g_objectStructArray + i * 0x44 + 0x28); }
static int obj_hidden(int i) { return *(unsigned short *)((char *)g_objectStructArray + i * 0x44 + 0x2C) == 0xFFFF; }

/* Point target k (objects first, then the 17 balloon slots): 1 when it is still to be collected. */
static int point(const BotState *b, int k, int *x, int *z)
{
    if (k < b->ntgt) {
        if (!g_objectStructArray || obj_hidden(b->tgt[k])) return 0;
        *x = obj_x(b->tgt[k]), *z = obj_z(b->tgt[k]);
        return 1;
    }
    const int *bl = (const int *)(g_balloonArray + (k - b->ntgt) * 0x2C);
    if (bl[6] != 0x5F) return 0;
    *x = bl[0], *z = bl[2];
    return 1;
}

/* The line point nearest a world point. */
static int line_index(const BotState *b, int x, int z)
{
    int best = 0;
    double bd = -1;
    for (int i = 0; i < b->points; i++) {
        double dx = (double)b->path[i][0] - x * 4096.0, dz = (double)b->path[i][1] - z * 4096.0, d = dx * dx + dz * dz;
        if (bd < 0 || d < bd) bd = d, best = i;
    }
    return best;
}

/* A target point in the players' units, or 0 when no mode gives one this frame (follow the line).
 * Tokens, emeralds and balloons: followed on the line to the line point nearest them, then driven to directly;
 * a target not collected after 600 frames, or with the player stopped for 60, is left until the line has moved
 * 100 points past it. */
static int pick_target(BotState *b, const Player *p, double *tx, double *tz)
{
    const OracleCfg *c = oracle_cfg();
    double best = -1;
    if (c->chase) {
        /* The nearest runner: driven to directly within 700 units, else followed along the line in the shorter
         * direction (they run from the player along the course; a straight line meets walls). */
        const Player *near = NULL;
        for (int i = 1; i < 5; i++) {
            const Player *q = &g_playerBase[i];
            if (q->finishState == 2) continue;
            double dx = (double)q->posX - p->posX, dz = (double)q->posZ - p->posZ, d = dx * dx + dz * dz;
            if (best < 0 || d < best) best = d, near = q;
        }
        if (!near) return 0;
        if (best < 700.0 * 700.0 * 4096.0 * 4096.0) {
            *tx = near->posX, *tz = near->posZ;
            return 1;
        }
        if (b->at >= 0) {
            int off = (line_index(b, near->posX >> 12, near->posZ >> 12) - b->at + b->points) % b->points;
            b->dir = off <= b->points / 2 ? 1 : -1;
        }
        return 0;
    }
    const int n = b->ntgt + (c->balloons ? 17 : 0);
    if (!n || b->at < 0) return 0;
    int x, z;
    if (b->cur >= 0) {
        const int r = c->reach > 0 ? c->reach : 40;
        const int live = point(b, b->cur, &x, &z);
        b->still = (abs(p->posX - b->lastX) + abs(p->posZ - b->lastZ) < 4096 * 4) ? b->still + 1 : 0;
        const int done = !live || dist2w(p, x, z) < (double)r * r * 4096.0 * 4096.0;
        if (done || ++b->curFrames > 600 || b->still > 60) {
            oracle_log("bot: target %d %s after %d frames at frame %ld (player height %d)\n", b->cur,
                       !live ? "collected" : done ? "reached" : "left", b->curFrames, oracle_frame(), -p->posY >> 12);
            if (live) b->skipAt[b->cur] = done ? -1 : b->at + 1; /* reached: never again; left: after 100 points */
            b->cur = -1;
            b->ret = 1, b->retFrames = 0; /* back the way it came: the straight way to the line may be walled */
        }
    }
    b->lastX = p->posX, b->lastZ = p->posZ;
    if (!b->listed) {
        b->listed = 1;
        for (int k = 0; k < n; k++)
            if (point(b, k, &x, &z)) {
                int li = line_index(b, x, z);
                double dx = b->path[li][0] / 4096.0 - x, dz = b->path[li][1] / 4096.0 - z;
                oracle_log("bot: point %d at (%d, %d) height %d: line index %d, %.0f units off the line\n", k, x, z,
                           k < b->ntgt ? *(int *)((char *)g_objectStructArray + b->tgt[k] * 0x44 + 0x24)
                                       : ((const int *)(g_balloonArray + (k - b->ntgt) * 0x2C))[1],
                           li, sqrt(dx * dx + dz * dz));
            }
    }
    if (b->cur < 0) {
        const double rad = (c->detour > 0 ? c->detour : 2600) * 4096.0;
        for (int k = 0; k < n; k++) {
            if (!point(b, k, &x, &z)) continue;
            if (b->skipAt[k] < 0) continue;
            if (b->skipAt[k]) {
                int moved = (b->at - (b->skipAt[k] - 1) + b->points) % b->points;
                if (moved < 100) continue;
                b->skipAt[k] = 0;
            }
            int off = (line_index(b, x, z) - b->at + b->points) % b->points;
            if (c->approach && k == 0) { /* route.py: this target from this line point, whatever the distance */
                int d = (c->approach - 1 - b->at + b->points) % b->points;
                if (d <= 2 || d >= b->points - 2) best = 0, b->cur = 0;
                continue;
            }
            if (c->approach) continue;
            if (off > 6 && off < b->points - 30) continue; /* at its line point, or up to 30 points past it */
            double d = dist2w(p, x, z);
            if (d < rad * rad && (best < 0 || d < best)) best = d, b->cur = k;
        }
        if (b->cur >= 0) {
            b->curFrames = 0, b->still = 0;
            if (!b->ret) b->retX = p->posX, b->retY = p->posY, b->retZ = p->posZ; /* chained targets: the first one's start */
            oracle_log("bot: target %d at %.0f units\n", b->cur, sqrt(best) / 4096.0);
        }
    }
    if (b->cur < 0 && b->ret) {
        double dx = (double)b->retX - p->posX, dz = (double)b->retZ - p->posZ;
        /* back: near the detour's start in plan and at its height (a lower level under it is not back) */
        const int back = dx * dx + dz * dz < 150.0 * 150.0 * 4096.0 * 4096.0 && abs((b->retY - p->posY) >> 12) < 100;
        if (back || ++b->retFrames > 400) {
            b->ret = 0;
            b->rejoin = 1;
            if (back) oracle_log("bot: back on the line at frame %ld\n", oracle_frame());
            else oracle_log("bot: not back after 400 frames at frame %ld (%.0f units away, height %d)\n", oracle_frame(),
                            sqrt(dx * dx + dz * dz) / 4096.0, -p->posY >> 12);
            return 0;
        }
        *tx = b->retX, *tz = b->retZ;
        return 1;
    }
    if (b->cur < 0) return 0;
    point(b, b->cur, &x, &z);
    *tx = x * 4096.0, *tz = z * 4096.0;
    return 1;
}

unsigned short oracle_bot_pad_for(int playerIdx)
{
    if (playerIdx < 0 || playerIdx > 1) return 0;
    const OracleCfg *c = oracle_cfg();
    BotState *b = &s_bot[playerIdx];
    const char *pf = playerIdx == 0 ? c->path : c->path2;
    if (!b->path) load_path(b, pf);
    if (!oracle_in_race() || g_playerBase == NULL || g_demoMode != DEMO_NONE || oracle_frame() < c->from) return 0;
    if (g_introCountdown > 0) {
        b->at = -1;
        b->raceFrame = 0;
        return 0;
    }
    const Player *p = &g_playerBase[playerIdx];
    if (p->finishState != 0) return 0;
    b->raceFrame++;

    double tx, tz;
    if (!pick_target(b, p, &tx, &tz)) {
        /* Nearest point: anywhere at the start, then only a little ahead of the
         * last one, so the line cannot be re-joined backwards or across the course.
         * After a detour: a wider window, a little behind to far ahead. */
        int from = 0, n = b->points;
        if (b->at >= 0) {
            from = b->rejoin ? b->at - 20 + b->points : b->at;
            n = b->rejoin ? 320 : 12;
            if (c->chase) from = b->at - 12 + b->points, n = 25; /* chase: either direction along the line */
        }
        b->rejoin = 0;
        int best = from % b->points;
        double bd = dist2(b, p, best);
        for (int k = 1; k < n; k++) {
            int i = (from + k) % b->points;
            double d = dist2(b, p, i);
            if (d < bd) {
                bd = d;
                best = i;
            }
        }
        b->at = best;
        int look = c->lookahead > 0 ? c->lookahead : 4;
        int t = (best + look * b->dir + b->points) % b->points;
        tx = b->path[t][0], tz = b->path[t][1];
    }
    double dx = tx - p->posX, dz = tz - p->posZ;
    int want = (int)lround(atan2(dx, dz) * 4096.0 / 6.283185307179586) & 0xFFF;
    int err = (want - (p->angleYaw & 0xFFF)) & 0xFFF;
    if (err >= 2048) err -= 4096;

    unsigned short pad = 0;
    int dead = c->deadband > 0 ? c->deadband : 48;
    if (err > dead) pad |= PAD_RIGHT;
    else if (err < -dead) pad |= PAD_LEFT;
    if (abs(err) < 700) pad |= PAD_ACCEL;
    if (b->jumpP) {
        long m = b->raceFrame % b->jumpP;
        if ((m >= b->jumpR[0] && m < b->jumpR[1]) || (m >= b->jumpR[2] && m < b->jumpR[3])) pad |= PAD_JUMP;
    }
    /* tjump: the objects' triggers sit about a jump above the ground (3D, radius 128): jump on the way in */
    int ox, oz;
    if (c->tjump > 0 && b->cur >= 0 && !b->ret && point(b, b->cur, &ox, &oz) &&
        dist2w(p, ox, oz) < (double)c->tjump * c->tjump * 4096.0 * 4096.0 && b->raceFrame % 16 < 8)
        pad |= PAD_JUMP;
    return pad;
}

unsigned short oracle_bot_pad(void)
{
    return oracle_bot_pad_for(0);
}
