/* P10: a disc file into the SPU in pieces (audio/sr_sound.h). C, so it reads through the game's own stdio (the
 * console's CD device, game/cdfile.cpp) from the game's fiber. The buffer is borrowed from the heap for the call and
 * shrinks when the heap is short, so a load never needs more than a few KiB. */
#include <stdio.h>
#include <stdlib.h>
#include "audio/sr_sound.h"

long sr_sndReadFile(const char *path, void *dst, long n)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    const long got = (long)fread(dst, 1, (size_t)n, f);
    fclose(f);
    return got;
}

static long streamWith(FILE *f, void (*sink)(const void *data, uint32_t n, void *ctx), void *ctx, void *buf,
                       uint32_t piece)
{
    long total = 0;
    for (;;) {
        size_t n = fread(buf, 1, piece, f);
        if (!n) break;
        n = (n + 63) & ~(size_t)63; /* the SPU DMA moves 16-word chunks: a file's tail is padded to 64 by srconv */
        sink(buf, (uint32_t)n, ctx);
        total += (long)n;
        if (n < piece) break;
    }
    fclose(f);
    return total;
}

/* P11 WP7: with the caller's buffer (the boot's effects bank through the empty course arena: two reads, not 30) */
long sr_sndStreamFileWith(const char *path, void (*sink)(const void *data, uint32_t n, void *ctx), void *ctx,
                          void *buf, uint32_t piece)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    return streamWith(f, sink, ctx, buf, piece & ~(uint32_t)2047);
}

long sr_sndStreamFile(const char *path, void (*sink)(const void *data, uint32_t n, void *ctx), void *ctx,
                      uint32_t piece)
{
    FILE *f = fopen(path, "rb");
    if (!f) return -1;
    void *buf = NULL;
    for (; piece >= 2048 && !(buf = malloc(piece)); piece >>= 1) {
    }
    if (!buf) {
        fclose(f);
        return -1;
    }
    const long total = streamWith(f, sink, ctx, buf, piece);
    free(buf);
    return total;
}
