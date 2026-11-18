/*
 * Pack checks (P04-A, split out in P06): the part of the pack reader that both the console (pack.cpp) and the host
 * twin (source/sdl/twin) compile. Plain C, no psyqo. Formats: docs/ps1/asset-format.md, gen/srpack.h.
 */
#ifndef SR_PACK_CORE_H
#define SR_PACK_CORE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Same values as sr::PackStatus (pack.hh). */
enum {
    SR_PK_ABSENT = 0,  /* not on the disc */
    SR_PK_OK = 1,
    SR_PK_READ,        /* the read failed */
    SR_PK_ROOM,        /* larger than the arena */
    SR_PK_MAGIC,       /* magic, version or kind */
    SR_PK_SIZE,        /* header size vs the file, or not whole sectors */
    SR_PK_CRC,
    SR_PK_TABLE,       /* section table: order, alignment, range */
    SR_PK_COUNTS,      /* INFO counts vs section sizes, or an index out of range */
};

uint32_t sr_crc32(const uint8_t *data, uint32_t size, uint32_t crc);

/* Magic, version, kind, size, CRC-32 (crc field read as zero), section table, INFO counts and every index range. */
uint32_t sr_packCheck(const uint8_t *pack, uint32_t fileSize, uint16_t kind);
uint32_t sr_packCheckRead(const uint8_t *pack, uint32_t have, uint32_t fileSize, uint16_t kind);

/* Section by id, or null; *size gets its size (may be null). The pack must have passed sr_packCheck. */
const uint8_t *sr_packSection(const uint8_t *pack, uint32_t id, uint32_t *size);

#ifdef __cplusplus
}
#endif

#endif
