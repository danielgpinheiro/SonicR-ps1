/*
 * sr_imath.c — see sr_imath.h. No floating point: 32x32 -> 64-bit multiplies (MIPS multu) and table look-ups.
 *
 * Angles. atan2 of two integers lands exactly on a step (a multiple of pi / 2048) only on the axes and the
 * diagonals, where the three spellings all give 0, 512, 1024, 1536, 2048 (measured: tools/ps1/twin/mathcheck.c).
 * Anywhere else S = floor(true angle * 2048 / pi) is decided by comparing the ratio with the tangents of the step
 * boundaries (gen/sr_atantab.h, Q63) in exact 96-bit arithmetic. Spellings K and DIV are that S: their constant is
 * 2048 / pi to the last bit, and the double expression can disagree with the true value only within about 1e-13
 * of a step (mathcheck: none in 58 million cases). Spelling C multiplies by 0.15915494327375637, which is 1 / (2 pi)
 * rounded to float: 1 + delta times too large, delta = 1.1428e-9. Its result is S + 1 when the angle lies within
 * S * delta steps below the next boundary: the boundary's tangent shifted by eps (1 + T^2), eps = K * delta' * pi /
 * 2048 radians (first order; the second-order term is below 1e-17).
 */
#include "sr_imath.h"

#include "gen/sr_atantab.h"

/* p * 2^63 >= T * q, exactly (p, q <= 2^31, T <= 2^63). */
static int ratioAtLeast(uint32_t p, uint32_t q, uint64_t t)
{
    const uint64_t lo = (uint64_t)(uint32_t)t * q;
    const uint64_t hi = (uint64_t)(uint32_t)(t >> 32) * q + (lo >> 32);
    const uint64_t ph = (uint64_t)p << 31;
    if (ph != hi) return ph > hi;
    return (uint32_t)lo == 0;
}

/* eps_K (1 + T^2) in Q63 for boundary K and tangent T (Q63): the first-order shift of tan(theta - eps_K).
 * SR_DELTA_Q63 = delta' * pi / 2048 * 2^63, delta' = delta / (1 + delta), delta = 2 pi * c - 1 with c the float
 * constant 0.15915494327375637 (exact decimal value of that double, at 50 digits; docs/ps1/float-sites.md). */
#define SR_DELTA_Q63 16166990ull /* delta = 1.14266659e-9 */
static uint64_t tanShift(uint32_t k, uint64_t t)
{
    const uint64_t t31 = t >> 32;                      /* Q31 */
    const uint64_t sec2 = (1ull << 31) + ((t31 * t31) >> 31); /* 1 + T^2, Q31 */
    /* k * delta < 2^35, sec2 >> 4 < 2^28: the product fits 64 bits */
    return ((uint64_t)k * SR_DELTA_Q63 * (sec2 >> 4)) >> 27;
}

/* p * 2^63 == T * q exactly */
static int ratioEqual(uint32_t p, uint32_t q, uint64_t t)
{
    const uint64_t lo = (uint64_t)(uint32_t)t * q;
    const uint64_t hi = (uint64_t)(uint32_t)(t >> 32) * q + (lo >> 32);
    return hi == ((uint64_t)p << 31) && (uint32_t)lo == 0;
}

/* floor(atan(p / q) * 2048 / pi) for 0 < p < q: 0..511 (never on a boundary: tan(k pi / 2048) is irrational). */
static int32_t octantSteps(uint32_t p, uint32_t q)
{
    /* first guess: atan in Q8 steps, linear between the 33 entries of atan(i / 32) */
    const uint32_t r = (uint32_t)(((uint64_t)p << 15) / q); /* Q15, < 32768 */
    const uint32_t i = r >> 10, f = r & 1023;
    const uint32_t g = sr_atanGuessQ8[i] + (((sr_atanGuessQ8[i + 1] - sr_atanGuessQ8[i]) * f) >> 10);
    int32_t k = (int32_t)(g >> 8);
    if (k > 511) k = 511;
    while (k < 511 && ratioAtLeast(p, q, sr_atanStepTan[k + 1])) k++;
    while (k > 0 && !ratioAtLeast(p, q, sr_atanStepTan[k])) k--;
    return k;
}

/* Spelling C: is S (1 + delta) >= K for the angle atan2(ay, x) with first-quadrant ratio p / q (p = min, q = max)?
 * K = S + 1 <= 2048; see the comment at the top for the four cases. */
static int stepsUpC(uint32_t ay, uint32_t ax, int xneg, int32_t K)
{
    if (!xneg) {
        if (ay < ax) { /* S = psi: p / q >= tan(theta_K - eps) */
            if (K > 512) return 0;
            const uint64_t t = sr_atanStepTan[K];
            return ratioAtLeast(ay, ax, t - tanShift((uint32_t)K, t));
        }
        /* S = 1024 - s': ax / ay <= tan(theta_J + eps), J = 1024 - K */
        const int32_t J = 1024 - K;
        if (J < 0 || J > 512) return 0;
        const uint64_t t = sr_atanStepTan[J];
        return !ratioAtLeast(ax, ay, t + tanShift((uint32_t)K, t)) || ratioEqual(ax, ay, t + tanShift((uint32_t)K, t));
    }
    if (ay < ax) { /* S = 2048 - psi: p / q <= tan(theta_J + eps), J = 2048 - K */
        const int32_t J = 2048 - K;
        if (J < 0 || J > 512) return 0;
        const uint64_t t = sr_atanStepTan[J];
        return !ratioAtLeast(ay, ax, t + tanShift((uint32_t)K, t)) || ratioEqual(ay, ax, t + tanShift((uint32_t)K, t));
    }
    /* S = 1024 + s': ax / ay >= tan(theta_J - eps), J = K - 1024 */
    const int32_t J = K - 1024;
    if (J < 0 || J > 512) return 0;
    const uint64_t t = sr_atanStepTan[J];
    return ratioAtLeast(ax, ay, J == 0 ? 0 : t - tanShift((uint32_t)K, t));
}

int32_t sr_atan2Steps(int32_t y, int32_t x, int spelling)
{
    const uint32_t ay = y < 0 ? 0u - (uint32_t)y : (uint32_t)y;
    const uint32_t ax = x < 0 ? 0u - (uint32_t)x : (uint32_t)x;
    int32_t steps; /* of atan2(|y|, x), 0..2048 */
    if (ay == 0) {
        steps = x < 0 ? 2048 : 0;
    } else if (ax == 0) {
        steps = 1024;
    } else if (ay == ax) {
        steps = x < 0 ? 1536 : 512;
    } else {
        /* the first quadrant's angle psi = atan2(ay, ax) in steps, then x < 0: pi - psi */
        int32_t psi;
        if (ay < ax) {
            psi = octantSteps(ay, ax); /* floor, never exact */
        } else {
            psi = 1023 - octantSteps(ax, ay); /* floor(1024 - s) with s never an integer */
        }
        steps = x < 0 ? 2047 - psi : psi; /* floor(2048 - (psi + frac)) */
        if (spelling == SR_ANG_C && stepsUpC(ay, ax, x < 0, steps + 1)) steps++;
    }
    return y < 0 ? -steps : steps;
}

uint32_t sr_isqrt64(uint64_t n)
{
    /* bit by bit: 32 rounds of shifts and compares */
    uint64_t rem = 0, root = 0;
    for (int i = 0; i < 32; i++) {
        rem = (rem << 2) | (n >> 62);
        n <<= 2;
        root <<= 1;
        const uint64_t test = (root << 1) | 1;
        if (rem >= test) {
            rem -= test;
            root |= 1;
        }
    }
    return (uint32_t)root;
}

int32_t sr_sqrtD(int64_t n)
{
    if (n < 0) return 0;
    /* n < 2^63 is exact as a double only below 2^53; the game's arguments are 32-bit sums */
    return (int32_t)sr_isqrt64((uint64_t)n);
}

/* n rounded to 24 significant bits, ties to even (the int -> float conversion) */
static uint64_t toFloat24(uint64_t n)
{
    if (n < (1ull << 24)) return n;
    int sh = 0;
    while ((n >> sh) >= (1ull << 24)) sh++;
    const uint64_t q = n >> sh, rem = n & ((1ull << sh) - 1), half = 1ull << (sh - 1);
    uint64_t m = q;
    if (rem > half || (rem == half && (q & 1))) m++;
    return m << sh; /* m may be 2^24: still exact */
}

int32_t sr_sqrtF(int64_t n)
{
    if (n < 0) return 0;
    const uint64_t m = toFloat24((uint64_t)n);
    if (m == 0) return 0;
    const uint32_t k = sr_isqrt64(m); /* floor(sqrt(m)), k >= 1 */
    int e = 31;
    while (!(k >> e)) e--; /* 2^e <= sqrt(m) < 2^(e+1) */
    if (e >= 23) {
        /* the float spacing u = 2^(e - 23) >= 1: round sqrt(m) to a multiple of u */
        const int us = e - 23;
        const uint64_t q = (uint64_t)k >> us; /* floor(sqrt(m) / u) */
        uint64_t r = q;
        if (us == 0) {
            if (m > q * q + q) r = q + 1; /* sqrt(m) >= q + 0.5: no ties for an integer m */
        } else {
            const uint64_t mid = ((2 * q + 1) << us) >> 1; /* (q + 0.5) u, an integer */
            const uint64_t mid2 = mid * mid;
            if (m > mid2 || (m == mid2 && (q & 1))) r = q + 1;
        }
        const uint64_t v = r << us;
        return v > 0x7fffffffu ? 0x7fffffff : (int32_t)v; /* the oracle's conversion saturates (arm64) */
    }
    /* u = 2^-(23 - e) < 1: t = floor(sqrt(m) 2^g), rounded, then truncated */
    const int g = 23 - e;
    const uint64_t mg = m << (2 * g); /* < 2^48 */
    const uint64_t t = sr_isqrt64(mg);
    const uint64_t r = mg > t * t + t ? t + 1 : t; /* round half up has no ties here */
    return (int32_t)(r >> g);
}

/* ---- exact binary32 on integers ---- */

static int bitLen64(uint64_t v)
{
    int n = 0;
    while (v) {
        n++;
        v >>= 1;
    }
    return n;
}

/* (-1)^neg * (mag + sticky) * 2^e, sticky = "something non-zero below the lowest bit of mag", rounded to 24 bits */
static sr_f24 roundPack(int neg, uint64_t mag, int32_t e, int sticky)
{
    sr_f24 r = {0, 0};
    if (mag == 0) return r;
    const int n = bitLen64(mag);
    if (n > 24) {
        const int sh = n - 24;
        const uint64_t rem = mag & ((1ull << sh) - 1), half = 1ull << (sh - 1);
        uint64_t q = mag >> sh;
        if (rem > half || (rem == half && (sticky || (q & 1)))) q++;
        e += sh;
        if (q == (1ull << 24)) {
            q >>= 1;
            e++;
        }
        mag = q;
    } else if (n < 24) {
        /* exact (sticky is never set with fewer than 24 bits: the callers keep enough) */
        mag <<= 24 - n;
        e -= 24 - n;
    }
    r.m = neg ? -(int32_t)mag : (int32_t)mag;
    r.e = e;
    return r;
}

sr_f24 sr_fBits(uint32_t bits)
{
    const int32_t ex = (int32_t)((bits >> 23) & 0xff);
    sr_f24 r = {0, 0};
    if (ex == 0) return r; /* zero (no subnormals here) */
    const int32_t m = (int32_t)((bits & 0x7fffff) | 0x800000);
    r.m = (bits >> 31) ? -m : m;
    r.e = ex - 127 - 23;
    return r;
}

uint32_t sr_fToBits(sr_f24 a)
{
    if (a.m == 0) return 0;
    const uint32_t sign = a.m < 0 ? 0x80000000u : 0;
    const uint32_t m = (uint32_t)(a.m < 0 ? -a.m : a.m);
    return sign | ((uint32_t)(a.e + 23 + 127) << 23) | (m & 0x7fffff);
}

sr_f24 sr_fInt(int64_t v)
{
    return roundPack(v < 0, v < 0 ? 0ull - (uint64_t)v : (uint64_t)v, 0, 0);
}

sr_f24 sr_fScale(sr_f24 a, int k)
{
    if (a.m) a.e += k;
    return a;
}

sr_f24 sr_fMul(sr_f24 a, sr_f24 b)
{
    if (!a.m || !b.m) {
        sr_f24 z = {0, 0};
        return z;
    }
    const uint64_t ma = (uint64_t)(a.m < 0 ? -a.m : a.m), mb = (uint64_t)(b.m < 0 ? -b.m : b.m);
    return roundPack((a.m < 0) != (b.m < 0), ma * mb, a.e + b.e, 0);
}

sr_f24 sr_fSub(sr_f24 a, sr_f24 b)
{
    if (!b.m) return a;
    b.m = -b.m;
    if (!a.m) return b;
    /* a + b with a the larger exponent */
    if (a.e < b.e) {
        const sr_f24 t = a;
        a = b;
        b = t;
    }
    const int32_t d = a.e - b.e;
    if (d > 38) return a; /* |b| < 2^-14 ulp(a): the nearest float is a */
    const int64_t va = (int64_t)a.m * ((int64_t)1 << d), vb = b.m;
    const int64_t sum = va + vb;
    return roundPack(sum < 0, sum < 0 ? 0ull - (uint64_t)sum : (uint64_t)sum, b.e, 0);
}

sr_f24 sr_fDiv(sr_f24 a, sr_f24 b)
{
    if (!a.m) return a;
    const uint64_t ma = (uint64_t)(a.m < 0 ? -a.m : a.m), mb = (uint64_t)(b.m < 0 ? -b.m : b.m);
    const uint64_t num = ma << 39; /* < 2^63 */
    const uint64_t q = num / mb, rem = num % mb; /* q > 2^38: more than 24 bits */
    return roundPack((a.m < 0) != (b.m < 0), q, a.e - b.e - 39, rem != 0);
}

int32_t sr_fTrunc(sr_f24 a)
{
    if (!a.m) return 0;
    const int neg = a.m < 0;
    const uint32_t m = (uint32_t)(neg ? -a.m : a.m);
    uint32_t v;
    if (a.e >= 0) {
        if (a.e >= 8) return neg ? (int32_t)0x80000000u : 0x7fffffff; /* |a| >= 2^31 */
        v = m << a.e;
    } else {
        v = a.e <= -24 ? 0 : m >> -a.e;
    }
    return neg ? -(int32_t)v : (int32_t)v;
}
