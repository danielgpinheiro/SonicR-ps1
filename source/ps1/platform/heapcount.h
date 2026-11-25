/*
 * The heap's bytes in use (P11 WP4, moved here in P12e): each block's size is in its header, the word before the
 * pointer (nugget common/libc/alloc.c), counted by wrapping the allocator's entry points (build.mk's --wrap flags for
 * gametest and gamedbg). Defines g_srHeapUsed and the wrappers: include it in exactly one file of a kind
 * (game/testmode.c in gametest, platform/heapcount.c in gamedbg).
 */
#ifndef SR_HEAPCOUNT_H
#define SR_HEAPCOUNT_H
#include <stddef.h>
#include <stdint.h>

volatile uint32_t g_srHeapUsed;
static uint32_t blockBytes(void *p) { return p ? ((uint32_t *)p)[-1] : 0; }
#define WRAP_ALLOC(name)                                                                                              \
    void *__real_##name(size_t n);                                                                                     \
    void *__wrap_##name(size_t n)                                                                                      \
    {                                                                                                                  \
        void *p = __real_##name(n);                                                                                    \
        g_srHeapUsed += blockBytes(p);                                                                                 \
        return p;                                                                                                      \
    }
#define WRAP_FREE(name)                                                                                               \
    void __real_##name(void *p);                                                                                       \
    void __wrap_##name(void *p)                                                                                        \
    {                                                                                                                  \
        g_srHeapUsed -= blockBytes(p);                                                                                 \
        __real_##name(p);                                                                                              \
    }
#define WRAP_FREE_SIZED(name)                                                                                         \
    void __real_##name(void *p, unsigned n);                                                                           \
    void __wrap_##name(void *p, unsigned n)                                                                            \
    {                                                                                                                  \
        g_srHeapUsed -= blockBytes(p);                                                                                 \
        __real_##name(p, n);                                                                                           \
    }
WRAP_ALLOC(libc_malloc)
WRAP_ALLOC(_Znwj)
WRAP_ALLOC(_Znaj)
WRAP_FREE(libc_free)
WRAP_FREE(_ZdlPv)
WRAP_FREE(_ZdaPv)
WRAP_FREE_SIZED(_ZdlPvj)
WRAP_FREE_SIZED(_ZdaPvj)
void *__real_libc_realloc(void *p, size_t n);
void *__wrap_libc_realloc(void *p, size_t n)
{
    const uint32_t old = blockBytes(p);
    void *q = __real_libc_realloc(p, n);
    if (q || !n) g_srHeapUsed = g_srHeapUsed - old + blockBytes(q);
    return q;
}
#endif
