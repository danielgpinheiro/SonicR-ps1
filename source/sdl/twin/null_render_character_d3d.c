/* Host twin (P06): stand-ins for render_character_d3d.c when the twin leaves it out (Makefile TWIN_DROP). Generated from its
 * definitions; drawing does nothing. */
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#include "sonicr_types.h"
#include "sonicr_globals.h"
#include "sonicr_functions.h"
#include "r_types.h"
#include "r_state.h"
#include "r_draw.h"

void RenderAllCharacterModels(int numPlayers) { (void)numPlayers; }
void RenderCharacterD3D(Player *player) { (void)player; }
void SetupCharacterShadowQuad(Player *player) { (void)player; }
const int g_tailFaceMap[6][4] = {               /* ROM 0x4FC45C */
    {0,1,7,6}, {1,2,8,7}, {2,3,9,8}, {3,4,10,9}, {4,5,11,10}, {5,0,6,11},
};
const int g_tailSegVtx[4][12] = {               /* ROM 0x4FC39C */
    {175,176,178,179,177,174, 187,181,180,193,195,188},
    {184,185,197,192,191,194, 208,207,210,209,206,205},
    {303,304,306,308,307,305, 319,318,325,322,312,311},
    {320,321,326,314,315,323, 334,338,339,337,336,335},
};
