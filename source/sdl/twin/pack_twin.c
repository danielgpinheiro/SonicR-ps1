/*
 * pack_twin.c — the host twin's course pack reader (P06 WP2): the console's course arena and checks, with host file
 * reads. The data folder is $SONICR_PS1DATA (tools/ps1/twin_suite.sh sets it to build/ps1data, srconv's output).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "sr_pack.h"
#include "memplan.h"

static uint8_t s_courseArena[SR_ARENA_COURSE_BYTES] __attribute__((aligned(4)));
static const uint8_t *s_pack;

static void twinStop(const char *what, const char *path, unsigned code)
{
    fprintf(stderr, "twin: %s %s (status %u)\n", what, path, code);
    exit(3);
}

const uint8_t *sr_courseLoad(int course)
{
    const char *dir = getenv("SONICR_PS1DATA");
    char path[1024];
    if (!dir) {
        twinStop("SONICR_PS1DATA is not set:", "", 0);
    }
    snprintf(path, sizeof(path), "%s/CRS%d.PAK", dir, course);
    s_pack = NULL;
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        twinStop("cannot open", path, SR_PK_ABSENT);
    }
    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    if (size <= 0 || (unsigned long)size > sizeof(s_courseArena)) {
        twinStop("larger than the course arena:", path, SR_PK_ROOM);
    }
    if (fread(s_courseArena, 1, (size_t)size, fp) != (size_t)size) {
        twinStop("read failed:", path, SR_PK_READ);
    }
    fclose(fp);
    uint32_t st = sr_packCheck(s_courseArena, (uint32_t)size, SRPK_KIND_COURSE);
    if (st != SR_PK_OK) {
        twinStop("check failed:", path, st);
    }
    s_pack = s_courseArena;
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
    const char *dir = getenv("SONICR_PS1DATA");
    char path[1024];
    s_keyValid = 0;
    if (course == 5) {
        return;   /* Radiant Emerald: no ground tiles, no snow set */
    }
    snprintf(path, sizeof(path), "%s/TEX%d%c.PAK", dir ? dir : ".", course, snow ? 'S' : 'N');
    FILE *fp = fopen(path, "rb");
    if (!fp) {
        twinStop("cannot open", path, SR_PK_ABSENT);
    }
    fseek(fp, 0, SEEK_END);
    long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    uint8_t *buf = (uint8_t *)malloc((size_t)size);
    if (!buf || fread(buf, 1, (size_t)size, fp) != (size_t)size) {
        twinStop("read failed:", path, SR_PK_READ);
    }
    fclose(fp);
    uint32_t st = sr_packCheck(buf, (uint32_t)size, SRPK_KIND_TEX);
    if (st != SR_PK_OK) {
        twinStop("check failed:", path, st);
    }
    uint32_t ks = 0;
    const uint8_t *k = sr_packSection(buf, SRPK_ID('K', 'E', 'Y', 'M'), &ks);
    if (!k || ks != SR_KEYM_BYTES) {
        twinStop("no ground key mask:", path, SR_PK_COUNTS);
    }
    memcpy(s_keyMask, k, SR_KEYM_BYTES);
    free(buf);
    s_keyValid = 1;
}

const uint32_t *sr_courseKeyMask(void)
{
    return s_keyValid ? s_keyMask : NULL;
}
