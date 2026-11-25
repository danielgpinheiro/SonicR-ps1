/*
 * P12e (plan D46, docs/ps1/debug-overlay.md): the hooks the debug overlay (platform/debug_overlay.cpp) reads the game
 * through. Only the debug kinds (gamedbg, gametestdbg: SR_DEBUG_OVERLAY 1) compile them; every other kind sees an
 * empty macro and nothing else, so its image does not change. C and C++.
 */
#ifndef SR_DEBUG_OVERLAY_H
#define SR_DEBUG_OVERLAY_H
#include "srbuild.h"

#if SR_DEBUG_OVERLAY
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* VRAM the loads fill (game_glue.cpp sr_consoleVramUpload marks each upload as it is asked for) */
void sr_dbgVramMark(int x, int y, int w, int h);
void sr_dbgVramScene(void);     /* a new scene: a course load begins, or the front end takes the arena back */
void sr_dbgVramShared(int on);  /* the racers' shared pages (CHR/SHR.PAK, ICN<n>.PAK) are being uploaded */
void sr_dbgVramSharedLost(void); /* sr_courseSharedLost: the front end wrote over them */
/* the course arena's used part, and the SPU's */
uint32_t sr_dbgCourseBytes(void);  /* game/sr_course.c: the course pack */
uint32_t sr_dbgFrontBytes(void);   /* game/front.c: the front end's lists and scratch, and its scene pack */
uint32_t sr_dbgOverlayBytes(void); /* ui/overlay.c: FRONT.OVL's code while it is loaded */
uint32_t sr_dbgSpuBytes(void);     /* audio/sound.cpp: SFX.BNK and the replay clip in SPU RAM */
#ifdef __cplusplus
}
namespace psyqo {
class GPU;
}
namespace sr {
/* demo.cpp, at the end of every frame() after the frame's own chain: the box, the toggle, the [PERF] line */
void debugOverlayFrame(psyqo::GPU &gpu, unsigned parity);
}
#endif
#define SR_DBG(call) call
#else
#define SR_DBG(call) ((void)0)
#endif

#endif
