/* occl: occlusion estimate over a camera path (P05c WP0). Driven by occl.py, which documents it.
 * usage: occl scene.bin CAMn.BIN farPercent step [-v] */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 320
#define H 240
#define NEAR 16

typedef struct { uint16_t obj; uint8_t occ, nv; int32_t v[4][3]; } Face;
typedef struct { int32_t x, y, z; int16_t m[9]; uint16_t farClip; } Cam;

static float zb[W * H];

static int cmpi(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

/* rasterise triangle (screen x, y, 1/z); mode 0 writes depth, mode 1 returns 1 when a pixel reaches the buffer */
static int tri(const float *a, const float *b, const float *c, int mode) {
    float area = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]);
    if (fabsf(area) < 1e-6f) return 0;
    int x0 = (int)floorf(fminf(a[0], fminf(b[0], c[0]))), x1 = (int)ceilf(fmaxf(a[0], fmaxf(b[0], c[0])));
    int y0 = (int)floorf(fminf(a[1], fminf(b[1], c[1]))), y1 = (int)ceilf(fmaxf(a[1], fmaxf(b[1], c[1])));
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > W - 1) x1 = W - 1;
    if (y1 > H - 1) y1 = H - 1;
    float inv = 1.0f / area;
    int any = 0;
    for (int y = y0; y <= y1; y++) {
        float fy = y + 0.5f;
        for (int x = x0; x <= x1; x++) {
            float fx = x + 0.5f;
            float w0 = ((b[0] - fx) * (c[1] - fy) - (c[0] - fx) * (b[1] - fy)) * inv;
            float w1 = ((c[0] - fx) * (a[1] - fy) - (a[0] - fx) * (c[1] - fy)) * inv;
            float w2 = 1.0f - w0 - w1;
            if (w0 < 0 || w1 < 0 || w2 < 0) continue;
            any = 1;
            float iz = w0 * a[2] + w1 * b[2] + w2 * c[2];
            float *p = &zb[y * W + x];
            if (mode == 0) {
                if (iz > *p) *p = iz;
            } else if (iz >= *p * 0.995f) {
                return 1;
            }
        }
    }
    /* a face that covers no pixel centre: count it as seen (conservative) */
    return mode == 1 && !any ? 1 : 0;
}

/* 0 = not drawn by the console, 1 = drawn (screen points in s), 2 = near the eye (the clip path draws it) */
static int project(const Face *f, const Cam *c, int32_t far, float s[4][3]) {
    int minx = 1, maxx = 1, miny = 1, maxy = 1, near = 0;
    float lx = 1e9f, hx = -1e9f, ly = 1e9f, hy = -1e9f;
    for (int i = 0; i < f->nv; i++) {
        int64_t dx = f->v[i][0] - c->x, dy = f->v[i][1] - c->y, dz = f->v[i][2] - c->z;
        int64_t cx = (c->m[0] * dx + c->m[2] * dz) >> 12;
        int64_t cy = (c->m[3] * dx + c->m[4] * dy + c->m[5] * dz) >> 12;
        int64_t cz = (c->m[6] * dx + c->m[7] * dy + c->m[8] * dz) >> 12;
        if (cz > far) return 0;
        if (cz <= NEAR) { near = 1; continue; }
        s[i][0] = 160.0f + 256.0f * (float)cx / (float)cz;
        s[i][1] = 120.0f - 256.0f * (float)cy / (float)cz;
        s[i][2] = 1.0f / (float)cz;
        lx = fminf(lx, s[i][0]); hx = fmaxf(hx, s[i][0]);
        ly = fminf(ly, s[i][1]); hy = fmaxf(hy, s[i][1]);
    }
    (void)minx; (void)maxx; (void)miny; (void)maxy;
    if (near) return 2;
    if (hx < 0 || lx >= W || hy < 0 || ly >= H) return 0;
    return 1;
}

int main(int argc, char **argv) {
    if (argc < 5) { fprintf(stderr, "usage: occl scene camfile far step [-v]\n"); return 2; }
    int farPct = atoi(argv[3]), step = atoi(argv[4]), verbose = argc > 5;
    FILE *fs = fopen(argv[1], "rb");
    if (!fs) { perror(argv[1]); return 1; }
    char mag[4]; uint32_t no, nf;
    if (fread(mag, 4, 1, fs) != 1 || fread(&no, 4, 1, fs) != 1 || fread(&nf, 4, 1, fs) != 1) return 1;
    uint8_t (*obj)[2] = malloc(no * 2);
    if (fread(obj, 2, no, fs) != no) return 1;
    Face *fa = calloc(nf, sizeof(Face));
    for (uint32_t i = 0; i < nf; i++) {
        uint16_t o; uint8_t occ, nv;
        if (fread(&o, 2, 1, fs) != 1 || fread(&occ, 1, 1, fs) != 1 || fread(&nv, 1, 1, fs) != 1) return 1;
        fa[i].obj = o; fa[i].occ = occ; fa[i].nv = nv;
        if (fread(fa[i].v, 4, 12, fs) != 12) return 1;
    }
    fclose(fs);
    FILE *fc = fopen(argv[2], "rb");
    if (!fc) { perror(argv[2]); return 1; }
    char cm[4]; uint32_t cnt, course, zero;
    if (fread(cm, 4, 1, fc) != 1 || fread(&cnt, 4, 1, fc) != 1 || fread(&course, 4, 1, fc) != 1 ||
        fread(&zero, 4, 1, fc) != 1) return 1;
    Cam *cams = malloc(cnt * sizeof(Cam));
    for (uint32_t i = 0; i < cnt; i++) {
        uint8_t row[32];
        if (fread(row, 32, 1, fc) != 1) return 1;
        memcpy(&cams[i].x, row, 12);
        memcpy(cams[i].m, row + 12, 18);
        memcpy(&cams[i].farClip, row + 30, 2);
    }
    fclose(fc);

    uint8_t *state = malloc(no);    /* bit0 in view, bit1 seen */
    int *drawnF = malloc(no * sizeof(int));
    int nfr = 0, cap = cnt / step + 2;
    int *pctF = malloc(cap * sizeof(int)), *hidF = malloc(cap * sizeof(int)), *hidD = malloc(cap * sizeof(int));
    int *pctO = malloc(cap * sizeof(int));
    long sumF = 0, sumH = 0, sumO = 0, sumHO = 0, sumHD = 0, sumDF = 0;
    float (*scr)[4][3] = malloc(nf * sizeof(*scr));
    uint8_t *pr = malloc(nf);
    for (uint32_t k = 0; k < cnt; k += step) {
        const Cam *c = &cams[k];
        int32_t far = (int32_t)c->farClip * 8 * farPct / 100;
        memset(state, 0, no);
        memset(drawnF, 0, no * sizeof(int));
        for (int i = 0; i < W * H; i++) zb[i] = 0.0f;
        for (uint32_t i = 0; i < nf; i++) {
            pr[i] = (uint8_t)project(&fa[i], c, far, scr[i]);
            if (!pr[i]) continue;
            state[fa[i].obj] |= 1;
            drawnF[fa[i].obj]++;
            if (pr[i] == 2) state[fa[i].obj] |= 2;
            else if (fa[i].occ) {
                tri(scr[i][0], scr[i][1], scr[i][2], 0);
                if (fa[i].nv == 4) tri(scr[i][0], scr[i][2], scr[i][3], 0);
            }
        }
        for (uint32_t i = 0; i < nf; i++) {
            if (pr[i] != 1 || (state[fa[i].obj] & 2)) continue;
            if (tri(scr[i][0], scr[i][1], scr[i][2], 1) ||
                (fa[i].nv == 4 && tri(scr[i][0], scr[i][2], scr[i][3], 1)))
                state[fa[i].obj] |= 2;
        }
        int tf = 0, hf = 0, to = 0, ho = 0, hd = 0, df = 0;
        for (uint32_t o = 0; o < no; o++) {
            if (!(state[o] & 1)) continue;
            to++;
            tf += drawnF[o];
            if (obj[o][0]) df += drawnF[o];
            if (!(state[o] & 2)) { ho++; hf += drawnF[o]; if (obj[o][0]) hd += drawnF[o]; }
        }
        pctF[nfr] = tf ? hf * 1000 / tf : 0;
        pctO[nfr] = to ? ho * 1000 / to : 0;
        hidF[nfr] = hf;
        hidD[nfr] = hd;
        nfr++;
        sumF += tf; sumH += hf; sumO += to; sumHO += ho; sumHD += hd; sumDF += df;
        if (verbose) printf("frame %5u: objects %4d hidden %4d, faces %5d hidden %5d (deco %5d)\n", k, to, ho, tf, hf, hd);
    }
    qsort(pctF, nfr, sizeof(int), cmpi);
    qsort(pctO, nfr, sizeof(int), cmpi);
    qsort(hidF, nfr, sizeof(int), cmpi);
    printf("%d frames (every %d of %u), far %d %%\n", nfr, step, cnt, farPct);
    printf("in view per frame: %.0f objects, %.0f faces (decorations %.0f)\n", (double)sumO / nfr,
           (double)sumF / nfr, (double)sumDF / nfr);
    printf("hidden objects: lap %.1f %%, median %.1f %%, 95th %.1f %%\n", 100.0 * sumHO / sumO,
           pctO[nfr / 2] / 10.0, pctO[nfr * 95 / 100] / 10.0);
    printf("hidden faces:   lap %.1f %% (decorations %.1f %% of theirs), median %.1f %%, 5th %.1f %%, 95th %.1f %%\n",
           100.0 * sumH / sumF, sumDF ? 100.0 * sumHD / sumDF : 0.0, pctF[nfr / 2] / 10.0, pctF[nfr * 5 / 100] / 10.0,
           pctF[nfr * 95 / 100] / 10.0);
    printf("hidden faces per frame: median %d, 95th %d\n", hidF[nfr / 2], hidF[nfr * 95 / 100]);
    return 0;
}
