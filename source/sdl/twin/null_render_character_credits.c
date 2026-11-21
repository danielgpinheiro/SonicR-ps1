/* Host twin (P06): stand-ins for render_character_credits.c when the twin leaves it out (Makefile TWIN_DROP). Generated from its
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

#ifndef SONICR_PS1_CONSOLE /* P11 WP5: the console's is game/front.c */
void RenderCharacterCredits(int angleA, int angleB, int zOffset, int angleC, int angleD, int angleE, Player *player) { (void)angleA; (void)angleB; (void)zOffset; (void)angleC; (void)angleD; (void)angleE; (void)player; }
#endif
