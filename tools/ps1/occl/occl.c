/* occl: occlusion estimate over a camera path (P05c WP0). Driven by occl.py, which documents it.
 * usage: occl scene.bin CAMn.BIN farPercent step [-v] */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define W 320
#define H 240
static int gW = W, gH = H;
#define NEAR 16

typedef struct { uint16_t obj; uint8_t occ, nv; int32_t v[4][3]; } Face;
typedef struct { int32_t x, y, z; int16_t m[9]; uint16_t farClip; } Cam;

static float zb[W * H];
static int32_t g_objMinZ[65536]; /* nearest vertex depth of each object in this frame */

static int cmpi(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

/* rasterise triangle (screen x, y, 1/z); mode 0 writes depth, mode 1 returns 1 when a pixel reaches the buffer */
static int tri(const float *a, const float *b, const float *c, int mode) {
    float area = (b[0] - a[0]) * (c[1] - a[1]) - (c[0] - a[0]) * (b[1] - a[1]);
    if (fabsf(area) < 1e-6f) return 0;
    int x0 = (int)floorf(fminf(a[0], fminf(b[0], c[0]))), x1 = (int)ceilf(fmaxf(a[0], fmaxf(b[0], c[0])));
    int y0 = (int)floorf(fminf(a[1], fminf(b[1], c[1]))), y1 = (int)ceilf(fmaxf(a[1], fmaxf(b[1], c[1])));
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > gW - 1) x1 = gW - 1;
    if (y1 > gH - 1) y1 = gH - 1;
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
            float *p = &zb[y * gW + x];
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
        if (cz < g_objMinZ[f->obj]) g_objMinZ[f->obj] = (int32_t)cz;
        if (cz > far) return 0;
        if (cz <= NEAR) { near++; continue; }
        s[i][0] = 160.0f + 256.0f * (float)cx / (float)cz;
        s[i][1] = 120.0f - 256.0f * (float)cy / (float)cz;
        s[i][2] = 1.0f / (float)cz;
        lx = fminf(lx, s[i][0]); hx = fmaxf(hx, s[i][0]);
        ly = fminf(ly, s[i][1]); hy = fmaxf(hy, s[i][1]);
    }
    (void)minx; (void)maxx; (void)miny; (void)maxy;
    if (near == f->nv) return 0; /* wholly behind the near limit: nothing to draw */
    if (near) return 2;
    if (hx < 0 || lx >= W || hy < 0 || ly >= H) return 0;
    return 1;
}

/* PVS estimate (-pvs S): what a cell of S x S world units (x, z) could store. Every object seen from any of the
 * cell's sample positions, in any direction (six 90-degree views, 128 x 128), within the far distance. */
#define CS 128
static void cubeVisible(const Face *fa, uint32_t nf, const float pos[3], float far, uint8_t *vis, float (*scr)[4][3],
                        uint8_t *pr) {
    static const float dirs[6][3][3] = { /* rows: right, up, forward */
        {{0, 0, -1}, {0, 1, 0}, {1, 0, 0}},  {{0, 0, 1}, {0, 1, 0}, {-1, 0, 0}}, {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}},
        {{-1, 0, 0}, {0, 1, 0}, {0, 0, -1}}, {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}}, {{1, 0, 0}, {0, 0, 1}, {0, -1, 0}}};
    gW = gH = CS;
    for (int d = 0; d < 6; d++) {
        const float (*R)[3] = dirs[d];
        for (int i = 0; i < CS * CS; i++) zb[i] = 0.0f;
        for (uint32_t i = 0; i < nf; i++) {
            const Face *f = &fa[i];
            int near = 0, out = 0;
            float lx = 1e9f, hx = -1e9f, ly = 1e9f, hy = -1e9f;
            pr[i] = 0;
            for (int k = 0; k < f->nv; k++) {
                float dx = f->v[k][0] - pos[0], dy = f->v[k][1] - pos[1], dz = f->v[k][2] - pos[2];
                float cx = R[0][0] * dx + R[0][1] * dy + R[0][2] * dz;
                float cy = R[1][0] * dx + R[1][1] * dy + R[1][2] * dz;
                float cz = R[2][0] * dx + R[2][1] * dy + R[2][2] * dz;
                if (sqrtf(dx * dx + dy * dy + dz * dz) > far * 1.27f) out = 1; /* the view frustum reaches 1.27 x far off axis */
                if (cz <= NEAR) { near++; continue; }
                scr[i][k][0] = CS / 2 + (CS / 2) * cx / cz;
                scr[i][k][1] = CS / 2 - (CS / 2) * cy / cz;
                scr[i][k][2] = 1.0f / cz;
                lx = fminf(lx, scr[i][k][0]); hx = fmaxf(hx, scr[i][k][0]);
                ly = fminf(ly, scr[i][k][1]); hy = fmaxf(hy, scr[i][k][1]);
            }
            if (out || near == f->nv) continue;
            if (near) { if (near < f->nv) vis[f->obj] = 1; continue; }
            if (hx < 0 || lx >= CS || hy < 0 || ly >= CS) continue;
            pr[i] = 1;
            if (f->occ) {
                tri(scr[i][0], scr[i][1], scr[i][2], 0);
                if (f->nv == 4) tri(scr[i][0], scr[i][2], scr[i][3], 0);
            }
        }
        for (uint32_t i = 0; i < nf; i++) {
            if (pr[i] != 1 || vis[fa[i].obj]) continue;
            if (tri(scr[i][0], scr[i][1], scr[i][2], 1) || (fa[i].nv == 4 && tri(scr[i][0], scr[i][2], scr[i][3], 1)))
                vis[fa[i].obj] = 1;
        }
    }
    gW = W;
    gH = H;
}

int main(int argc, char **argv) {
    if (argc < 5) { fprintf(stderr, "usage: occl scene camfile far step [-v]\n"); return 2; }
    int farPct = atoi(argv[3]), step = atoi(argv[4]), verbose = 0, pvs = 0;
    for (int a = 5; a < argc; a++) {
        if (!strcmp(argv[a], "-v")) verbose = 1;
        if (!strcmp(argv[a], "-pvs") && a + 1 < argc) pvs = atoi(argv[++a]);
    }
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
    static long lodF[4], impF[4], impO[4];
    long sumF = 0, sumH = 0, sumO = 0, sumHO = 0, sumHD = 0, sumDF = 0;
    float (*scr)[4][3] = malloc(nf * sizeof(*scr));
    uint8_t *pr = malloc(nf);
    /* cells touched by the path (x, z), each with its camera heights; a 3 x 3 grid of samples at the lowest and
     * highest camera height, plus every path position in it */
    int32_t mnx = 1 << 30, mnz = 1 << 30;
    for (uint32_t k = 0; k < cnt; k++) { if (cams[k].x < mnx) mnx = cams[k].x; if (cams[k].z < mnz) mnz = cams[k].z; }
    int ncell = 0, cellOfCam[100000];
    int32_t cellKey[4096], cellY0[4096], cellY1[4096];
    uint8_t *cellVis = NULL;
    if (pvs) {
        for (uint32_t k = 0; k < cnt; k++) {
            int32_t key = ((cams[k].x - mnx) / pvs) * 4096 + (cams[k].z - mnz) / pvs, j;
            for (j = 0; j < ncell && cellKey[j] != key; j++) {}
            if (j == ncell) { cellKey[j] = key; cellY0[j] = cellY1[j] = cams[k].y; ncell++; }
            if (cams[k].y < cellY0[j]) cellY0[j] = cams[k].y;
            if (cams[k].y > cellY1[j]) cellY1[j] = cams[k].y;
            cellOfCam[k] = j;
        }
        cellVis = calloc((size_t)ncell * no, 1);
        for (int j = 0; j < ncell; j++) {
            const float far = (float)cams[0].farClip * 8 * farPct / 100;
            const float x0 = mnx + (float)(cellKey[j] / 4096) * pvs, z0 = mnz + (float)(cellKey[j] % 4096) * pvs;
            for (int sy = 0; sy < 2; sy++)
                for (int sx = 0; sx < 3; sx++)
                    for (int sz = 0; sz < 3; sz++) {
                        const float pos[3] = {x0 + pvs * (0.05f + 0.45f * sx), sy ? cellY1[j] : cellY0[j],
                                              z0 + pvs * (0.05f + 0.45f * sz)};
                        cubeVisible(fa, nf, pos, far, cellVis + (size_t)j * no, scr, pr);
                    }
        }
        for (uint32_t k = 0; k < cnt; k++) {
            const float pos[3] = {(float)cams[k].x, (float)cams[k].y, (float)cams[k].z};
            const float far = (float)cams[k].farClip * 8 * farPct / 100;
            cubeVisible(fa, nf, pos, far, cellVis + (size_t)cellOfCam[k] * no, scr, pr);
        }
        long bits = 0;
        for (long i = 0; i < (long)ncell * no; i++) bits += !cellVis[i];
        printf("pvs: cells of %d units, %d cells touched, %ld object-cell pairs hidden of %ld (%.0f bytes as bitsets)\n",
               pvs, ncell, bits, (long)ncell * no, (double)ncell * no / 8);
    }
    long pvsF = 0, pvsHeavyF = 0, heavyF = 0;
    for (uint32_t k = 0; k < cnt; k += step) {
        const Cam *c = &cams[k];
        int32_t far = (int32_t)c->farClip * 8 * farPct / 100;
        memset(state, 0, no);
        for (uint32_t o = 0; o < no; o++) g_objMinZ[o] = 0x7fffffff;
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
        for (int b = 0; b < 4; b++) { /* decoration faces in objects wholly past 30 / 40 / 50 / 60 % of far */
            static const int pc[4] = {30, 40, 50, 60};
            for (uint32_t o = 0; o < no; o++)
                if ((state[o] & 1) && obj[o][0] && g_objMinZ[o] * 100 > far * pc[b]) {
                    lodF[b] += drawnF[o];
                    if (obj[o][0] == 2) { impF[b] += drawnF[o]; impO[b]++; }
                }
        }
        if (pvs) {
            const uint8_t *cv = cellVis + (size_t)cellOfCam[k] * no;
            int pf = 0, tv = 0;
            for (uint32_t o = 0; o < no; o++) {
                if (!(state[o] & 1)) continue;
                tv += drawnF[o];
                if (!cv[o]) {
                    pf += drawnF[o];
                    if (state[o] & 2) { fprintf(stderr, "pvs: frame %u object %u seen but not in its cell's set\n", k, o); }
                }
            }
            pvsF += pf;
            if (tv >= 1000) { pvsHeavyF += pf; heavyF += tv; }
        }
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
    printf("decoration faces in view in pieces wholly past 30/40/50/60 %% of far: %.0f / %.0f / %.0f / %.0f per frame (of %.0f)\n",
           (double)lodF[0] / nfr, (double)lodF[1] / nfr, (double)lodF[2] / nfr, (double)lodF[3] / nfr, (double)sumDF / nfr);
    if (pvs) printf("pvs: faces in view the cell's set removes: %.1f %% (frames with >= 1000 faces in view: %.1f %%)\n",
                    100.0 * pvsF / sumF, heavyF ? 100.0 * pvsHeavyF / heavyF : 0.0);
    printf("of them in whole decorations (impostor candidates): %.0f / %.0f / %.0f / %.0f faces in %.1f / %.1f / %.1f / %.1f decorations\n",
           (double)impF[0] / nfr, (double)impF[1] / nfr, (double)impF[2] / nfr, (double)impF[3] / nfr,
           (double)impO[0] / nfr, (double)impO[1] / nfr, (double)impO[2] / nfr, (double)impO[3] / nfr);
    printf("hidden faces per frame: median %d, 95th %d\n", hidF[nfr / 2], hidF[nfr * 95 / 100]);
    return 0;
}
