/* Host oracle (PS1 port, P02): per-tick census of what a frame draws.
 * Run key census=NAME -> <out>/NAME, one CSV row per race tick whose frame was drawn.
 * Counting only: nothing here feeds back into the game. */
#include <stdio.h>
#include <string.h>
#include "oracle.h"

static const char *const k_class[ORC_COUNT] = {
    "other", "sky", "water", "grid", "hud", "part", "dec", "ring", "char", "item", "shadow", "particle"
};

typedef struct {
    long prims;      /* primitives that reached the backend with some alpha */
    long verts;      /* their vertices (triangles of a fan = verts - 2 * prims) */
    long quads;      /* of them, 4-vertex ones */
    long hidden;     /* submitted with alpha 0 on every vertex (fully fogged): not drawn */
    long fog;        /* drawn with alpha below 255 on some vertex (fog band / blended) */
    long offscreen;  /* drawn but with no area inside the clip rectangle */
    double area;     /* covered pixels at 320x240, overdraw included */
} ClassCount;

static FILE *s_fp;
static int s_class;
static ClassCount s_c[ORC_COUNT];
static long s_obj[ORC_OBJ_COUNT];
static double s_below, s_band;   /* pixels at 320x240: below the horizon, and the reflection band in it */
static int s_views;

void oracle_census_class(int c) { s_class = c; }
void oracle_census_obj(int what) { s_obj[what]++; }

/* Sutherland-Hodgman against one edge of the clip rectangle. */
static int clip_edge(const double *in, int n, double *out, int axis, double lim, int keepLess)
{
    int m = 0;
    for (int i = 0; i < n; i++) {
        const double *a = in + 2 * i, *b = in + 2 * ((i + 1) % n);
        int ia = keepLess ? (a[axis] <= lim) : (a[axis] >= lim);
        int ib = keepLess ? (b[axis] <= lim) : (b[axis] >= lim);
        if (ia) { out[2 * m] = a[0]; out[2 * m + 1] = a[1]; m++; }
        if (ia != ib) {
            double t = (lim - a[axis]) / (b[axis] - a[axis]);
            out[2 * m] = a[0] + t * (b[0] - a[0]);
            out[2 * m + 1] = a[1] + t * (b[1] - a[1]);
            m++;
        }
    }
    return m;
}

void oracle_census_prim(const float *xy, int n, unsigned alphaMin, unsigned alphaMax,
                        int clipX0, int clipY0, int clipX1, int clipY1, int fbW, int fbH)
{
    if (!s_fp || n < 3) return;
    ClassCount *c = &s_c[s_class];
    if (alphaMax == 0) { c->hidden++; return; }
    c->prims++;
    c->verts += n;
    if (n == 4) c->quads++;
    if (alphaMin < 255) c->fog++;
    if (n > 12) n = 12;
    double a[64], b[64];
    for (int i = 0; i < n; i++) {
        double x = xy[2 * i], y = xy[2 * i + 1];
        if (!(x > -1e7 && x < 1e7 && y > -1e7 && y < 1e7)) { c->offscreen++; return; }
        a[2 * i] = x; a[2 * i + 1] = y;
    }
    int m = clip_edge(a, n, b, 0, (double)clipX0, 0);
    m = clip_edge(b, m, a, 0, (double)clipX1 + 1.0, 1);
    m = clip_edge(a, m, b, 1, (double)clipY0, 0);
    m = clip_edge(b, m, a, 1, (double)clipY1 + 1.0, 1);
    double s = 0;
    for (int i = 0; i < m; i++) {
        const double *p = a + 2 * i, *q = a + 2 * ((i + 1) % m);
        s += p[0] * q[1] - q[0] * p[1];
    }
    if (s < 0) s = -s;
    s = s * 0.5 * (320.0 * 240.0) / ((double)fbW * (double)fbH);
    if (s <= 0) c->offscreen++;
    c->area += s;
}

void oracle_census_view(int horizon, int top, int bottom, int left, int right, double bandH,
                        int screenW, int screenH, int hasWater)
{
    s_views++;
    if (!hasWater || screenW <= 0 || screenH <= 0) return;
    double y0 = horizon > top ? horizon : top;
    double h = (double)bottom - y0;
    double w = (double)right - (double)left;
    if (h <= 0 || w <= 0) return;
    double k = (320.0 * 240.0) / ((double)screenW * (double)screenH);
    double bh = (double)horizon + bandH - y0;      /* the band starts at the horizon line */
    if (bh > h) bh = h;
    if (bh < 0) bh = 0;
    s_below += w * h * k;
    s_band += w * bh * k;
}

void oracle_census_frame_end(void)
{
    const OracleCfg *cfg = oracle_cfg();
    uint32_t tick;
    if (cfg->census[0] && oracle_trace_pending(&tick)) {
        if (!s_fp) {
            char path[2200];
            snprintf(path, sizeof(path), "%s/%s", cfg->out, cfg->census);
            s_fp = fopen(path, "w");
            if (!s_fp) oracle_exit(2, "cannot write the census file");
            fprintf(s_fp, "tick,frame,race,obj_tested,obj_hidden,obj_far,obj_side,obj_drawn_part,obj_drawn_dec,"
                          "poly_seen,poly_far,poly_notex");
            for (int i = 0; i < ORC_COUNT; i++)
                fprintf(s_fp, ",%s_prims,%s_verts,%s_quads,%s_hidden,%s_fog,%s_off,%s_area", k_class[i],
                        k_class[i], k_class[i], k_class[i], k_class[i], k_class[i], k_class[i]);
            fputs(",views,below_area,band_area\n", s_fp);
        }
        {
            fprintf(s_fp, "%u,%ld,%d", tick, oracle_frame(), oracle_race_number());
            for (int i = 0; i < ORC_OBJ_COUNT; i++) fprintf(s_fp, ",%ld", s_obj[i]);
            for (int i = 0; i < ORC_COUNT; i++)
                fprintf(s_fp, ",%ld,%ld,%ld,%ld,%ld,%ld,%.0f", s_c[i].prims, s_c[i].verts, s_c[i].quads,
                        s_c[i].hidden, s_c[i].fog, s_c[i].offscreen, s_c[i].area);
            fprintf(s_fp, ",%d,%.0f,%.0f\n", s_views, s_below, s_band);
        }
    }
    memset(s_c, 0, sizeof(s_c));
    memset(s_obj, 0, sizeof(s_obj));
    s_below = s_band = 0;
    s_views = 0;
    s_class = ORC_OTHER;
}

void oracle_census_close(void)
{
    if (s_fp) { fclose(s_fp); s_fp = NULL; }
}

int oracle_far(int farClip)
{
    const OracleCfg *cfg = oracle_cfg();
    if (cfg->far_pct > 0 && cfg->far_pct != 100) {
        farClip = (int)((long)farClip * cfg->far_pct / 100);
    }
    static int s_last = -1;
    if (farClip != s_last) {
        s_last = farClip;
        oracle_log("far distance %d (far_pct %d)\n", farClip, cfg->far_pct > 0 ? cfg->far_pct : 100);
    }
    return farClip;
}
