/* Host twin (P06): stand-ins for render_char_sprites.c when the twin leaves it out (Makefile TWIN_DROP). Generated from its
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

void RenderAirWaterEffect(int playerIdx) { (void)playerIdx; }
void RenderItemSprite(Player *player, int modelId, int itemType) { (void)player; (void)modelId; (void)itemType; }
void RenderNetworkPlayers(void) {  }
void RenderPlayerItemEffect(Player *player, int yOffset, int effectState, int modelId) { (void)player; (void)yOffset; (void)effectState; (void)modelId; }
void SubmitCharacterSprite(Player *player, int yOffset, int charId) { (void)player; (void)yOffset; (void)charId; }
