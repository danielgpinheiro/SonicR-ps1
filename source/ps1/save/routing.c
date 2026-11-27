/* Resident stdio dispatch. Disc calls pass through even while FRONT.OVL is loading. */
#include "save/storage.h"
#include "libc/include/sr_fdev.h"
#include <string.h>
extern int sr_frontLoaded(void);
extern void sr_frontOverlay(void);
extern const uint8_t *sr_coursePack(uint32_t *generation);
extern void *sr_cardOpenLoaded(enum CardFile, int, int, long *);
extern long sr_cardReadLoaded(void *, long, void *, long);
extern long sr_cardWriteLoaded(void *, const void *, long);
extern void sr_cardCloseLoaded(void *);
extern unsigned short g_taGhostBuffer[];
extern void __real_sr_cardDropCaches(void);
void __wrap_sr_cardDropCaches(void) {
    if (sr_frontLoaded()) __real_sr_cardDropCaches();
}
extern void *__real_sr_cardOpenLoaded(enum CardFile, int, int, long *);
void *__wrap_sr_cardOpenLoaded(enum CardFile kind, int idx, int write, long *size) {
    return sr_frontLoaded() ? __real_sr_cardOpenLoaded(kind, idx, write, size) : NULL;
}
extern long __real_sr_cardWriteLoaded(void *, const void *, long);
long __wrap_sr_cardWriteLoaded(void *h, const void *p, long n) {
    return sr_frontLoaded() ? __real_sr_cardWriteLoaded(h, p, n) : -1;
}
extern void __real_sr_cardCloseLoaded(void *);
void __wrap_sr_cardCloseLoaded(void *h) {
    if (sr_frontLoaded()) __real_sr_cardCloseLoaded(h);
}
static struct {
    int index, bytes;
    uint32_t header[3];
} pendingGhost = {-1,0,{0}};

static int identify(const char *path, enum CardFile *kind) {
    while (path[0] == '.' && path[1] == '/') path += 2;
    if (!strcasecmp(path, "SONICR.INF")) { *kind = CardOptions; return 0; }
    if (!strcasecmp(path, "JOYSTICK.INF")) { *kind = CardPad; return 0; }
    if (!strncasecmp(path, "SAVE/R", 6)) { *kind = CardSlots; path += 6; }
    else if (!strncasecmp(path, "GHOST/G", 7)) { *kind = CardGhost; path += 7; }
    else return -1;
    if (path[0] < '0' || path[0] > '9' || path[1] < '0' || path[1] > '9') return -1;
    if (strcasecmp(path + 2, *kind == CardSlots ? ".SAV" : ".GHO")) return -1;
    int i = 10 * (path[0]-'0') + path[1]-'0' - (*kind == CardSlots);
    return i >= 0 && i < 10 ? i : -1;
}

static void *openCard(const char *path, int write, long *size) {
    enum CardFile kind;
    int idx = identify(path, &kind);
    if (idx < 0 || sr_cardMode == CardAbsent || sr_cardMode == CardFull) return NULL;
    if (!sr_frontLoaded()) {
        if (write) {
            if (kind != CardGhost) return NULL;
            pendingGhost.index = idx;
            pendingGhost.bytes = 0;
            return &pendingGhost;
        }
        /* The boot reads its saves after InitDirectSound gave the arena back
         * (InitPadTypes, then LoadGameState's ghost scan), and the race setup's
         * ghost read comes after a menu took it. Read the overlay back for the
         * read; a race's course pack owns the arena, so never there. */
        if (sr_coursePack(NULL)) return NULL;
        sr_frontOverlay();
    }
    return sr_cardOpenLoaded(kind, idx, write, size);
}
static long writeCard(void *handle, const void *src, long n) {
    if (handle != &pendingGhost) return sr_cardWriteLoaded(handle, src, n);
    if (pendingGhost.bytes < 12) {
        if (n > 12 - pendingGhost.bytes) return -1;
        memcpy((char *)pendingGhost.header + pendingGhost.bytes, src, n);
    } else if (src != g_taGhostBuffer || n != (long)pendingGhost.header[2]*2 || n > 11264) return -1;
    pendingGhost.bytes += n;
    return n;
}
static void closeCard(void *handle) {
    if (handle != &pendingGhost) sr_cardCloseLoaded(handle);
}
void sr_cardFlushPending(void) {
    if (pendingGhost.index < 0) return;
    long size = 0;
    if (pendingGhost.bytes >= 12 && pendingGhost.header[2] <= 5632 &&
        pendingGhost.bytes == 12 + (int)pendingGhost.header[2]*2) {
        void *h = sr_cardOpenLoaded(CardGhost, pendingGhost.index, 1, &size);
        if (h) {
            sr_cardWriteLoaded(h, pendingGhost.header, 12);
            sr_cardWriteLoaded(h, g_taGhostBuffer, pendingGhost.bytes - 12);
            sr_cardCloseLoaded(h);
        }
    }
    pendingGhost.index = -1;
}
void sr_cardRegister(void) {
    static const sr_fdev device = {openCard, sr_cardReadLoaded, writeCard, closeCard};
    sr_stdioAddDevice(&device);
}
