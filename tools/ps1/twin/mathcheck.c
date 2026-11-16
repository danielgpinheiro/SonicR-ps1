/*
 * mathcheck.c — host check of source/ps1/sr_imath.c against the oracle's arithmetic (P06 WP4, plan D25).
 * Every routine is compared with the double / float expression it replaces, on the oracle's compiler settings
 * (clang, -ffp-contract=off): exhaustive where the range allows it, else edges plus random sweeps.
 *   cc -O2 -ffp-contract=off -Isource/ps1 tools/ps1/twin/mathcheck.c source/ps1/sr_imath.c -lm -o build/mathcheck
 *   build/mathcheck [millions]      exit 0 when every case agrees
 */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sr_imath.h"

static uint64_t s_rng = 0x9E3779B97F4A7C15ull;
static uint64_t rnd(void)
{
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 7;
    s_rng ^= s_rng << 17;
    return s_rng;
}

static long s_bad, s_cases, s_badSp[3];

static int refAngle(int32_t y, int32_t x, int sp)
{
    volatile double a = atan2((double)y, (double)x);
    if (sp == SR_ANG_C) return (int)(a * 4096.0 * 0.15915494327375637);
    if (sp == SR_ANG_K) return (int)(a * (4096.0 / (2.0 * 3.14159265358979323846)));
    return (int)(a * 4096.0 / (2.0 * 3.14159265358979323846));
}

static void angle(int32_t y, int32_t x)
{
    for (int sp = 0; sp < 3; sp++) {
        const int r = refAngle(y, x, sp), g = sr_atan2Steps(y, x, sp);
        s_cases++;
        if (r != g) s_badSp[sp]++;
        if (r != g && 0) printf("atan2 %d (y %d, x %d): ref %d got %d\n", sp, y, x, r, g);
    }
}

static void sqrtd(int64_t n)
{
    volatile double d = (double)n;
    const int r = n < 0 ? 0 : (int)sqrt(d), g = sr_sqrtD(n);
    s_cases++;
    if (r != g && s_bad++ < 20) printf("sqrtD %lld: ref %d got %d\n", (long long)n, r, g);
}

static void sqrtf_(int64_t n)
{
    volatile float f = (float)n;
    const int r = n < 0 ? 0 : (int)sqrtf(f), g = sr_sqrtF(n);
    s_cases++;
    if (r != g && s_bad++ < 20) printf("sqrtF %lld: ref %d got %d\n", (long long)n, r, g);
}


static uint32_t fbits(float f)
{
    uint32_t u;
    memcpy(&u, &f, 4);
    return u;
}

static float bitsf(uint32_t u)
{
    float f;
    memcpy(&f, &u, 4);
    return f;
}

/* a random normal float, exponent within +-40 of 1 */
static float rndf(void)
{
    const uint32_t ex = 127 - 40 + (uint32_t)(rnd() % 81);
    return bitsf((uint32_t)(rnd() & 0x807fffffu) | (ex << 23));
}

static void fcheck(const char *op, float ref, sr_f24 got, float a, float b)
{
    s_cases++;
    if (fbits(ref) != sr_fToBits(got) && s_bad++ < 20)
        printf("f%s %.9g %.9g: ref %.9g (%08x) got %08x\n", op, a, b, ref, fbits(ref), sr_fToBits(got));
}

/* IsOnTrackSurface's grid transform, the oracle's float code (ground_collision.c) */
static int refGrid(float x, float base, float scale, float offset)
{
    volatile float sA = scale * base;
    volatile float dA = (offset - scale) * base * 0.0078125f;
    volatile float g = (x - sA) / dA;
    g *= 32.0f;
    return (int)g;
}

static int intGrid(int v, int shift, float base, float scale, float offset)
{
    const sr_f24 b = sr_fBits(fbits(base)), sc = sr_fBits(fbits(scale)), of = sr_fBits(fbits(offset));
    const sr_f24 sA = sr_fMul(sc, b);
    const sr_f24 dA = sr_fMul(sr_fMul(sr_fSub(of, sc), b), sr_fBits(fbits(0.0078125f)));
    const sr_f24 x = sr_fScale(sr_fInt(v), -shift);
    return sr_fTrunc(sr_fScale(sr_fDiv(sr_fSub(x, sA), dA), 5));
}

int main(int argc, char **argv)
{
    const long M = (argc > 1 ? atol(argv[1]) : 4) * 1000000L;
    /* angles: every pair in [-256, 256]^2, then edges, near-diagonals and random magnitudes */
    for (int y = -256; y <= 256; y++)
        for (int x = -256; x <= 256; x++) angle(y, x);
    const int32_t edge[] = {0, 1, -1, 2, -2, 32767, -32768, 65535, -65536, 0x7fffffff, -0x7fffffff - 1,
                            0x40000000, -0x40000000, 0x10000, 1000000, -1000000};
    for (unsigned i = 0; i < sizeof edge / sizeof edge[0]; i++)
        for (unsigned j = 0; j < sizeof edge / sizeof edge[0]; j++) angle(edge[i], edge[j]);
    for (long i = 0; i < M; i++) {
        const int bits = 1 + (int)(rnd() % 31);
        int32_t x = (int32_t)(rnd() & ((1u << bits) - 1)), y = (int32_t)(rnd() & ((1u << bits) - 1));
        if (rnd() & 1) x = -x;
        if (rnd() & 1) y = -y;
        angle(y, x);
        const int32_t d = (int32_t)(rnd() % 5) - 2; /* near the diagonals */
        angle(x + d, x);
        angle(-x, x + d);
    }
    /* square roots: every n below 2^22, squares and their neighbours, random 32- and 63-bit values */
    for (int64_t n = -16; n < (1 << 22); n++) {
        sqrtd(n);
        sqrtf_(n);
    }
    for (int64_t k = 1; k < (1 << 20); k += 7) {
        for (int d = -2; d <= 2; d++) {
            sqrtd(k * k + d);
            sqrtf_(k * k + d);
            sqrtf_((k << 20) * (k << 20) + d);
        }
    }
    for (long i = 0; i < M; i++) {
        const int bits = 1 + (int)(rnd() % 63);
        const int64_t n = (int64_t)(rnd() & ((bits == 64 ? 0 : (1ull << bits)) - 1));
        sqrtf_(n);
        if (bits <= 53) sqrtd(n);
        const int32_t a = (int32_t)rnd(), b = (int32_t)rnd();
        sqrtd((int64_t)(int32_t)((uint32_t)a * (uint32_t)a + (uint32_t)b * (uint32_t)b));
    }
    /* exact binary32 kit: random operands, then the grid transform with every course's bounds */
    for (long i = 0; i < M; i++) {
        volatile float a = rndf(), b = rndf();
        const sr_f24 fa = sr_fBits(fbits(a)), fb = sr_fBits(fbits(b));
        fcheck("mul", a * b, sr_fMul(fa, fb), a, b);
        fcheck("sub", a - b, sr_fSub(fa, fb), a, b);
        volatile float c = bitsf(fbits(b) ^ ((uint32_t)(rnd() % 3) << 20)); /* close to b: cancellation */
        fcheck("sub", b - c, sr_fSub(fb, sr_fBits(fbits(c))), b, c);
        fcheck("div", a / b, sr_fDiv(fa, fb), a, b);
        const int64_t v = (int64_t)(rnd() >> (rnd() % 64));
        volatile float fv = (float)(int32_t)v;
        fcheck("int", fv, sr_fInt((int32_t)v), (float)0, (float)0);
        volatile float t = rndf();
        s_cases++;
        const int tr = (int)t;
        if (tr != sr_fTrunc(sr_fBits(fbits(t))) && s_bad++ < 20) printf("trunc %.9g: ref %d got %d\n", t, tr, sr_fTrunc(sr_fBits(fbits(t))));
    }
    {
        /* the world bounds of the courses (track_per_level.c): base, scaleX, offsetX, scaleZ, offsetZ */
        static const float bounds[][5] = {
            {25.0f, -476.802490234375f, 631.408447265625f, -564.6244506835938f, 543.5864868164062f},
            {25.0f, -476.802490234375f, 631.408447265625f, -564.722412109375f, 543.488525390625f},
            {30.0f, -366.7467956542969f, 192.3921661376953f, -279.3009033203125f, 279.8381042480469f},
            {25.0f, -450.8096008300781f, 445.75390625f, -472.4747009277344f, 424.0888977050781f},
        };
        for (unsigned c = 0; c < sizeof bounds / sizeof bounds[0]; c++) {
            for (long i = 0; i < M; i++) {
                const int v = (int32_t)rnd() >> (rnd() % 8);
                const int sh = (rnd() & 1) ? 12 : 0;
                volatile float x = (float)v * (sh ? (1.0f / 4096.0f) : 1.0f);
                for (int ax = 0; ax < 2; ax++) {
                    const int r = refGrid(x, bounds[c][0], bounds[c][1 + 2 * ax], bounds[c][2 + 2 * ax]);
                    const int g = intGrid(v, sh, bounds[c][0], bounds[c][1 + 2 * ax], bounds[c][2 + 2 * ax]);
                    s_cases++;
                    if (r != g && s_bad++ < 20) printf("grid %d (v %d, shift %d): ref %d got %d\n", ax, v, sh, r, g);
                }
            }
        }
    }
    printf("atan2 differences by spelling: C %ld, K %ld, DIV %ld\n", s_badSp[0], s_badSp[1], s_badSp[2]);
    printf("mathcheck: %ld cases, %ld differ\n", s_cases, s_bad);
    return s_bad != 0;
}
