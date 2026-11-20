/* Host twin (P06): stand-ins for render_helpers.c when the twin leaves it out (Makefile TWIN_DROP). Generated from its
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

#ifndef SONICR_PS1_CONSOLE /* the console writes the tint page's CLUT (source/ps1/game/front.c, P11) */
void ColorizeTpageHiColor(int targetR, int targetG, int targetB) { (void)targetR; (void)targetG; (void)targetB; }
#endif
#ifndef SONICR_PS1_CONSOLE /* the console draws the menu models (source/ps1/game/front.c, P11) */
void Draw3DModelD3D(int xOffset, int yOffset, int zBase, int angleA, int rotation, int angleC, intptr_t objPtr, int scale) { (void)xOffset; (void)yOffset; (void)zBase; (void)angleA; (void)rotation; (void)angleC; (void)objPtr; (void)scale; }
#endif
void DrawSplitBorder(void) {  }
#ifndef SONICR_PS1_CONSOLE /* the console draws the HUD (source/ps1/game/hud.c, P08 WP5) */
void DrawTexturedQuad(int xPos, int yPos, int depth, int width, int height, int tpage, int uvX, int uvY, int uvW, int uvH, unsigned int color) { (void)xPos; (void)yPos; (void)depth; (void)width; (void)height; (void)tpage; (void)uvX; (void)uvY; (void)uvW; (void)uvH; (void)color; }
#endif
void FillVertexColorsByDepth(int r1, int g1, int b1, int r2, int g2, int b2) { (void)r1; (void)g1; (void)b1; (void)r2; (void)g2; (void)b2; }
void RenderBalloonModelForResultsScreen(int xOff, int yOff, int zBase, int angleA, int angleB, int angleC, int scaleDivisor, int colorR, int colorG, int colorB) { (void)xOff; (void)yOff; (void)zBase; (void)angleA; (void)angleB; (void)angleC; (void)scaleDivisor; (void)colorR; (void)colorG; (void)colorB; }
void UpdateVertexLightingPhase(Player *player) { (void)player; }
