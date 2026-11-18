/* Sonic R PS1 C library (P07): the shared game code's stdlib. Heap = nugget's allocator (psyqo/alloc.h). */
#ifndef SR_LIBC_STDLIB_H
#define SR_LIBC_STDLIB_H
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif
void *malloc(size_t n);
void *calloc(size_t n, size_t size);
void *realloc(void *p, size_t n);
void free(void *p);
int abs(int v);
long labs(long v);
int atoi(const char *s);
long atol(const char *s);
long strtol(const char *s, char **end, int base);
unsigned long strtoul(const char *s, char **end, int base);
int atexit(void (*fn)(void));
void exit(int status) __attribute__((noreturn));
void _Exit(int status) __attribute__((noreturn));
void abort(void) __attribute__((noreturn));
char *getenv(const char *name);
void qsort(void *base, size_t n, size_t size, int (*cmp)(const void *, const void *));
#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
/* The environment the test kind gives the oracle (SR_ORACLE_RUN, ...); NULL-terminated "NAME=value" strings. */
void sr_setEnv(const char *const *env);
/* exit(): the program's end handler (platform: a stop screen with the status). */
void sr_setExitHandler(void (*fn)(int status));
#ifdef __cplusplus
}
#endif
#endif
