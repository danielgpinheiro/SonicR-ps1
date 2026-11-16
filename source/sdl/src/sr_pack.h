/*
 * sr_pack.h — PlayStation build (SONICR_PS1): the course pack the game's loaders read in place (P06).
 *
 * The console reads CRSn.PAK whole into its course arena (source/ps1/pack.*); the host twin reads the same file from
 * $SONICR_PS1DATA into a buffer of the same size (twin/pack_twin.c). Either one checks it with sr_packCheck and stops
 * on a failure, so a loader never sees a bad pack. Formats: docs/ps1/asset-format.md, source/ps1/gen/srpack.h.
 */
#ifndef SR_PACK_H
#define SR_PACK_H
#ifdef SONICR_PS1

#include <stdint.h>
#include "pack_core.h"
/* gen/srpack.h checks its record sizes with static_assert (C11: _Static_assert; no <assert.h> on the PS1) */
#ifndef static_assert
#define static_assert _Static_assert
#endif
#include "gen/srpack.h"

/* Reads and checks course n's pack (1..5) into the course arena; the previous course's pack is gone. */
const uint8_t *sr_courseLoad(int course);

/* Section of the pack sr_courseLoad read last; *size gets its size (may be null). Null when it is absent. */
const uint8_t *sr_courseSection(uint32_t id, uint32_t *size);

#define SR_SEC(a, b, c, d) SRPK_ID(a, b, c, d)

#endif
#endif
