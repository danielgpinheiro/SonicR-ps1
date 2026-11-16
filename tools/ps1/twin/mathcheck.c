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
    printf("atan2 differences by spelling: C %ld, K %ld, DIV %ld\n", s_badSp[0], s_badSp[1], s_badSp[2]);
    printf("mathcheck: %ld cases, %ld differ\n", s_cases, s_bad);
    return s_bad != 0;
}
