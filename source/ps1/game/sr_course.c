/*
 * The console's course pack reader (P07 WP1/WP3): pack_twin.c's logic on the console's stdio (the CD device) and the
 * course arena. The course pack is read whole into the arena and checked (sr_packCheck); the texture pack is
 * streamed through a sector buffer for its CRC, and only its ground key mask (KEYM, 15 KiB) is kept: its texels go
 * to VRAM with the renderer (P09).
 */
#include <stdio.h>
#include <string.h>

#include "sr_pack.h"
#include "pack_core.h"
#include "game/sr_console.h"

static const uint8_t *s_pack;

static void stopWith(const char *what, const char *path, unsigned code)
{
    static char msg[96];
    snprintf(msg, sizeof(msg), "%s %s (%u)", what, path, code);
    sr_consoleStop(msg);
}

const uint8_t *sr_courseLoad(int course)
{
    char path[16];
    uint32_t room = 0;
    uint8_t *arena = sr_consoleCourseArena(&room);
    snprintf(path, sizeof(path), "CRS%d.PAK", course);
    s_pack = NULL;
    FILE *fp = fopen(path, "rb");
    if (!fp) stopWith("no", path, SR_PK_ABSENT);
    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (size <= 0 || (uint32_t)size > room) stopWith("course arena too small for", path, SR_PK_ROOM);
    if (fread(arena, 1, (size_t)size, fp) != (size_t)size) stopWith("read failed:", path, SR_PK_READ);
    fclose(fp);
    uint32_t st = sr_packCheck(arena, (uint32_t)size, SRPK_KIND_COURSE);
    if (st != SR_PK_OK) stopWith("check failed:", path, st);
    s_pack = arena;
    return s_pack;
}

const uint8_t *sr_courseSection(uint32_t id, uint32_t *size)
{
    if (!s_pack) {
        if (size) *size = 0;
        return NULL;
    }
    return sr_packSection(s_pack, id, size);
}

static uint32_t s_keyMask[SR_KEYM_BYTES / 4];
static int s_keyValid;

void sr_courseKeyLoad(int course, int snow)
{
    char path[16];
    static uint8_t buf[2048];
    s_keyValid = 0;
    if (course == 5) return; /* Radiant Emerald: no ground tiles, no snow set */
    snprintf(path, sizeof(path), "TEX%d%c.PAK", course, snow ? 'S' : 'N');
    FILE *fp = fopen(path, "rb");
    if (!fp) stopWith("no", path, SR_PK_ABSENT);
    fseek(fp, 0, SEEK_END);
    uint32_t size = (uint32_t)ftell(fp);
    fseek(fp, 0, SEEK_SET);
    /* header and section table first (the table fits the first sector: srconv keeps packs' tables small) */
    if (size < sizeof(buf) || fread(buf, 1, sizeof(buf), fp) != sizeof(buf)) stopWith("read failed:", path, SR_PK_READ);
    const struct SrPackHeader *h = (const struct SrPackHeader *)buf;
    if (h->kind != SRPK_KIND_TEX || h->version != SRPK_VERSION || h->size != size ||
        sizeof(*h) + h->nsec * sizeof(struct SrSectionEntry) > sizeof(buf))
        stopWith("bad header:", path, SR_PK_MAGIC);
    uint32_t keyOff = 0, keySize = 0, want = h->crc;
    const struct SrSectionEntry *sec = (const struct SrSectionEntry *)(buf + sizeof(*h));
    for (unsigned i = 0; i < h->nsec; i++) {
        if (!memcmp(sec[i].id, "KEYM", 4)) keyOff = sec[i].offset, keySize = sec[i].size;
    }
    if (keySize != SR_KEYM_BYTES || keyOff + keySize > size) stopWith("no ground key mask:", path, SR_PK_COUNTS);
    /* the CRC as sr_packCheck computes it (the crc field read as zero), the mask copied on the way */
    static const uint8_t zero[4];
    uint32_t crc = sr_crc32(buf, 16, 0);
    crc = sr_crc32(zero, 4, crc);
    crc = sr_crc32(buf + 20, sizeof(buf) - 20, crc);
    for (uint32_t pos = 0; pos < size; pos += sizeof(buf)) {
        if (pos) {
            if (fread(buf, 1, sizeof(buf), fp) != sizeof(buf)) stopWith("read failed:", path, SR_PK_READ);
            crc = sr_crc32(buf, sizeof(buf), crc);
        }
        uint32_t lo = keyOff > pos ? keyOff : pos, hi = keyOff + keySize < pos + sizeof(buf) ? keyOff + keySize : pos + sizeof(buf);
        if (lo < hi) memcpy((uint8_t *)s_keyMask + (lo - keyOff), buf + (lo - pos), hi - lo);
    }
    fclose(fp);
    if (crc != want) stopWith("check failed:", path, SR_PK_CRC);
    s_keyValid = 1;
}

const uint32_t *sr_courseKeyMask(void) { return s_keyValid ? s_keyMask : NULL; }

void sr_poolOverflow(const char *pool, int need, int capacity)
{
    static char msg[96];
    snprintf(msg, sizeof(msg), "store full: %s %d > %d", pool, need, capacity);
    sr_consoleStop(msg);
}
