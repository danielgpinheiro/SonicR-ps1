/* Autopilot of the host oracle: produces pad words for player 1 that follow a
 * recorded line around the course (a polyline taken from a computer racer's
 * trace by `trace.py path`). It reads game state and writes only pad words, so
 * a run recorded with it replays as a plain input script. It exists to obtain
 * full-race input logs without a person at a window; it is not game logic. */
#include "oracle.h"
#include "pad_bits.h"
#include "sonicr_types.h"
#include "sonicr_globals.h"
#include "player_struct.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static int (*s_path)[2];
static int s_points, s_at = -1;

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
}

static double dist2(const Player *p, int i)
{
    double dx = (double)s_path[i][0] - p->posX, dz = (double)s_path[i][1] - p->posZ;
    return dx * dx + dz * dz;
}

unsigned short oracle_bot_pad(void)
{
    const OracleCfg *c = oracle_cfg();
    if (!s_path) load_path();
    if (!oracle_in_race() || g_playerBase == NULL || g_demoMode != DEMO_NONE) return 0;
    if (g_introCountdown > 0) {
        s_at = -1;
        return 0;
    }
    const Player *p = &g_playerBase[0];
    if (p->finishState != 0) return 0;

    /* Nearest point: anywhere at the start, then only a little ahead of the
     * last one, so the line cannot be re-joined backwards or across the course. */
    int from = 0, n = s_points;
    if (s_at >= 0) {
        from = s_at;
        n = 12;
    }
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
    int t = (best + look) % s_points;
    double dx = (double)s_path[t][0] - p->posX, dz = (double)s_path[t][1] - p->posZ;
    int want = (int)lround(atan2(dx, dz) * 4096.0 / 6.283185307179586) & 0xFFF;
    int err = (want - (p->angleYaw & 0xFFF)) & 0xFFF;
    if (err >= 2048) err -= 4096;

    unsigned short pad = 0;
    int dead = c->deadband > 0 ? c->deadband : 48;
    if (err > dead) pad |= PAD_RIGHT;
    else if (err < -dead) pad |= PAD_LEFT;
    if (abs(err) < 700) pad |= PAD_ACCEL;
    return pad;
}
