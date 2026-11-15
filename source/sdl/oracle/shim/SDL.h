/* Stand-in <SDL.h> for the host oracle build (make ORACLE=1): only what the
 * upstream sound files use. Nothing here opens a device or a window. */
#ifndef ORACLE_SHIM_SDL_H
#define ORACLE_SHIM_SDL_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef uint8_t Uint8;
typedef int16_t Sint16;
typedef uint16_t Uint16;
typedef int32_t Sint32;
typedef uint32_t Uint32;
typedef int64_t Sint64;
typedef uint64_t Uint64;

#define SDLCALL
#define SDL_memset memset
#define AUDIO_S16 0x8010
#define SDL_AUDIO_BITSIZE(x) ((x) & 0xFF)

typedef struct { int value; } SDL_atomic_t;
static inline int SDL_AtomicSet(SDL_atomic_t *a, int v) { int old = a->value; a->value = v; return old; }
static inline int SDL_AtomicGet(SDL_atomic_t *a) { return a->value; }

#define RW_SEEK_SET 0
#define RW_SEEK_CUR 1
#define RW_SEEK_END 2
#define SDL_RWOPS_UNKNOWN 0
typedef struct SDL_RWops {
    Sint64 (*size)(struct SDL_RWops *ctx);
    Sint64 (*seek)(struct SDL_RWops *ctx, Sint64 offset, int whence);
    size_t (*read)(struct SDL_RWops *ctx, void *ptr, size_t size, size_t maxnum);
    size_t (*write)(struct SDL_RWops *ctx, const void *ptr, size_t size, size_t num);
    int (*close)(struct SDL_RWops *ctx);
    Uint32 type;
    union { struct { void *data1; void *data2; } unknown; } hidden;
} SDL_RWops;
SDL_RWops *SDL_AllocRW(void);
void SDL_FreeRW(SDL_RWops *rw);
#endif
