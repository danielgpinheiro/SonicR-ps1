/* Host twin (P06): stand-ins for render_track_d3d.c when the twin leaves it out (Makefile TWIN_DROP). Generated from its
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

void RenderBalloonModelForRace(int posX, int posY, int posZ, int pitchAngle, int yawAngle, int rollAngle, int lightX, int lightY, int lightZ) { (void)posX; (void)posY; (void)posZ; (void)pitchAngle; (void)yawAngle; (void)rollAngle; (void)lightX; (void)lightY; (void)lightZ; }
void RenderParallaxStripsD3D(int vpIdx) { (void)vpIdx; }
void RenderWaterReflectionD3D(int vpIdx) { (void)vpIdx; }
void SubmitGroundShadow(intptr_t param) { (void)param; }
int TrackViewportReject(SrcVertex *const *pv, int n) { (void)pv; (void)n; return 0; }
void UpdateTrackVertexColors(void) {  }
