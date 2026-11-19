/* Host twin (P06): stand-ins for hud_full.c when the twin leaves it out (Makefile TWIN_DROP). Generated from its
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

#ifndef SONICR_PS1_CONSOLE /* the console compiles hud_full.c's 2D layout (its draw-only HUD, P08 WP5) */
void DrawCheckpointComparison(int xPos, int yPos, int checkpointType) { (void)xPos; (void)yPos; (void)checkpointType; }
#endif
void DrawCollectEffectsD3D(CollectEffect *buf) { (void)buf; }
void DrawFootShadows(void) {  }
void DrawGroundParticlesD3D(int vpIdx) { (void)vpIdx; }
void DrawItemBoxD3D(void) {  }
#ifndef SONICR_PS1_CONSOLE /* the console compiles hud_full.c's 2D layout (its draw-only HUD, P08 WP5) */
void DrawLapCheckpoint(int xPos, int yPos, int playerIndex, int lapIndex, int checkpointType) { (void)xPos; (void)yPos; (void)playerIndex; (void)lapIndex; (void)checkpointType; }
#endif
#ifndef SONICR_PS1_CONSOLE /* the console compiles hud_full.c's 2D layout (its draw-only HUD, P08 WP5) */
void DrawLapTime(int xPos, int yPos, int lapTimeValue) { (void)xPos; (void)yPos; (void)lapTimeValue; }
#endif
#ifndef SONICR_PS1_CONSOLE /* the console compiles hud_full.c's 2D layout (its draw-only HUD, P08 WP5) */
void DrawMinimapWidget(char *vpPlayer) { (void)vpPlayer; }
#endif
void DrawMovingPickupShadow(int worldX, int worldY, int worldZ, int scale) { (void)worldX; (void)worldY; (void)worldZ; (void)scale; }
void DrawPickupShadows(void) {  }
#ifndef SONICR_PS1_CONSOLE /* the console compiles hud_full.c's 2D layout (its draw-only HUD, P08 WP5) */
void DrawPlayerCheckpoint(int xPos, int yPos, int playerIndex, int checkpointType) { (void)xPos; (void)yPos; (void)playerIndex; (void)checkpointType; }
#endif
#ifndef SONICR_PS1_CONSOLE /* the console compiles hud_full.c's 2D layout (its draw-only HUD, P08 WP5) */
void DrawReverseIndicator(Player *pl) { (void)pl; }
#endif
#ifndef SONICR_PS1_CONSOLE /* the console compiles hud_full.c's 2D layout (its draw-only HUD, P08 WP5) */
void DrawTimer(int xPos, int yPos, int depth, int timeInFrames, int displayMode) { (void)xPos; (void)yPos; (void)depth; (void)timeInFrames; (void)displayMode; }
#endif
#ifndef SONICR_PS1_CONSOLE /* the console compiles hud_full.c's 2D layout (its draw-only HUD, P08 WP5) */
void DrawTimerAndStatus(int vpIndex) { (void)vpIndex; }
#endif
void SrFrameLogic(void);
/* The frame: the state RenderHUD changes (src/frame_logic.c), no drawing. */
#ifdef SONICR_PS1_CONSOLE
/* The console (P08): the frame's state as in the twin, then the console draws the frame from the game's state once
 * the fiber has yielded (source/ps1/game/draw_frame.cpp). */
void sr_consoleFrameReady(void);
void RenderHUD(void) { SrFrameLogic(); sr_consoleFrameReady(); }
#else
void RenderHUD(void) { SrFrameLogic(); }
#endif
#ifndef SONICR_PS1_CONSOLE /* hud_full.c defines them in the console build */
int g_footShadowCtrl[80 * 4];
int g_footShadowVerts[80 * 64];
int g_pickupShadowVerts[10 * 12];
#endif
