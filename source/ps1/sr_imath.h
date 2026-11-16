/*
 * sr_imath.h — integer replacements for the game logic's floating-point sites (P06 WP4, plan D25). Plain C, shared
 * by the console and the host twin (source/sdl/twin/imath_twin.c). Each routine returns the integer the original
 * expression stores, on the oracle's double / float arithmetic; tools/ps1/twin/mathcheck.c compares them with that
 * arithmetic. The sites: docs/ps1/float-sites.md.
 */
#ifndef SR_IMATH_H
#define SR_IMATH_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The spellings of "angle in radians to the game's 4096 steps a turn" (the decompilation keeps the PC's):
 *   SR_ANG_C     (int)(atan2(y, x) * 4096.0 * 0.15915494327375637)
 *   SR_ANG_C15   (int)(atan2(y, x) * 4096.0 * 0.159154943273756)
 *   SR_ANG_K     (int)(atan2(y, x) * (4096.0 / (2.0 * 3.14159265358979323846)))
 *   SR_ANG_DIV   (int)(atan2(y, x) * 4096.0 / (2.0 * 3.14159265358979323846)), and (int)(atan2(y, x) * 2048.0 / M_PI)
 *                (the same quotient scaled by a power of two)
 *   SR_ANG_INV   (int)(atan2(y, x) * 4096.0 * (1.0 / (2.0 * 3.14159265358979323846)))   (computes as K)
 *   SR_ANG_L     (int)(atan2(y, x) * 651.8986469)
 *   SR_ANG_ROUND (int)lrint(atan2(y, x) * (4096.0 / (2.0 * M_PI)))   (to nearest)
 * C, C15 and L differ from the true value near the step boundaries (sr_imath.c). */
enum { SR_ANG_C = 0, SR_ANG_K = 1, SR_ANG_DIV = 2, SR_ANG_L = 3, SR_ANG_ROUND = 4, SR_ANG_C15 = 5, SR_ANG_INV = SR_ANG_K };

/* The spelling's integer for atan2((double)y, (double)x), in -2048..2048 (truncated toward zero, or rounded). */
int32_t sr_atan2Steps(int32_t y, int32_t x, int spelling);

/* (int)sqrt((double)n): floor of the square root; 0 for n < 0 (the oracle's conversion of NaN). */
int32_t sr_sqrtD(int64_t n);

/* (int)sqrtf((float)n): n rounded to float, its float square root, truncated; 0 for n < 0. */
int32_t sr_sqrtF(int64_t n);

/* Floor of the square root of n. */
uint32_t sr_isqrt64(uint64_t n);

/* Exact binary32 arithmetic on integers (round to nearest, ties to even; normal numbers only), for the few float
 * expressions of the logic that cannot be rewritten as integer maths (IsOnTrackSurface's grid transform). A value
 * is m * 2^e with 2^23 <= |m| < 2^24, or m = 0. */
typedef struct {
    int32_t m;
    int32_t e;
} sr_f24;

sr_f24 sr_fBits(uint32_t bits);       /* a float's bit pattern (no subnormals, no infinities) */
sr_f24 sr_fInt(int64_t v);            /* (float)v */
sr_f24 sr_fScale(sr_f24 a, int k);    /* a * 2^k, exact */
sr_f24 sr_fMul(sr_f24 a, sr_f24 b);
sr_f24 sr_fSub(sr_f24 a, sr_f24 b);
sr_f24 sr_fDiv(sr_f24 a, sr_f24 b);   /* b != 0 */
int32_t sr_fTrunc(sr_f24 a);          /* (int)a: toward zero, saturating as the oracle (arm64) */
uint32_t sr_fToBits(sr_f24 a);        /* for checks */

#ifdef __cplusplus
}
#endif

#endif
