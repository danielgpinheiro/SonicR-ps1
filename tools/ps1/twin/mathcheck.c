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
#include "gen/sr_atantab.h"

static uint64_t s_rng = 0x9E3779B97F4A7C15ull;
static uint64_t rnd(void)
{
    s_rng ^= s_rng << 13;
    s_rng ^= s_rng >> 7;
    s_rng ^= s_rng << 17;
    return s_rng;
}

#define NSP 8 /* C, K, DIV, L, ROUND, INV (computed as K), C15, PI (2048 / M_PI, computed as DIV) */
static const char *const s_spName[NSP] = {"C", "K", "DIV", "L", "ROUND", "INV", "C15", "PI"};
static long s_bad, s_cases, s_badSp[NSP], s_edgeSp[NSP];

/* The spelling's value before the conversion, and how far it lies from the conversion's boundary (an integer when
 * truncating, a half when rounding), in steps. */
static double rawAngle(int32_t y, int32_t x, int sp)
{
    const double a = atan2((double)y, (double)x);
    switch (sp) {
    case 0: return a * 4096.0 * 0.15915494327375637;
    case 3: return a * 651.8986469;
    case 6: return a * 4096.0 * 0.159154943273756;
    default: return a * (4096.0 / (2.0 * M_PI));
    }
}
static double edgeDistance(int32_t y, int32_t x, int sp)
{
    const double v = rawAngle(y, x, sp);
    const double b = sp == 4 ? floor(v) + 0.5 : nearbyint(v);
    return fabs(v - b);
}
#define SR_EDGE 1e-11 /* steps: libm's atan2 is within a few ulp (~1e-13 steps) */

static int refAngle(int32_t y, int32_t x, int sp)
{
    volatile double a = atan2((double)y, (double)x);
    switch (sp) {
    case 0: return (int)(a * 4096.0 * 0.15915494327375637);
    case 1: return (int)(a * (4096.0 / (2.0 * 3.14159265358979323846)));
    case 2: return (int)(a * 4096.0 / (2.0 * 3.14159265358979323846));
    case 3: return (int)(a * 651.8986469);
    case 4: return (int)lrint(a * (4096.0 / (2.0 * M_PI)));
    case 5: return (int)(a * 4096.0 * (1.0 / (2.0 * 3.14159265358979323846)));
    case 6: return (int)(a * 4096.0 * 0.159154943273756);
    default: return (int)(a * 2048.0 / M_PI);
    }
}

static const int s_spCode[NSP] = {SR_ANG_C, SR_ANG_K, SR_ANG_DIV, SR_ANG_L, SR_ANG_ROUND, SR_ANG_INV, SR_ANG_C15, SR_ANG_DIV};

static void angle(int32_t y, int32_t x)
{
    for (int sp = 0; sp < NSP; sp++) {
        const int r = refAngle(y, x, sp), g = sr_atan2Steps(y, x, s_spCode[sp]);
        s_cases++;
        if (r == g) continue;
        /* within SR_EDGE of a boundary the oracle's integer follows libm's last bit, not the angle: counted apart */
        if (edgeDistance(y, x, sp) < SR_EDGE) {
            s_edgeSp[sp]++;
            continue;
        }
        if (s_badSp[sp]++ < 5) printf("atan2 %s (y %d, x %d): ref %d got %d\n", s_spName[sp], y, x, r, g);
    }
}

/* every arrangement of a first-octant pair p < q over the eight octants */
static void angleAll(int32_t p, int32_t q)
{
    angle(p, q);   angle(q, p);   angle(p, -q);  angle(q, -p);
    angle(-p, q);  angle(-q, p);  angle(-p, -q); angle(-q, -p);
}

/* The integer ratios closest to tan(h pi / 4096): the convergents of the Q63 tangent (continued fraction), with
 * denominators up to 2^31 and scaled multiples, and their +-1 neighbours. Random pairs come within 1e-11 of a
 * boundary too rarely to test spellings C and L. */
static void boundaryCases(void)
{
    for (int h = 1; h < 1024; h++) {
        /* continued fraction of n / d = T / 2^63 */
        unsigned __int128 n = sr_atanHalfTan[h], d = (unsigned __int128)1 << 63;
        uint64_t p0 = 0, q0 = 1, p1 = 1, q1 = 0;
        while (d) {
            const uint64_t a = (uint64_t)(n / d);
            const unsigned __int128 r = n - (unsigned __int128)a * d;
            const unsigned __int128 p2 = (unsigned __int128)a * p1 + p0, q2 = (unsigned __int128)a * q1 + q0;
            if (q2 > 0x7fffffffu || p2 > 0x7fffffffu) break;
            p0 = p1; q0 = q1; p1 = (uint64_t)p2; q1 = (uint64_t)q2;
            n = d; d = r;
            if (q1 == 0 || p1 == 0) continue;
            for (uint64_t m = 1; m * q1 <= 0x7fffffffu && m <= 64; m *= 2)
                for (int dp = -1; dp <= 1; dp++)
                    for (int dq = -1; dq <= 1; dq++) {
                        const int64_t pp = (int64_t)(m * p1) + dp, qq = (int64_t)(m * q1) + dq;
                        if (pp > 0 && qq > pp && qq <= 0x7fffffff) angleAll((int32_t)pp, (int32_t)qq);
                    }
        }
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
    boundaryCases();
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
    printf("atan2 differences by spelling (libm edge cases, within %g steps of a boundary, in brackets):", SR_EDGE);
    for (int sp = 0; sp < NSP; sp++) {
        printf(" %s %ld [%ld]", s_spName[sp], s_badSp[sp], s_edgeSp[sp]);
        s_bad += s_badSp[sp];
    }
    printf("\n");
    printf("mathcheck: %ld cases, %ld differ\n", s_cases, s_bad);
    return s_bad != 0;
}
