/* Textured reference pictures (PS1 port, P09 WP0): `make ORACLE=1 REFPIC=1` -> build/oracle-pic/sonicr_oracle.
 *
 * The oracle's software backend (src/r_soft_backend.c) draws every primitive as its outline. This file is the
 * REFPIC build's raster instead: filled triangle fans with the GL backend's semantics (r_gl_backend.c,
 * render_gl.c), so `dump=` frames become pictures of the game's own draw calls to set the console's look against:
 *   - position: sx, sy in the game's 640 x 480 units (scaled to the framebuffer), depth sz linear in screen space,
 *     colour and texture coordinates perspective-correct through rhw (glVertex4f(sx w, sy w, sz w, w));
 *   - texture: nearest, clamped; the 32-bit sky override, else the pending RGBA image, else the 16-bit page
 *     (R5 G5 B5 at bits 15-11 / 10-6 / 4-0, green 6 bits when flagged, colour key 0,31,0 -> alpha 0 unless the
 *     page has none); a page without pixels draws untextured, as R_FlushState does;
 *   - MODULATE = texel x colour, ADD_SIGNED = texel + colour - 1/2 (alpha modulated in both);
 *   - alpha test GREATER alphaRef, depth LEQUAL / LESS / ALWAYS, depth write, blend none / alpha / one-one,
 *     the scissor rectangle; no culling (the GL backend disables it).
 * Only frames listed in `dump=` are rasterised (the others keep the backend's cheap path), so a whole race runs
 * at about the oracle's speed. The traces are the oracle's: nothing here is read by the game.
 * Not modelled: the GL texture cache's staleness (a page is sampled as it is now, not as last uploaded). */
#ifdef SONICR_REFPIC
#include "oracle.h"
#include "refpic.h"
#include "sonicr_types.h"
#include "sonicr_globals.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static float *s_zb;
static int s_zw, s_zh;
static long s_activeFrame = -2;
static int s_active;

static uint8_t s_noKey[52], s_green6[52];

int refpic_active(void)
{
    long f = oracle_frame();
    if (f != s_activeFrame) {
        s_activeFrame = f;
        s_active = 0;
        const char *p = oracle_cfg()->dump;
        while (*p) {
            char *end;
            long v = strtol(p, &end, 10);
            if (end == p) break;
            if (v == f) { s_active = 1; break; }
            p = *end ? end + 1 : end;
        }
    }
    return s_active;
}

void refpic_tex_flag(int tpage, int what, int on)
{
    if (tpage < 0 || tpage >= 52) return;
    if (what == REFPIC_NOKEY) s_noKey[tpage] = (uint8_t)on;
    else s_green6[tpage] = (uint8_t)on;
}

void refpic_clear(uint32_t *fb, int w, int h, int colour)
{
    if (s_zw != w || s_zh != h || !s_zb) {
        free(s_zb);
        s_zb = (float *)malloc((size_t)w * (size_t)h * sizeof(float));
        s_zw = w, s_zh = h;
    }
    for (int i = 0; i < w * h; i++) s_zb[i] = 1.0f;
    if (colour && fb) memset(fb, 0, (size_t)w * (size_t)h * 4);
}

/* texel (r, g, b, a) of page tp at (u, v) in 0..1 */
static uint32_t texel(int tp, float u, float v)
{
    int w = g_tpageWidth[tp] ? g_tpageWidth[tp] : 256, h = g_tpageHeight[tp] ? g_tpageHeight[tp] : 256;
    const unsigned char *rgba = refpic_soft_rgba8(tp);
    int pw = 0, ph = 0;
    const unsigned char *pend = rgba ? NULL : refpic_soft_pending(tp, &pw, &ph);
    if (pend && pw > 0 && ph > 0) w = pw, h = ph, rgba = pend;
    int x = (int)floorf(u * (float)w), y = (int)floorf(v * (float)h);
    x = x < 0 ? 0 : x >= w ? w - 1 : x;
    y = y < 0 ? 0 : y >= h ? h - 1 : y;
    if (rgba) {
        const unsigned char *p = rgba + ((size_t)y * (size_t)w + (size_t)x) * 4;
        return (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2] | (uint32_t)p[3] << 24;
    }
    unsigned short px = ((const unsigned short *)g_tpagePixelBuf[tp])[y * w + x];
    unsigned r5 = (px >> 11) & 31, g5 = (px >> 6) & 31, b5 = px & 31, g8;
    if (s_green6[tp]) {
        unsigned g6 = (px >> 5) & 63;
        g8 = (g6 << 2) | (g6 >> 4);
    }
    else g8 = (g5 << 3) | (g5 >> 2);
    unsigned a = (!s_noKey[tp] && IS_COLOR_KEY_RGB5(r5, g5, b5)) ? 0 : 255;
    return (uint32_t)a << 24 | ((r5 << 3) | (r5 >> 2)) << 16 | g8 << 8 | ((b5 << 3) | (b5 >> 2));
}

static inline int clamp255(int v) { return v < 0 ? 0 : v > 255 ? 255 : v; }

typedef struct { float x, y, z, w, r, g, b, a, u, v; } PV; /* r..v pre-multiplied by w (= rhw) */

static void tri(uint32_t *fb, int fw, const PV *p0, const PV *p1, const PV *p2, const RefpicState *st, int tp)
{
    float area = (p1->x - p0->x) * (p2->y - p0->y) - (p2->x - p0->x) * (p1->y - p0->y);
    if (!(fabsf(area) > 1e-6f) || !isfinite(area)) return;
    float minx = fminf(p0->x, fminf(p1->x, p2->x)), maxx = fmaxf(p0->x, fmaxf(p1->x, p2->x));
    float miny = fminf(p0->y, fminf(p1->y, p2->y)), maxy = fmaxf(p0->y, fmaxf(p1->y, p2->y));
    int x0 = (int)ceilf(minx - 0.5f), x1 = (int)floorf(maxx - 0.5f);
    int y0 = (int)ceilf(miny - 0.5f), y1 = (int)floorf(maxy - 0.5f);
    if (x0 < st->cx0) x0 = st->cx0;
    if (y0 < st->cy0) y0 = st->cy0;
    if (x1 > st->cx1) x1 = st->cx1;
    if (y1 > st->cy1) y1 = st->cy1;
    if (x0 > x1 || y0 > y1) return;
    const float inv = 1.0f / area;
    for (int y = y0; y <= y1; y++) {
        const float py = (float)y + 0.5f;
        for (int x = x0; x <= x1; x++) {
            const float px = (float)x + 0.5f;
            float b0 = ((p1->x - px) * (p2->y - py) - (p2->x - px) * (p1->y - py)) * inv;
            float b1 = ((p2->x - px) * (p0->y - py) - (p0->x - px) * (p2->y - py)) * inv;
            float b2 = 1.0f - b0 - b1;
            if (b0 < -1e-6f || b1 < -1e-6f || b2 < -1e-6f) continue; /* outside (centres on an edge: both sides) */
            const float z = b0 * p0->z + b1 * p1->z + b2 * p2->z;
            const int zi = y * fw + x;
            if (st->depthTest) {
                const float d = s_zb[zi];
                if (st->depthFunc == 0 ? !(z <= d) : st->depthFunc == 1 ? !(z < d) : 0) continue;
            }
            const float w = b0 * p0->w + b1 * p1->w + b2 * p2->w;
            const float iw = w != 0.0f ? 1.0f / w : 0.0f;
#define ATTR(f) ((b0 * p0->f + b1 * p1->f + b2 * p2->f) * iw)
            int cr = (int)lrintf(ATTR(r)), cg = (int)lrintf(ATTR(g)), cb = (int)lrintf(ATTR(b)), ca = (int)lrintf(ATTR(a));
            int r = cr, g = cg, b = cb, a = ca;
            if (tp >= 0) {
                uint32_t t = texel(tp, ATTR(u), ATTR(v));
                int tr = (t >> 16) & 255, tg = (t >> 8) & 255, tb = t & 255, ta = t >> 24;
                if (st->texEnv == 1) r = clamp255(tr + cr - 128), g = clamp255(tg + cg - 128), b = clamp255(tb + cb - 128);
                else r = tr * cr / 255, g = tg * cg / 255, b = tb * cb / 255;
                a = ta * ca / 255;
            }
#undef ATTR
            if (st->alphaTest && !((float)a / 255.0f > st->alphaRef)) continue;
            uint32_t *dp = &fb[zi];
            const int dr = (*dp >> 16) & 255, dg = (*dp >> 8) & 255, db = *dp & 255;
            if (st->blend == 1) {
                r = (r * a + dr * (255 - a)) / 255, g = (g * a + dg * (255 - a)) / 255, b = (b * a + db * (255 - a)) / 255;
            }
            else if (st->blend == 2) {
                r = clamp255(r + dr), g = clamp255(g + dg), b = clamp255(b + db);
            }
            *dp = 0xFF000000u | (uint32_t)clamp255(r) << 16 | (uint32_t)clamp255(g) << 8 | (uint32_t)clamp255(b);
            if (st->depthTest && st->depthWrite) s_zb[zi] = z; /* GL: no depth writes with the test off */
        }
    }
}

void refpic_fan(uint32_t *fb, int fw, int fh, float sclX, float sclY, const RenderVertex *v, int n,
                const RefpicState *st)
{
    if (!fb || n < 3) return;
    if (s_zw != fw || s_zh != fh || !s_zb) refpic_clear(NULL, fw, fh, 0);
    int tp = st->tex;
    if (tp < 0 || tp >= 52 || g_tpagePixelBuf[tp] == NULL) tp = -1;
    PV p[16];
    if (n > 16) n = 16;
    for (int i = 0; i < n; i++) {
        const float w = v[i].rhw > 0.0f ? v[i].rhw : 1.0f;
        if (!isfinite(v[i].sx) || !isfinite(v[i].sy)) return;
        p[i].x = v[i].sx * sclX, p[i].y = v[i].sy * sclY, p[i].z = v[i].sz, p[i].w = w;
        const uint32_t c = v[i].color;
        p[i].a = (float)(c >> 24) * w, p[i].r = (float)((c >> 16) & 255) * w;
        p[i].g = (float)((c >> 8) & 255) * w, p[i].b = (float)(c & 255) * w;
        p[i].u = v[i].u * w, p[i].v = v[i].v * w;
    }
    for (int i = 1; i + 1 < n; i++) tri(fb, fw, &p[0], &p[i], &p[i + 1], st, tp);
}
#endif /* SONICR_REFPIC */
