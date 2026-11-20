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

/* The ground tiles' key mask of course n (KEYM of TEXnN.PAK, or TEXnS.PAK when snow): 120 tiles x 32 rows of 32
 * bits, bit x of row y set where the texel is key green (IsOnTrackSurface: off the track). The console keeps it
 * when it uploads the texture pack; a course without ground tiles (Radiant Emerald) has none. */
#define SR_KEYM_BYTES (120u * 32u * 4u)
void sr_courseKeyLoad(int course, int snow);
const uint32_t *sr_courseKeyMask(void);   /* null when the course has none */
/* P09 (console): TintTrackGourauds on the loaded course pack's vertex colours (ps1/game/sr_course.c) */
void sr_courseTint(int tintR, int tintG, int tintB);

#endif
#endif
