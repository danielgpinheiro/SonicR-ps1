/*
 * Sonic R PS1 C library (P07): stdlib and string functions for the shared game code. The heap is nugget's allocator
 * (common/libc/alloc.c: libc_malloc / libc_realloc / libc_free, what psyqo/alloc.h wraps); memcpy, memmove, memset
 * and memcmp come from nugget too.
 */
#include <stddef.h>
#include <stdint.h>

#include "include/stdio.h"
#include "include/stdlib.h"
#include "include/string.h"

void *libc_malloc(size_t size);
void *libc_realloc(void *ptr, size_t size);
void libc_free(void *ptr);

void *malloc(size_t n) { return libc_malloc(n); }
void *realloc(void *p, size_t n) { return libc_realloc(p, n); }
void free(void *p) { libc_free(p); }

void *calloc(size_t n, size_t size)
{
    if (size && n > (size_t)-1 / size) return NULL;
    void *p = libc_malloc(n * size);
    if (p) memset(p, 0, n * size);
    return p;
}

int abs(int v) { return v < 0 ? -v : v; }
long labs(long v) { return v < 0 ? -v : v; }

static int digitValue(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'z') return c - 'a' + 10;
    if (c >= 'A' && c <= 'Z') return c - 'A' + 10;
    return 99;
}

unsigned long strtoul(const char *s, char **end, int base)
{
    const char *p = s;
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r') p++;
    int neg = 0;
    if (*p == '+' || *p == '-') neg = *p++ == '-';
    if ((base == 0 || base == 16) && p[0] == '0' && (p[1] == 'x' || p[1] == 'X') && digitValue(p[2]) < 16) {
        p += 2;
        base = 16;
    } else if (base == 0) {
        base = p[0] == '0' ? 8 : 10;
    }
    const char *start = p;
    unsigned long v = 0;
    while (digitValue(*p) < base) v = v * (unsigned long)base + (unsigned long)digitValue(*p++);
    if (end) *end = (char *)(p == start ? s : p);
    return neg ? (unsigned long)(-(long)v) : v;
}

long strtol(const char *s, char **end, int base) { return (long)strtoul(s, end, base); }
long atol(const char *s) { return strtol(s, NULL, 10); }
int atoi(const char *s) { return (int)strtol(s, NULL, 10); }

/* Insertion sort: the shared code sorts only short lists. */
void qsort(void *base, size_t n, size_t size, int (*cmp)(const void *, const void *))
{
    unsigned char *a = (unsigned char *)base;
    unsigned char tmp[64];
    if (size > sizeof(tmp)) return;
    for (size_t i = 1; i < n; i++) {
        memcpy(tmp, a + i * size, size);
        size_t j = i;
        while (j > 0 && cmp(a + (j - 1) * size, tmp) > 0) {
            memcpy(a + j * size, a + (j - 1) * size, size);
            j--;
        }
        memcpy(a + j * size, tmp, size);
    }
}

/* Environment: set by the test kind (the oracle's SR_ORACLE_RUN); empty otherwise. */
static const char *const *s_env;
void sr_setEnv(const char *const *env) { s_env = env; }

char *getenv(const char *name)
{
    size_t len = strlen(name);
    for (const char *const *e = s_env; e && *e; e++) {
        if (!strncmp(*e, name, len) && (*e)[len] == '=') return (char *)(*e + len + 1);
    }
    return NULL;
}

/* exit: the atexit functions, then the platform's end handler (a stop screen); never returns. */
static void (*s_atexit[8])(void);
static int s_natexit;
static void (*s_exitHandler)(int status);

int atexit(void (*fn)(void))
{
    if (s_natexit >= 8) return -1;
    s_atexit[s_natexit++] = fn;
    return 0;
}

void sr_setExitHandler(void (*fn)(int status)) { s_exitHandler = fn; }

void _Exit(int status)
{
    if (s_exitHandler) s_exitHandler(status);
    for (;;) {
    }
}

void exit(int status)
{
    while (s_natexit > 0) s_atexit[--s_natexit]();
    _Exit(status);
}

void abort(void) { _Exit(134); }

void sr_assertFail(const char *expr, const char *file, int line)
{
    fprintf(stderr, "assert %s (%s:%d)\n", expr, file, line);
    _Exit(134);
}

/* string.h (the mem* functions are nugget's) */
size_t strlen(const char *s)
{
    const char *p = s;
    while (*p) p++;
    return (size_t)(p - s);
}

char *strcpy(char *d, const char *s)
{
    char *r = d;
    while ((*d++ = *s++)) {
    }
    return r;
}

char *strncpy(char *d, const char *s, size_t n)
{
    size_t i = 0;
    for (; i < n && s[i]; i++) d[i] = s[i];
    for (; i < n; i++) d[i] = 0;
    return d;
}

char *strcat(char *d, const char *s)
{
    strcpy(d + strlen(d), s);
    return d;
}

char *strncat(char *d, const char *s, size_t n)
{
    char *p = d + strlen(d);
    while (n-- && *s) *p++ = *s++;
    *p = 0;
    return d;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return (unsigned char)*a - (unsigned char)*b;
}

int strncmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) {
        if (*a != *b || !*a) return (unsigned char)*a - (unsigned char)*b;
    }
    return 0;
}

static int lower(int c) { return c >= 'A' && c <= 'Z' ? c + 32 : c; }

int strncasecmp(const char *a, const char *b, size_t n)
{
    for (; n; n--, a++, b++) {
        int x = lower((unsigned char)*a), y = lower((unsigned char)*b);
        if (x != y || !x) return x - y;
    }
    return 0;
}

int strcasecmp(const char *a, const char *b) { return strncasecmp(a, b, (size_t)-1); }

char *strchr(const char *s, int c)
{
    for (;; s++) {
        if (*s == (char)c) return (char *)s;
        if (!*s) return NULL;
    }
}

char *strrchr(const char *s, int c)
{
    const char *r = NULL;
    for (;; s++) {
        if (*s == (char)c) r = s;
        if (!*s) return (char *)r;
    }
}

char *strstr(const char *h, const char *n)
{
    size_t len = strlen(n);
    for (; *h; h++) {
        if (!strncmp(h, n, len)) return (char *)h;
    }
    return len ? NULL : (char *)h;
}

void *memchr(const void *s, int c, size_t n)
{
    const unsigned char *p = (const unsigned char *)s;
    for (; n; n--, p++) {
        if (*p == (unsigned char)c) return (void *)p;
    }
    return NULL;
}

size_t strspn(const char *s, const char *set)
{
    size_t i = 0;
    while (s[i] && strchr(set, s[i])) i++;
    return i;
}

size_t strcspn(const char *s, const char *set)
{
    size_t i = 0;
    while (s[i] && !strchr(set, s[i])) i++;
    return i;
}

/* unistd.h */
int chdir(const char *path) { (void)path; return 0; }
int access(const char *path, int mode) { (void)path; (void)mode; return -1; }
unsigned sleep(unsigned s) { (void)s; return 0; }
int usleep(unsigned us) { (void)us; return 0; }

/* getopt_long: the long options of main.c (--unlock, --host=..., ...); the test kind passes them. */
#include "include/getopt.h"
char *optarg;
int optind = 1;

int getopt_long(int argc, char *const *argv, const char *shortopts, const struct option *opts, int *index)
{
    (void)shortopts;
    if (optind >= argc) return -1;
    const char *a = argv[optind];
    if (a[0] != '-' || a[1] != '-' || !a[2]) return -1;
    optind++;
    const char *name = a + 2, *eq = strchr(name, '=');
    size_t len = eq ? (size_t)(eq - name) : strlen(name);
    for (int i = 0; opts[i].name; i++) {
        if (strlen(opts[i].name) != len || strncmp(opts[i].name, name, len)) continue;
        if (index) *index = i;
        optarg = NULL;
        if (opts[i].has_arg == required_argument) {
            if (eq) optarg = (char *)eq + 1;
            else if (optind < argc) optarg = argv[optind++];
            else return '?';
        }
        if (opts[i].flag) {
            *opts[i].flag = opts[i].val;
            return 0;
        }
        return opts[i].val;
    }
    return '?';
}
