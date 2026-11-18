/*
 * peaks_twin.c — the host twin's pool report (P06 WP3). With SR_TWIN_PEAKS=1 in the environment, the twin prints at
 * exit, for each pool and buffer the game fills from its start, the extent written during the run: the offset just
 * past the last non-zero byte (BSS starts zeroed and these arrays are never cleared back to zero past their use, so
 * that offset is the run's high-water mark, or a lower bound of it when a final element is written as zero).
 *
 * Each line: "peak <name> <bytes used> of <host bytes> (<fraction>) <elements used> of <elements>". The fraction is
 * what carries to the console: the element counts are the same on MIPS, the host sizes are not (intptr_t, pointers).
 * tools/ps1/twin/peaks.sh runs every input log and keeps the maximum per pool.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

#include "sonicr_types.h"
#include "vertex_struct.h"
#include "collect_effect.h"

extern intptr_t g_animRegTable[];
extern char g_gateHistoryBuf[];
extern unsigned short g_randomRingBuffer[];
extern uint32_t g_splineWaypointStorage[], g_objectStructStorage[], g_ringSpawnStorage[];
extern SrcVertex g_vertexArrayStorage[];
extern char g_polygonStorage[], g_charFaceStorage[];
extern int g_charLightingTable[], g_animFrameData[], g_limbMetaTable[];
extern unsigned char g_polyTypeTable[];
extern unsigned short g_taGhostBuffer[], g_taGhostSource[];
extern CollectEffect g_collectEffectBuf[];
extern int g_modelVertexCount, g_modelPolygonCount, g_objectCount, g_vertexIndexRunning, g_polygonIndexRunning;

static const struct {
    const char *name;
    const void *base;
    size_t bytes;   /* host size of the whole array */
    size_t elem;    /* host size of one element (a record, or a stride the code indexes by) */
    size_t stride;  /* 0, or a per-player stride: the report is then the largest extent within one stride */
} s_pools[] = {
    {"g_animRegTable", g_animRegTable, sizeof(intptr_t) * SR_ANIM_REG_ENTRIES * 10, sizeof(intptr_t) * 10, 0},
    {"g_gateHistoryBuf", g_gateHistoryBuf, 5 * 0x800, 1, 0x800},
    {"g_randomRingBuffer", g_randomRingBuffer, 2 * SR_RANDOM_TABLE_SHORTS, 1, 0},
    {"g_splineWaypointStorage", g_splineWaypointStorage, 4 * SR_SPLINE_STORAGE_WORDS, 12, 0},
    {"g_objectStructStorage", g_objectStructStorage, 4 * SR_OBJECT_ENTRIES * 17, 68, 0},
    {"g_ringSpawnStorage", g_ringSpawnStorage, 4 * SR_RING_ENTRIES * 4, 16, 0},
    {"g_vertexArrayStorage", g_vertexArrayStorage, sizeof(SrcVertex) * SR_VERTEX_ENTRIES, sizeof(SrcVertex), 0},
    {"g_polygonStorage", g_polygonStorage, SR_POLYGON_ENTRIES * 48, 48, 0},
    {"g_charFaceStorage", g_charFaceStorage, SR_CHARFACE_ENTRIES * 48, 48, 0},
    {"g_charLightingTable", g_charLightingTable, 4 * 322000, 4, 0},
    {"g_animFrameData", g_animFrameData, 4 * 16384 * 6, 24, 0},
    {"g_limbMetaTable", g_limbMetaTable, 4 * SR_LIMB_ENTRIES * 6, 24, 0},
    {"g_polyTypeTable", g_polyTypeTable, 4096, 1, 0},
    {"g_taGhostBuffer", g_taGhostBuffer, 2 * 0x1600, 2, 0},
    {"g_taGhostSource", g_taGhostSource, 2 * 0x8000, 2, 0},
    {"g_posDataStorage", g_posDataStorage, 4 * SR_POSDATA_WORDS, 12, 0},
    {"g_collectEffectBuf", g_collectEffectBuf, sizeof(CollectEffect) * COLLECT_EFFECT_COUNT, sizeof(CollectEffect), 0},
};

static size_t extent(const unsigned char *p, size_t n)
{
    while (n > 0 && p[n - 1] == 0) n--;
    return n;
}

void twin_report_peaks(void)
{
    const char *on = getenv("SR_TWIN_PEAKS");
    if (!on || !*on || *on == '0') return;
    for (size_t i = 0; i < sizeof(s_pools) / sizeof(s_pools[0]); i++) {
        const unsigned char *b = s_pools[i].base;
        size_t used = 0;
        if (s_pools[i].stride) {
            for (size_t o = 0; o < s_pools[i].bytes; o += s_pools[i].stride) {
                size_t e = extent(b + o, s_pools[i].stride);
                if (e > used) used = e;
            }
        } else {
            used = extent(b, s_pools[i].bytes);
        }
        size_t total = s_pools[i].stride ? s_pools[i].stride : s_pools[i].bytes;
        size_t el = s_pools[i].elem;
        fprintf(stderr, "peak %s %zu of %zu (%.4f) %zu of %zu\n", s_pools[i].name, used, total,
                (double)used / (double)total, (used + el - 1) / el, total / el);
    }
    /* the running counters at the end of the run (a race log ends in the race: racers' models + the course) */
    fprintf(stderr, "count models %d vertices %d faces | running vertices %d faces %d | objects %d\n",
            g_modelVertexCount, g_modelPolygonCount, g_vertexIndexRunning, g_polygonIndexRunning, g_objectCount);
}

/* SR_POOL_CHECK (sonicr_types.h): a store would overflow its PS1 capacity. The console stops the same way (sr::stop). */
void sr_poolOverflow(const char *pool, int need, int capacity)
{
    fprintf(stderr, "twin: pool %s needs %d, capacity %d\n", pool, need, capacity);
    fflush(NULL);
    _Exit(3);
}
