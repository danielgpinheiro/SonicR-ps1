/* Sonic R PS1 C library (P07): assert stops the program (sr_stdio.c sr_assertFail -> exit handler). */
#ifndef SR_LIBC_ASSERT_H
#define SR_LIBC_ASSERT_H
void sr_assertFail(const char *expr, const char *file, int line) __attribute__((noreturn));
#define assert(x) ((x) ? (void)0 : sr_assertFail(#x, __FILE__, __LINE__))
#endif
