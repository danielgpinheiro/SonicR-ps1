/*
 * Host twin (P06): stand-ins for the immediate-mode backend r_soft_backend.c, which the twin never builds.
 * Drawing does nothing; the frame ends at the present as in the oracle (no picture); SetViewportFromConfig sets the
 * viewport globals exactly as the backend does (the camera and the culls read them).
 */
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#include "sonicr_types.h"
#include "sonicr_globals.h"
#include "sonicr_functions.h"
#include "r_types.h"
#include "r_state.h"
#include "r_draw.h"
#include "oracle.h"

/* hud_full.c scales its scissor by backing / virtual height: the backend pins the ratio to 1. */
int g_glBackingWidth = 640;
int g_glBackingHeight = 480;
int g_glViewportOffsetX = 0;
int g_glViewportOffsetY = 0;

void BeginFrame(void) {}
void EndFrame(void) {}
void D3DAppClearBackBuffer(void) {}
void FinalizeMenuTexturesD3D(void) {}
void ProcessTpageStates(void) {}
#ifndef SONICR_PS1_CONSOLE /* the console draws the menus (source/ps1/game/front.c, P11) */
void RenderWavingMenuBackground(void) {}
#endif
/* The frame ends at the present, as in the oracle (no picture). */
void FlipD3D(void)
{
#ifdef SONICR_PS1_CONSOLE
    extern void sr_frontPresent(void);
    sr_frontPresent(); /* P11: the menu frame's list to the scene */
#endif
    oracle_frame_end(NULL, 0, 0);
}
void GL_KeepPixels(int tpage) { (void)tpage; }
void R_ClearNoColorKey(int tpage) { (void)tpage; }
void R_ClearTextureDirty(int tpage) { (void)tpage; }
void R_ClearTpageFilter(int tpage) { (void)tpage; }
void R_DrawQuad(const RenderVertex v[4]) { (void)v; }
void R_DrawTri(const RenderVertex v[3]) { (void)v; }
void R_DrawQuad2DSolid(float x0, float y0, float x1, float y1, float z, uint32_t color)
{
    (void)x0; (void)y0; (void)x1; (void)y1; (void)z; (void)color;
}
void R_FreezeTexture(int tpage) { (void)tpage; }
void R_ThawTexture(int tpage) { (void)tpage; }
void R_MarkTextureDirty(int tpage) { (void)tpage; }
#ifndef SONICR_PS1_CONSOLE /* the console keeps the blend mode (front.c, P11) */
void R_PushState(void) {}
void R_PopState(void) {}
void R_SetBlendMode(R_BlendMode mode) { (void)mode; }
#endif
void R_SetDepthWrite(int enable) { (void)enable; }
void R_SetFilter(R_FilterMode mode) { (void)mode; }
void R_SetScissor(int x, int y, int w, int h) { (void)x; (void)y; (void)w; (void)h; }
void R_DisableScissor(void) {}
void R_FlushState(void) {}
void R_ClearDepth(void) {}
void R_DrawTriFan(const RenderVertex *v, int count) { (void)v; (void)count; }
void R_SetTexEnv(R_TexEnvMode mode) { (void)mode; }
void R_SetTexture(int tpage) { (void)tpage; }
void R_SetNoColorKey(int tpage) { (void)tpage; }
void R_SetPendingRGBA(int tpage, unsigned char *rgba, int w, int h) { (void)tpage; (void)rgba; (void)w; (void)h; }
void R_SetTpageFilter(int tpage, R_FilterMode mode) { (void)tpage; (void)mode; }
void R_SetTpageGreen6(int tpage, int on) { (void)tpage; (void)on; }
void R_SetTpageRGBA8(int tpage, unsigned char *rgba) { (void)tpage; (void)rgba; }
void R_SetTpageSatBoost(int tpage, int k256) { (void)tpage; (void)k256; }
void R_UploadTextureSubRect(int tpage, int x, int y, int w, int h) { (void)tpage; (void)x; (void)y; (void)w; (void)h; }

/* Viewport state: copied from r_soft_backend.c (the camera and the culls read these globals). */
void SetViewportFromConfig(int *config)
{
    if (config == NULL) {
        return;
    }
    g_clipLeft = config[0];
    g_clipLeftDouble = g_clipLeft * 2;
    g_clipTop = config[1];
    g_clipRight = config[2];
    g_clipBottom = config[3];
    g_projScaleX = config[4];
    g_projScaleXCurrent = config[5];
    g_projScaleY = config[6];
    g_screenCenterX = config[7];
    g_screenCenterY = config[8];
    g_screenWidthFull = config[9];
    g_screenHeightFull = config[0xa];
    g_vpClipLeft10 = config[0xb];
    g_vpClipRight10 = config[0xc];
    g_vpClipLeft16 = config[0xd];
    g_vpClipRight16 = config[0xe];
    g_vpParam0F = config[0xf];
    g_vpParam10 = config[0x10];
}

