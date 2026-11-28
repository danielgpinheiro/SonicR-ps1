/*
 * sr_imath.c — see sr_imath.h. No floating point: 32x32 -> 64-bit multiplies (MIPS multu) and table look-ups.
 *
 * Angles. atan2 of two integers lands exactly on a step (a multiple of pi / 2048) only on the axes and the
 * diagonals; elsewhere it is irrational, and so are the half steps. H = floor(true angle * 4096 / pi), the half
 * steps, is decided by comparing the ratio with the tangents of the half-step boundaries (gen/sr_atantab.h, Q63) in
 * exact 96-bit arithmetic; the truncated step is H >> 1, the rounded one (H + 1) >> 1.
 *
 * Each spelling's constant is 2048 / pi times (1 + delta). Spellings K, DIV, INV and the rounding one have delta
 * below 1e-16: the double expression can disagree with the true value only within about 1e-13 of a boundary, which
 * no integer ratio reaches (mathcheck: none, also on the ratios closest to every boundary). Two do not:
 *   C  0.15915494327375637 is 1 / (2 pi) rounded to float: delta = +1.1427e-9. The result is S + 1 when the angle
 *      lies less than S * delta steps below boundary S + 1. C15 is the same float printed to 15 digits
 *      (0.159154943273756): delta = +1.14266432e-9, the same test with its own constant.
 *   L  651.8986469 is 2048 / pi cut to 7 decimals: delta = -6.7545e-12. The result is S - 1 when the angle lies less
 *      than S * |delta| steps above boundary S, and on the exact angles 512, 1024, 1536, 2048 it is one less.
 * Both are tested by shifting the boundary's tangent by eps (1 + T^2), eps = K * delta' * pi / 2048 radians (first
 * order; the second-order term is below 1e-17). docs/ps1/float-sites.md has the derivation and the constants.
 */
#include "sr_imath.h"

#include "gen/sr_atantab.h"

/* The host twin compiles this file with SR_IMATH_HOOK: the public routines get a _raw suffix, and the twin's
 * wrappers (source/sdl/twin/imath_twin.c) compare every call with the oracle's double expression. */
#ifdef SR_IMATH_HOOK
#define SR_IMATH_API(name) name##_raw
#else
#define SR_IMATH_API(name) name
#endif

/* p * 2^63 >= T * q, exactly (p, q <= 2^31, T <= 2^63). */
static int ratioAtLeast(uint32_t p, uint32_t q, uint64_t t)
{
    const uint64_t lo = (uint64_t)(uint32_t)t * q;
    const uint64_t hi = (uint64_t)(uint32_t)(t >> 32) * q + (lo >> 32);
    const uint64_t ph = (uint64_t)p << 31;
    if (ph != hi) return ph > hi;
    return (uint32_t)lo == 0;
}

/* p * 2^63 == T * q exactly */
static int ratioEqual(uint32_t p, uint32_t q, uint64_t t)
{
    const uint64_t lo = (uint64_t)(uint32_t)t * q;
    const uint64_t hi = (uint64_t)(uint32_t)(t >> 32) * q + (lo >> 32);
    return hi == ((uint64_t)p << 31) && (uint32_t)lo == 0;
}

/* tangent of step boundary k = 0..512 of the first octant */
static uint64_t stepTan(int32_t k)
{
    return sr_atanHalfTan[2 * k];
}

/* floor(atan(p / q) * 4096 / pi) for 0 < p < q: 0..1023 (never on a boundary). */
static int32_t octantHalves(uint32_t p, uint32_t q)
{
    /* first guess: atan in Q8 half steps, linear between the 33 entries of atan(i / 32) */
    const uint32_t r = (uint32_t)(((uint64_t)p << 15) / q); /* Q15, < 32768 */
    const uint32_t i = r >> 10, f = r & 1023;
    const uint32_t g = sr_atanGuessQ8[i] + (((sr_atanGuessQ8[i + 1] - sr_atanGuessQ8[i]) * f) >> 10);
    int32_t h = (int32_t)(g >> 8);
    if (h > 1023) h = 1023;
    while (h < 1023 && ratioAtLeast(p, q, sr_atanHalfTan[h + 1])) h++;
    while (h > 0 && !ratioAtLeast(p, q, sr_atanHalfTan[h])) h--;
    return h;
}

/* The two constants with a measurable error: delta' * pi / 2048 * 2^(63 + extra), delta' = |delta| / (1 + delta)
 * (exact decimal values of the doubles at 50 digits; docs/ps1/float-sites.md). */
#define SR_DELTA_C 16166990ull /* spelling C: delta = +1.14266659e-9, Q63 */
#define SR_DELTA_C_EXTRA 0
#define SR_DELTA_C15 16166958ull /* spelling C15: delta = +1.14266432e-9, Q63 */
#define SR_DELTA_L 12232513ull /* spelling L: delta = -6.75454431e-12, Q70 */
#define SR_DELTA_L_EXTRA 7

/* eps_K (1 + T^2) in Q63 for boundary K and tangent T (Q63): the first-order change of the tangent. */
static uint64_t tanShift(uint32_t k, uint64_t t, uint64_t d, int extra)
{
    const uint64_t t31 = t >> 32;                             /* Q31 */
    const uint64_t sec2 = (1ull << 31) + ((t31 * t31) >> 31); /* 1 + T^2, Q31 */
    /* k <= 2048, d < 2^24, sec2 >> 4 <= 2^28: the product fits 64 bits */
    return ((uint64_t)k * d * (sec2 >> 4)) >> (27 + extra);
}

/* p / q >= t + s (sgn = +1) or >= t - s (sgn = -1), s >= 0; a negative right side is always below */
static int ratioAtLeastShift(uint32_t p, uint32_t q, uint64_t t, uint64_t s, int sgn)
{
    if (sgn < 0) {
        if (s > t) return 1;
        return ratioAtLeast(p, q, t - s);
    }
    return ratioAtLeast(p, q, t + s);
}

/* p / q <= t + sgn s */
static int ratioAtMostShift(uint32_t p, uint32_t q, uint64_t t, uint64_t s, int sgn)
{
    if (sgn < 0) {
        if (s > t) return 0;
        t -= s;
    } else {
        t += s;
    }
    return !ratioAtLeast(p, q, t) || ratioEqual(p, q, t);
}

/* Is the angle atan2(ay, +-ax) >= theta_K + sgn * eps_K (theta_K = K steps)? The quadrant's case fixes which
 * ratio is compared with which octant boundary; K must lie in the angle's own octant or on its edge. */
static int angleAtLeast(uint32_t ay, uint32_t ax, int xneg, int32_t K, uint64_t d, int extra, int sgn)
{
    if (!xneg) {
        if (ay < ax) { /* theta = atan(p / q): p / q >= tan(theta_K + s) */
            if (K < 0 || K > 512) return K < 0;
            const uint64_t t = stepTan(K);
            return ratioAtLeastShift(ay, ax, t, tanShift((uint32_t)K, t, d, extra), sgn);
        }
        /* theta = pi / 2 - atan(ax / ay): ax / ay <= tan(theta_J - s), J = 1024 - K */
        const int32_t J = 1024 - K;
        if (J < 0 || J > 512) return J < 0 ? 0 : 1;
        const uint64_t t = stepTan(J);
        return ratioAtMostShift(ax, ay, t, tanShift((uint32_t)K, t, d, extra), -sgn);
    }
    if (ay < ax) { /* theta = pi - atan(p / q): p / q <= tan(theta_J - s), J = 2048 - K */
        const int32_t J = 2048 - K;
        if (J < 0 || J > 512) return J < 0 ? 0 : 1;
        const uint64_t t = stepTan(J);
        return ratioAtMostShift(ay, ax, t, tanShift((uint32_t)K, t, d, extra), -sgn);
    }
    /* theta = pi / 2 + atan(ax / ay): ax / ay >= tan(theta_J + s), J = K - 1024 */
    const int32_t J = K - 1024;
    if (J < 0 || J > 512) return J < 0;
    const uint64_t t = stepTan(J);
    return ratioAtLeastShift(ax, ay, t, tanShift((uint32_t)K, t, d, extra), sgn);
}

/* half steps of atan2(ay, +-ax), 0..4096, for ay, ax > 0, ay != ax: never on a boundary */
static int32_t halves(uint32_t ay, uint32_t ax, int xneg)
{
    int32_t psi; /* the first quadrant's angle */
    if (ay < ax) {
        psi = octantHalves(ay, ax);
    } else {
        psi = 2047 - octantHalves(ax, ay); /* floor(2048 - s) with s never an integer */
    }
    return xneg ? 4095 - psi : psi; /* floor(4096 - (psi + frac)) */
}

int32_t SR_IMATH_API(sr_atan2Steps)(int32_t y, int32_t x, int spelling)
{
    const uint32_t ay = y < 0 ? 0u - (uint32_t)y : (uint32_t)y;
    const uint32_t ax = x < 0 ? 0u - (uint32_t)x : (uint32_t)x;
    int32_t steps; /* of atan2(|y|, x), 0..2048 */
    if (ay == 0 || ax == 0 || ay == ax) {
        if (ay == 0) {
            steps = x < 0 ? 2048 : 0;
        } else if (ax == 0) {
            steps = 1024;
        } else {
            steps = x < 0 ? 1536 : 512;
        }
        if (spelling == SR_ANG_L && steps) steps--; /* (2048 / pi) (1 + delta) * angle, delta < 0 */
    } else {
        const int xneg = x < 0;
        const int32_t h = halves(ay, ax, xneg);
        if (spelling == SR_ANG_ROUND) {
            steps = (h + 1) >> 1;
        } else {
            steps = h >> 1;
            if (spelling == SR_ANG_C &&
                angleAtLeast(ay, ax, xneg, steps + 1, SR_DELTA_C, SR_DELTA_C_EXTRA, -1))
                steps++;
            else if (spelling == SR_ANG_C15 &&
                     angleAtLeast(ay, ax, xneg, steps + 1, SR_DELTA_C15, SR_DELTA_C_EXTRA, -1))
                steps++;
            else if (spelling == SR_ANG_L && steps > 0 &&
                     !angleAtLeast(ay, ax, xneg, steps, SR_DELTA_L, SR_DELTA_L_EXTRA, +1))
                steps--;
        }
    }
    return y < 0 ? -steps : steps;
}

/* P16 WP0: the same restoring square root as before (bit by bit, shifts and compares), started at the argument's
 * own bit pairs instead of always 32 rounds, and in 32-bit arithmetic when the argument fits (the game's arguments
 * are 32-bit sums; sr_sqrtF's shifted argument is below 2^48). Exact: the elided rounds would only shift zeros in. */
static uint32_t isqrt32(uint32_t v)
{
    int pairs = 0;
    for (uint32_t t = v >> 2; t; t >>= 2) pairs++;
    uint32_t rem = 0, root = 0;
    for (int i = pairs; i >= 0; i--) {
        rem = (rem << 2) | ((v >> (2 * i)) & 3);
        root <<= 1;
        const uint32_t test = (root << 1) | 1;
        if (rem >= test) {
            rem -= test;
            root |= 1;
        }
    }
    return root;
}

uint32_t sr_isqrt64(uint64_t n)
{
    if (n <= 0xffffffffu) return isqrt32((uint32_t)n);
    int pairs = 0;
    for (uint64_t t = n >> 2; t; t >>= 2) pairs++;
    uint64_t rem = 0, root = 0;
    for (int i = pairs; i >= 0; i--) {
        rem = (rem << 2) | ((n >> (2 * i)) & 3);
        root <<= 1;
        const uint64_t test = (root << 1) | 1;
        if (rem >= test) {
            rem -= test;
            root |= 1;
        }
    }
    return (uint32_t)root;
}

int32_t SR_IMATH_API(sr_sqrtD)(int64_t n)
{
    if (n < 0) return 0;
    /* n < 2^63 is exact as a double only below 2^53; the game's arguments are 32-bit sums */
    return (int32_t)sr_isqrt64((uint64_t)n);
}

static int bitLen64(uint64_t v);

/* n rounded to 24 significant bits, ties to even (the int -> float conversion) */
static uint64_t toFloat24(uint64_t n)
{
    if (n < (1ull << 24)) return n;
    int sh = bitLen64(n) - 24;
    const uint64_t q = n >> sh, rem = n & ((1ull << sh) - 1), half = 1ull << (sh - 1);
    uint64_t m = q;
    if (rem > half || (rem == half && (q & 1))) m++;
    return m << sh; /* m may be 2^24: still exact */
}

int32_t SR_IMATH_API(sr_sqrtF)(int64_t n)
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
    if (!v) return 0;
    int n = 1; /* the highest bit */
    if (v >> 32) { n += 32; v >>= 32; }
    if (v >> 16) { n += 16; v >>= 16; }
    if (v >> 8) { n += 8; v >>= 8; }
    if (v >> 4) { n += 4; v >>= 4; }
    if (v >> 2) { n += 2; v >>= 2; }
    if (v >> 1) n += 1;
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
