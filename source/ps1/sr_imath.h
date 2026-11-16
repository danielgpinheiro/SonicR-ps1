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

/* The three spellings of "angle in radians to the game's 4096 steps a turn" (the decompilation keeps the PC's):
 *   SR_ANG_C   (int)(atan2(y, x) * 4096.0 * 0.15915494327375637)
 *   SR_ANG_K   (int)(atan2(y, x) * (4096.0 / (2.0 * 3.14159265358979323846)))
 *   SR_ANG_DIV (int)(atan2(y, x) * 4096.0 / (2.0 * 3.14159265358979323846))
 * They differ only where atan2 lands on a step exactly (the axes and the diagonals). */
enum { SR_ANG_C = 0, SR_ANG_K = 1, SR_ANG_DIV = 2 };

/* (int)(atan2((double)y, (double)x) * <spelling>), in -2048..2048, truncated toward zero. */
int32_t sr_atan2Steps(int32_t y, int32_t x, int spelling);

/* (int)sqrt((double)n): floor of the square root; 0 for n < 0 (the oracle's conversion of NaN). */
int32_t sr_sqrtD(int64_t n);

/* (int)sqrtf((float)n): n rounded to float, its float square root, truncated; 0 for n < 0. */
int32_t sr_sqrtF(int64_t n);

/* Floor of the square root of n. */
uint32_t sr_isqrt64(uint64_t n);

#ifdef __cplusplus
}
#endif

#endif
