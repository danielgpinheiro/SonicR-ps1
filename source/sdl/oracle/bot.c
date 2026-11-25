/* Autopilot of the host oracle: produces pad words for player 1 that follow a
 * recorded line around the course (a polyline taken from a computer racer's
 * trace by `trace.py path`). It reads game state and writes only pad words, so
 * a run recorded with it replays as a plain input script. It exists to obtain
 * full-race input logs without a person at a window; it is not game logic.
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

static int (*s_path)[2];
static int s_points, s_at = -1;

enum { MAX_TARGETS = 32 };
static int s_tgt[MAX_TARGETS], s_ntgt;
static int s_cur = -1, s_curFrames, s_rejoin, s_dir = 1;
static double dist2w(const Player *p, int x, int z);
static int s_jumpP, s_jumpR[4];
static long s_raceFrame;

static void load_path(void)
{
    const OracleCfg *c = oracle_cfg();
    FILE *f = fopen(c->path, "r");
    if (!f) {
        fprintf(stderr, "oracle: cannot open path %s\n", c->path);
        exit(2);
    }
    int x, z, cap = 0;
    while (fscanf(f, "%d %d", &x, &z) == 2) {
        if (s_points == cap) {
            cap = cap ? cap * 2 : 1024;
            s_path = realloc(s_path, (size_t)cap * sizeof(*s_path));
        }
        s_path[s_points][0] = x;
        s_path[s_points][1] = z;
        s_points++;
    }
    fclose(f);
    if (s_points < 8) {
        fprintf(stderr, "oracle: path %s is too short\n", c->path);
        exit(2);
    }
    for (const char *t = c->targets; *t && s_ntgt < MAX_TARGETS;) {
        char *e;
        long v = strtol(t, &e, 0);
        if (e == t) break;
        s_tgt[s_ntgt++] = (int)v;
        t = *e == ',' ? e + 1 : e;
    }
    if (c->jump[0]) {
        int a = 0, b = 0, cc = 0, d = 0;
        int n = sscanf(c->jump, "%d:%d-%d,%d-%d", &s_jumpP, &a, &b, &cc, &d);
        if (n < 3 || s_jumpP <= 0) {
            fprintf(stderr, "oracle: jump=%s: want P:a-b[,c-d]\n", c->jump);
            exit(2);
        }
        s_jumpR[0] = a, s_jumpR[1] = b, s_jumpR[2] = n >= 5 ? cc : 0, s_jumpR[3] = n >= 5 ? d : 0;
    }
}

static double dist2(const Player *p, int i)
{
    double dx = (double)s_path[i][0] - p->posX, dz = (double)s_path[i][1] - p->posZ;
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
static int point(int k, int *x, int *z)
{
    if (k < s_ntgt) {
        if (!g_objectStructArray || obj_hidden(s_tgt[k])) return 0;
        *x = obj_x(s_tgt[k]), *z = obj_z(s_tgt[k]);
        return 1;
    }
    const int *b = (const int *)(g_balloonArray + (k - s_ntgt) * 0x2C);
    if (b[6] != 0x5F) return 0;
    *x = b[0], *z = b[2];
    return 1;
}

/* The line point nearest a world point. */
static int line_index(int x, int z)
{
    int best = 0;
    double bd = -1;
    for (int i = 0; i < s_points; i++) {
        double dx = (double)s_path[i][0] - x * 4096.0, dz = (double)s_path[i][1] - z * 4096.0, d = dx * dx + dz * dz;
        if (bd < 0 || d < bd) bd = d, best = i;
    }
    return best;
}

/* A target point in the players' units, or 0 when no mode gives one this frame (follow the line).
 * Tokens, emeralds and balloons: followed on the line to the line point nearest them, then driven to directly;
 * a target not collected after 600 frames, or with the player stopped for 60, is left until the line has moved
 * 100 points past it. */
static int s_skipAt[MAX_TARGETS + 17];
static int s_lastX, s_lastZ, s_still, s_listed, s_ret, s_retX, s_retY, s_retZ, s_retFrames;
static int pick_target(const Player *p, double *tx, double *tz)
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
        if (s_at >= 0) {
            int off = (line_index(near->posX >> 12, near->posZ >> 12) - s_at + s_points) % s_points;
            s_dir = off <= s_points / 2 ? 1 : -1;
        }
        return 0;
    }
    const int n = s_ntgt + (c->balloons ? 17 : 0);
    if (!n || s_at < 0) return 0;
    int x, z;
    if (s_cur >= 0) {
        const int r = c->reach > 0 ? c->reach : 40;
        const int live = point(s_cur, &x, &z);
        s_still = (abs(p->posX - s_lastX) + abs(p->posZ - s_lastZ) < 4096 * 4) ? s_still + 1 : 0;
        const int done = !live || dist2w(p, x, z) < (double)r * r * 4096.0 * 4096.0;
        if (done || ++s_curFrames > 600 || s_still > 60) {
            oracle_log("bot: target %d %s after %d frames at frame %ld (player height %d)\n", s_cur,
                       !live ? "collected" : done ? "reached" : "left", s_curFrames, oracle_frame(), -p->posY >> 12);
            if (live) s_skipAt[s_cur] = done ? -1 : s_at + 1; /* reached: never again; left: after 100 points */
            s_cur = -1;
            s_ret = 1, s_retFrames = 0; /* back the way it came: the straight way to the line may be walled */
        }
    }
    s_lastX = p->posX, s_lastZ = p->posZ;
    if (!s_listed) {
        s_listed = 1;
        for (int k = 0; k < n; k++)
            if (point(k, &x, &z)) {
                int li = line_index(x, z);
                double dx = s_path[li][0] / 4096.0 - x, dz = s_path[li][1] / 4096.0 - z;
                oracle_log("bot: point %d at (%d, %d) height %d: line index %d, %.0f units off the line\n", k, x, z,
                           k < s_ntgt ? *(int *)((char *)g_objectStructArray + s_tgt[k] * 0x44 + 0x24)
                                      : ((const int *)(g_balloonArray + (k - s_ntgt) * 0x2C))[1],
                           li, sqrt(dx * dx + dz * dz));
            }
    }
    if (s_cur < 0) {
        const double rad = (c->detour > 0 ? c->detour : 2600) * 4096.0;
        for (int k = 0; k < n; k++) {
            if (!point(k, &x, &z)) continue;
            if (s_skipAt[k] < 0) continue;
            if (s_skipAt[k]) {
                int moved = (s_at - (s_skipAt[k] - 1) + s_points) % s_points;
                if (moved < 100) continue;
                s_skipAt[k] = 0;
            }
            int off = (line_index(x, z) - s_at + s_points) % s_points;
            if (c->approach && k == 0) { /* route.py: this target from this line point, whatever the distance */
                int d = (c->approach - 1 - s_at + s_points) % s_points;
                if (d <= 2 || d >= s_points - 2) best = 0, s_cur = 0;
                continue;
            }
            if (c->approach) continue;
            if (off > 6 && off < s_points - 30) continue; /* at its line point, or up to 30 points past it */
            double d = dist2w(p, x, z);
            if (d < rad * rad && (best < 0 || d < best)) best = d, s_cur = k;
        }
        if (s_cur >= 0) {
            s_curFrames = 0, s_still = 0;
            if (!s_ret) s_retX = p->posX, s_retY = p->posY, s_retZ = p->posZ; /* chained targets: the first one's start */
            oracle_log("bot: target %d at %.0f units\n", s_cur, sqrt(best) / 4096.0);
        }
    }
    if (s_cur < 0 && s_ret) {
        double dx = (double)s_retX - p->posX, dz = (double)s_retZ - p->posZ;
        /* back: near the detour's start in plan and at its height (a lower level under it is not back) */
        const int back = dx * dx + dz * dz < 150.0 * 150.0 * 4096.0 * 4096.0 && abs((s_retY - p->posY) >> 12) < 100;
        if (back || ++s_retFrames > 400) {
            s_ret = 0;
            s_rejoin = 1;
            if (back) oracle_log("bot: back on the line at frame %ld\n", oracle_frame());
            else oracle_log("bot: not back after 400 frames at frame %ld (%.0f units away, height %d)\n", oracle_frame(),
                            sqrt(dx * dx + dz * dz) / 4096.0, -p->posY >> 12);
            return 0;
        }
        *tx = s_retX, *tz = s_retZ;
        return 1;
    }
    if (s_cur < 0) return 0;
    point(s_cur, &x, &z);
    *tx = x * 4096.0, *tz = z * 4096.0;
    return 1;
}

unsigned short oracle_bot_pad(void)
{
    const OracleCfg *c = oracle_cfg();
    if (!s_path) load_path();
    if (!oracle_in_race() || g_playerBase == NULL || g_demoMode != DEMO_NONE || oracle_frame() < c->from) return 0;
    if (g_introCountdown > 0) {
        s_at = -1;
        s_raceFrame = 0;
        return 0;
    }
    const Player *p = &g_playerBase[0];
    if (p->finishState != 0) return 0;
    s_raceFrame++;

    double tx, tz;
    if (!pick_target(p, &tx, &tz)) {
        /* Nearest point: anywhere at the start, then only a little ahead of the
         * last one, so the line cannot be re-joined backwards or across the course.
         * After a detour: a wider window, a little behind to far ahead. */
        int from = 0, n = s_points;
        if (s_at >= 0) {
            from = s_rejoin ? s_at - 20 + s_points : s_at;
            n = s_rejoin ? 320 : 12;
            if (c->chase) from = s_at - 12 + s_points, n = 25; /* chase: either direction along the line */
        }
        s_rejoin = 0;
        int best = from % s_points;
        double bd = dist2(p, best);
        for (int k = 1; k < n; k++) {
            int i = (from + k) % s_points;
            double d = dist2(p, i);
            if (d < bd) {
                bd = d;
                best = i;
            }
        }
        s_at = best;
        int look = c->lookahead > 0 ? c->lookahead : 4;
        int t = (best + look * s_dir + s_points) % s_points;
        tx = s_path[t][0], tz = s_path[t][1];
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
    if (s_jumpP) {
        long m = s_raceFrame % s_jumpP;
        if ((m >= s_jumpR[0] && m < s_jumpR[1]) || (m >= s_jumpR[2] && m < s_jumpR[3])) pad |= PAD_JUMP;
    }
    /* tjump: the objects' triggers sit about a jump above the ground (3D, radius 128): jump on the way in */
    int ox, oz;
    if (c->tjump > 0 && s_cur >= 0 && !s_ret && point(s_cur, &ox, &oz) &&
        dist2w(p, ox, oz) < (double)c->tjump * c->tjump * 4096.0 * 4096.0 && s_raceFrame % 16 < 8)
        pad |= PAD_JUMP;
    return pad;
}
