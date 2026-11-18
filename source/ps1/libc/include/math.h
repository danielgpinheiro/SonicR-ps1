/* Sonic R PS1 C library (P07): the game's math.h. Only what the shared code uses; see source/ps1/libc/README.md. */
#ifndef SR_LIBC_MATH_H
#define SR_LIBC_MATH_H
#define M_PI 3.14159265358979323846
#define HUGE_VAL __builtin_huge_val()
#define INFINITY __builtin_inff()
#define NAN __builtin_nanf("")
#define isfinite(x) __builtin_isfinite(x)
#define isnan(x) __builtin_isnan(x)
#define isinf(x) __builtin_isinf(x)
double sin(double); double cos(double); double tan(double); double atan(double); double atan2(double, double);
double asin(double); double acos(double);
double sqrt(double); double fabs(double); double floor(double); double ceil(double); double pow(double, double);
double fmod(double, double); double exp(double); double log(double); double round(double); double trunc(double);
double fmin(double, double); double fmax(double, double); double log2(double); double log10(double);
float sinf(float); float cosf(float); float tanf(float); float atanf(float); float atan2f(float, float);
float sqrtf(float); float fabsf(float); float floorf(float); float ceilf(float); float powf(float, float);
float fmodf(float, float); float roundf(float); float truncf(float); float fminf(float, float);
float fmaxf(float, float); float expf(float); float logf(float); float asinf(float); float acosf(float);
long lrintf(float); long lrint(double); long lroundf(float); long lround(double);
double nearbyint(double); float nearbyintf(float); double rint(double); float rintf(float);
float copysignf(float, float); double copysign(double, double);
#endif
