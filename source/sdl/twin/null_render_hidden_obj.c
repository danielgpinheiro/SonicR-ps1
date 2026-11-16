/* Host twin (P06): stand-ins for render_hidden_obj.c when the twin leaves it out (Makefile TWIN_DROP). Generated from its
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

void RenderHiddenSubEntry(int worldX, int worldZ, int worldY) { (void)worldX; (void)worldZ; (void)worldY; }
