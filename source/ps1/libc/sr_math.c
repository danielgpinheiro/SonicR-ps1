/*
 * Sonic R PS1 C library (P07): the four libm functions the console's file set still references, in soft float.
 * Callers (all outside the race logic, none traced; docs/ps1/float-sites.md allowed list):
 *   sqrt, cos  sound/adx.c Adx_Open (desktop ADX music header; P10 replaces the music path)
 *   sqrtf      title_render.c env-map drawing (P11)
 *   powf       sound/sfx_sdl.c volume curve of the mixer stand-in (P10 replaces it). Its gains reach the sound log
 *              the trace compares: tools/ps1/twin/powcheck.sh proves they are the host's on every input.
 * The others are accurate to a few units in the last place, not bit-identical to a desktop libm: nothing the trace
 * compares reads them. The logic's square roots and angles are integer (source/ps1/sr_imath.h).
 */
#include "include/math.h"

double sqrt(double x)
{
    if (!(x > 0.0)) return x == 0.0 ? x : __builtin_nan("");
    if (__builtin_isinf(x)) return x;
    /* scale into [0.5, 2) by powers of 4, Newton from 1 */
    int e = 0;
    while (x >= 2.0) x *= 0.25, e++;
    while (x < 0.5) x *= 4.0, e--;
    double r = 1.0;
    for (int i = 0; i < 6; i++) r = 0.5 * (r + x / r);
    while (e > 0) r *= 2.0, e--;
    while (e < 0) r *= 0.5, e++;
    return r;
}

float sqrtf(float x) { return (float)sqrt((double)x); }

double cos(double x)
{
    const double twoPi = 6.283185307179586476925;
    if (__builtin_isinf(x) || __builtin_isnan(x)) return __builtin_nan("");
    /* reduce to [-pi, pi], then Taylor to x^20 */
    double k = (double)(long)(x / twoPi);
    x -= k * twoPi;
    if (x > 3.141592653589793) x -= twoPi;
    if (x < -3.141592653589793) x += twoPi;
    double x2 = x * x, term = 1.0, sum = 1.0;
    for (int n = 1; n <= 10; n++) {
        term *= -x2 / (double)((2 * n - 1) * (2 * n));
        sum += term;
    }
    return sum;
}

/* powf for x > 0: exp(y * ln x) with a series log and exp; x == 0 and x < 0 as the C standard for the cases the
 * mixer can give (t in [0, 1]). */
static double srLog(double x)
{
    int e = 0;
    while (x >= 2.0) x *= 0.5, e++;
    while (x < 1.0) x *= 2.0, e--;
    double z = (x - 1.0) / (x + 1.0), z2 = z * z, term = z, sum = 0.0; /* ln x = 2 atanh z */
    for (int n = 1; n < 40; n += 2) {
        sum += term / (double)n;
        term *= z2;
    }
    return 2.0 * sum + (double)e * 0.693147180559945309417;
}

static double srExp(double y)
{
    double k = (double)(long)(y / 0.693147180559945309417);
    double r = y - k * 0.693147180559945309417, term = 1.0, sum = 1.0;
    for (int n = 1; n < 25; n++) {
        term *= r / (double)n;
        sum += term;
    }
    long ki = (long)k;
    while (ki > 0) sum *= 2.0, ki--;
    while (ki < 0) sum *= 0.5, ki++;
    return sum;
}

float powf(float x, float y)
{
    if (y == 0.0f) return 1.0f;
    if (x == 0.0f) return y > 0.0f ? 0.0f : __builtin_inff();
    if (x < 0.0f) return __builtin_nanf("");
    /* sfx_ds_linear's curve (y = 1.5): x * sqrt(x) in double, correctly rounded. The host's powf is off by one ulp
     * on 16 of the 2,501 inputs; the integer gains made from it are equal on all (tools/ps1/twin/powcheck.sh). */
    if (y == 1.5f) return (float)((double)x * sqrt((double)x));
    return (float)srExp((double)y * srLog((double)x));
}
