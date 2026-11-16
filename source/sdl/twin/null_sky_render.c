/* Host twin (P06): stand-ins for sky_render.c, which the twin leaves out (Makefile TWIN_DROP). It is drawing only: the
 * sky parallax state and the playfield quad, read by the desktop renderer, computed from the float camera fields the
 * PS1 build does not make (camera.c, render_scene.c). The PS1 world renderer computes them from the integer camera
 * (docs/ps1/renderer.md); docs/ps1/float-sites.md. */
#include "sonicr_types.h"
#include "sonicr_globals.h"
#include "sonicr_functions.h"

void SkyVertexTransform(float *vtx, int *cam) { (void)vtx; (void)cam; }
void ComputeParallaxAndPlayfieldState(int vpIdx, int *cam) { (void)vpIdx; (void)cam; }
void UpdatePlayfieldGridPositions(void) {}
