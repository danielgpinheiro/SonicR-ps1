/* Dreamcast-compatible game file contents, carried in four PS1 card files.
 * The menu's slot and ghost scans share their bundle until the scan ends. */
#include "save/storage.h"
#include "libc/include/sr_fdev.h"
#include <stdlib.h>
#include <string.h>
#define LZFX_HLOG 10
#include "../../dc/src/lzfx.h"

enum { SLOT = 2216, SLOTS = 10 + 10 * SLOT, GHOST = 11276, BUDGET = 20480, INDEX = 88 };
struct Chunk { uint32_t raw, mode; };
struct GhostDir { uint32_t magic, next; struct { uint32_t length, seq; } entry[10]; };
struct Handle { enum CardFile kind; int index, writing, used, cap; unsigned char *bytes; };
static unsigned char *slots, *ghosts;
static int ghostBytes;
static int lastGhost = -1;
static uint32_t lastHeader[3];
extern uint16_t g_taGhostBuffer[];

void sr_cardDropCaches(void) {
    free(slots); slots = NULL;
    free(ghosts); ghosts = NULL; ghostBytes = 0;
}
static int pack(const void *data, unsigned n, void *out) {
    struct Chunk h = {n, 0};
    unsigned packed = n;
    unsigned char *body = (unsigned char *)out + sizeof(h);
    if (n > 1024 && lzfx_compress(data, n, body, &packed) >= 0 && packed < n) h.mode = 1;
    else { memcpy(body, data, n); packed = n; }
    memcpy(out, &h, sizeof(h));
    return sizeof(h) + packed;
}
static int unpack(const void *src, unsigned n, void *out, unsigned cap) {
    struct Chunk h;
    if (n <= sizeof(h)) return -1;
    memcpy(&h, src, sizeof(h));
    n -= sizeof(h);
    if (!h.raw || h.raw > cap) return -1;
    const unsigned char *body = (const unsigned char *)src + sizeof(h);
    if (h.mode == 0 && n == h.raw) memcpy(out, body, n);
    else if (h.mode == 1) {
        unsigned size = h.raw;
        if (lzfx_decompress(body, n, out, &size) < 0 || size != h.raw) return -1;
    } else return -1;
    return h.raw;
}
static int loadFlat(enum CardFile k, unsigned char *out, unsigned n) {
    unsigned char *p = malloc(n + 8);
    if (!p) return -1;
    int len = sr_cardRead(k, p, n + 8);
    if (len > 0 && unpack(p, len, out, n) != (int)n) {
        sr_cardMessage(CardDamaged, 1);
        len = -1;
    }
    free(p);
    return len;
}
static int storeFlat(enum CardFile k, const unsigned char *raw, unsigned n) {
    unsigned char *buf = malloc(n + 8);
    if (!buf) return 0;
    int size = pack(raw, n, buf);
    int ok = sr_cardStore(k, buf, size);
    free(buf);
    return ok;
}
static int loadSlots(void) {
    if (slots) return 1;
    slots = calloc(1, SLOTS);
    if (!slots) return 0;
    if (loadFlat(CardSlots, slots, SLOTS) >= 0) return 1;
    free(slots); slots = NULL;
    return 0;
}
static int loadGhosts(void) {
    if (ghosts) return 1;
    ghosts = malloc(BUDGET);
    if (!ghosts) return 0;
    ghostBytes = sr_cardRead(CardGhost, ghosts, BUDGET);
    struct GhostDir *d = (void *)ghosts;
    if (ghostBytes == 0) {
        memset(d, 0, INDEX);
        d->magic = 0x4f484731; d->next = 1;
        ghostBytes = INDEX;
        return 1;
    }
    if (ghostBytes >= INDEX && d->magic == 0x4f484731 && d->next) {
        unsigned end = INDEX;
        for (int i = 0; i < 10; ++i) {
            unsigned len = d->entry[i].length;
            if (len > (unsigned)ghostBytes - end) break;
            end += len;
            if (i == 9 && end == (unsigned)ghostBytes) return 1;
        }
    }
    if (ghostBytes > 0) sr_cardMessage(CardDamaged, 1);
    free(ghosts); ghosts = NULL; ghostBytes = 0;
    return 0;
}
static unsigned offset(int idx) {
    struct GhostDir *d = (void *)ghosts;
    unsigned at = INDEX;
    for (int i = 0; i < idx; ++i) at += d->entry[i].length;
    return at;
}
static void removeGhost(int idx) {
    struct GhostDir *d = (void *)ghosts;
    unsigned at = offset(idx), len = d->entry[idx].length;
    memmove(ghosts + at, ghosts + at + len, ghostBytes - at - len);
    d->entry[idx].length = d->entry[idx].seq = 0;
    ghostBytes -= len;
}
static int saveGhost(struct Handle *h) {
    if (h->used < 12 || ((uint32_t *)h->bytes)[2] > (GHOST-12)/2 ||
        (unsigned)h->used != 12 + 2 * ((uint32_t *)h->bytes)[2]) return 0;
    lastGhost = h->index;
    memcpy(lastHeader, h->bytes, 12);
    if (sr_cardMode == CardRamGhosts) return 1;
    int ok = 0;
    unsigned char *p = malloc(h->used + 8);
    if (p && loadGhosts()) {
        unsigned size = pack(h->bytes, h->used, p);
        struct GhostDir *d = (void *)ghosts;
        removeGhost(h->index);
        while (ghostBytes + size > BUDGET) {
            int oldest = -1;
            for (int i = 0; i < 10; ++i)
                if (d->entry[i].length && (oldest < 0 || d->entry[i].seq < d->entry[oldest].seq)) oldest = i;
            if (oldest < 0) break;
            removeGhost(oldest);
        }
        unsigned at = offset(h->index);
        memmove(ghosts + at + size, ghosts + at, ghostBytes - at);
        memcpy(ghosts + at, p, size);
        d->entry[h->index].length = size;
        d->entry[h->index].seq = d->next++;
        ghostBytes += size;
        ok = sr_cardStore(CardGhost, ghosts, ghostBytes);
    }
    free(p);
    if (!ok) sr_cardMode = CardRamGhosts;
    return ok;
}
void *sr_cardOpenLoaded(enum CardFile kind, int idx, int write, long *size) {
    int cap = kind == CardSlots ? SLOT : kind == CardOptions ? 160 : kind == CardPad ? 1128 : GHOST;
    struct Handle *h = malloc(sizeof(*h) + cap);
    if (!h) return NULL;
    *h = (struct Handle){kind, idx, write, 0, cap, (unsigned char *)(h+1)};
    if (write) return h;
    if (kind == CardGhost) {
        if (sr_cardMode == CardRamGhosts && idx == lastGhost) {
            h->used = 12 + 2 * lastHeader[2];
            memcpy(h->bytes, lastHeader, 12);
            memcpy(h->bytes+12, g_taGhostBuffer, h->used-12);
        } else if (sr_cardMode == CardNormal && loadGhosts()) {
            struct GhostDir *d = (void *)ghosts;
            if (d->entry[idx].length)
                h->used = unpack(ghosts + offset(idx), d->entry[idx].length, h->bytes, cap);
        }
    } else if (kind == CardSlots) {
        if (loadSlots() && slots[idx]) {
            memcpy(h->bytes, slots + 10 + idx*SLOT, SLOT); h->used = SLOT;
        }
    } else if (loadFlat(kind, h->bytes, cap) > 0) h->used = cap;
    if (h->used <= 0) { free(h); return NULL; }
    *size = h->used;
    return h;
}
long sr_cardReadLoaded(void *handle, long pos, void *buf, long n) {
    struct Handle *h = handle;
    memcpy(buf, h->bytes + pos, n);
    return n;
}
long sr_cardWriteLoaded(void *handle, const void *buf, long n) {
    struct Handle *h = handle;
    if (n < 0 || n > h->cap - h->used) return -1;
    memcpy(h->bytes + h->used, buf, n);
    h->used += n;
    return n;
}
static int closeOK;
int sr_cardCloseOK(void) { return closeOK; }
void sr_cardCloseLoaded(void *handle) {
    struct Handle *h = handle;
    if (h->writing) {
        closeOK = 0;
        if (h->kind == CardGhost) closeOK = saveGhost(h);
        else if (h->used == h->cap && h->kind == CardSlots) {
            if (loadSlots()) {
                slots[h->index] = 1;
                memcpy(slots + 10 + h->index*SLOT, h->bytes, SLOT);
                closeOK = storeFlat(CardSlots, slots, SLOTS);
            }
        } else if (h->used == h->cap) closeOK = storeFlat(h->kind, h->bytes, h->used);
        sr_cardDropCaches();
    }
    free(h);
}
