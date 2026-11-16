/*
 * pack_twin.c — the host twin's course pack reader (P06 WP2): the console's course arena and checks, with host file
 * reads. The data folder is $SONICR_PS1DATA (tools/ps1/twin_suite.sh sets it to build/ps1data, srconv's output).
 */
#include <stdio.h>
#include <stdlib.h>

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
