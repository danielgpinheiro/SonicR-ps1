/*
 * imath_twin.c — the twin compiles the console's integer maths as it is (P06 WP4): source/ps1/sr_imath.c, with
 * SR_IMATH_HOOK. Every call of sr_atan2Steps / sr_sqrtD / sr_sqrtF is compared here with the double or float
 * expression the oracle evaluates at that site, so the suite checks the integer forms on every input the game
 * gives them, also at sites whose result the trace does not record (shadow quads, sound pan). A difference stops
 * the run (exit 4); within 1e-11 steps of a boundary the oracle follows libm's last bit, not the angle
 * (docs/ps1/float-sites.md), and those calls are only counted. The totals go to stderr at the end of the run.
 */
#include <math.h>
#include <stdio.h>
#include <stdint.h>

#define SR_IMATH_HOOK 1
#include "../../ps1/sr_imath.c"

void oracle_exit(int status, const char *why);

int32_t sr_atan2Steps_raw(int32_t y, int32_t x, int spelling);
int32_t sr_sqrtD_raw(int64_t n);
int32_t sr_sqrtF_raw(int64_t n);

static long s_atan2Calls, s_atan2Edge, s_sqrtDCalls, s_sqrtFCalls;

static double rawAngle(double a, int spelling)
{
    switch (spelling) {
    case SR_ANG_C: return a * 4096.0 * 0.15915494327375637;
    case SR_ANG_C15: return a * 4096.0 * 0.159154943273756;
    case SR_ANG_L: return a * 651.8986469;
    case SR_ANG_DIV: return a * 4096.0 / (2.0 * 3.14159265358979323846);
    default: return a * (4096.0 / (2.0 * 3.14159265358979323846)); /* K, INV, ROUND */
    }
}

static void mismatch(const char *what, long long a, long long b, long ref, long got)
{
    fprintf(stderr, "imath: %s (%lld, %lld): oracle %ld, integer %ld\n", what, a, b, ref, got);
    oracle_exit(4, "integer maths differs from the oracle");
}

int32_t sr_atan2Steps(int32_t y, int32_t x, int spelling)
{
    const int32_t got = sr_atan2Steps_raw(y, x, spelling);
    volatile double a = atan2((double)y, (double)x);
    const double v = rawAngle(a, spelling);
    const long ref = spelling == SR_ANG_ROUND ? lrint(v) : (long)(int)v;
    s_atan2Calls++;
    if (ref != got) {
        const double b = spelling == SR_ANG_ROUND ? floor(v) + 0.5 : nearbyint(v);
        if (fabs(v - b) < 1e-11) {
            s_atan2Edge++;
        } else {
            mismatch("atan2", y, x, ref, got);
        }
    }
    return got;
}

int32_t sr_sqrtD(int64_t n)
{
    const int32_t got = sr_sqrtD_raw(n);
    volatile double d = (double)n;
    const long ref = n < 0 ? 0 : (long)(int)sqrt(d);
    s_sqrtDCalls++;
    if (ref != got) mismatch("sqrtD", n, 0, ref, got);
    return got;
}

int32_t sr_sqrtF(int64_t n)
{
    const int32_t got = sr_sqrtF_raw(n);
    volatile float f = (float)n;
    const double r = n < 0 ? 0.0 : (double)sqrtf(f);
    const long ref = r >= 2147483647.0 ? 2147483647L : (long)(int)r;
    s_sqrtFCalls++;
    if (ref != got) mismatch("sqrtF", n, 0, ref, got);
    return got;
}

void twin_report_imath(void)
{
    fprintf(stderr, "imath: atan2 %ld calls (%ld at a libm edge), sqrtD %ld, sqrtF %ld, 0 differ\n", s_atan2Calls,
            s_atan2Edge, s_sqrtDCalls, s_sqrtFCalls);
}
