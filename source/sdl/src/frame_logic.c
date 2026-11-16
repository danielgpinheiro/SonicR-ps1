/*
 * frame_logic.c — PlayStation build (SONICR_PS1): the game state RenderHUD changes while it draws.
 *
 * The desktop RenderHUD (hud_full.c, binary 0x004CD2A8) is the per-frame scene driver, and the decompiled draw code
 * changes game state on the way: the viewport and camera globals, the sky / playfield state, balloon animation, the
 * READY / SET / GO sounds, the wrong-way detection with its counter, the culling of ground particles that fail the
 * depth test, the weather particle passes, the pause and fade overlays. The PlayStation build has its own renderer
 * and does not compile hud_full.c; SrFrameLogic() repeats those changes in RenderHUD's order, without drawing, and
 * the console's frame calls it where the desktop calls RenderHUD. Proven against the oracle by the host twin
 * (tools/ps1/twin_suite.sh, docs/ps1/p06-report.md): a call missing here shows as a trace difference.
 */
#ifdef SONICR_PS1

#include "sonicr_types.h"
#include "sonicr_globals.h"
#include "sonicr_functions.h"
#include "player_struct.h"
#include "nearclip.h"

void SetViewportClipRect(int *camBlock);
extern void SetViewportFromConfig(int *);
extern void DrawSnowParticlesGate(int vp);
extern GroundParticle g_particleSlots[];
extern int g_particleOwner[];
extern int g_renderStateBlock[];

void SrFrameLogic(void);

/* DrawReverseIndicator (0x004D2600) without the REVERSE picture: wrong-way detection and its display counter. */
static void WrongWayLogic(Player *pl)
{
    if (g_postRaceCameraMode != 0) {
        return;
    }
    if (g_raceType != RACE_GP) {
        if (g_raceType != RACE_MULTIPLAYER) {
            return;
        }
        if (g_raceSubMode != SUBMODE_NORMAL) {
            return;
        }
    }
    /* unsigned, as the binary (JAE): see hud_full.c */
    unsigned int progress = (unsigned int)pl->trackProgress;
    unsigned int savedProgress = (unsigned int)pl->progressHighWater;
    if (progress + 0xE00000u < savedProgress) {
        if (progress + 0x2800000u >= savedProgress) {
            pl->progressHighWater = (int)(progress + 0xE00001u);
            int wrongWayCount = pl->_unk_0x1E4;
            if (wrongWayCount < 0xA) {
                if (g_isPaused == 0) {
                    PlaySoundEffect(1, 0, 0);
                }
                pl->_unk_0x1E4 += 0x20;
            }
        }
        else {
            pl->progressHighWater = (int)progress;
        }
    }
    int displayCount = pl->_unk_0x1E4;
    if (displayCount > 0 && g_isPaused == 0) {
        pl->_unk_0x1E4 -= 1;
    }
}

/* DrawTimerAndStatus (0x004D2C5C) without drawing: the wrong-way check, then the countdown sounds, which the binary
 * reaches unless the post-race camera is on (every post-race path returns before them). */
static void StatusLogic(int vpIndex)
{
    Player *vpPlayer = &((Player *)g_playerBase)[vpIndex];
    WrongWayLogic(vpPlayer);
    if (g_postRaceCameraMode != 0) {
        return;
    }
    if (g_isNetworkGame != 0 || vpIndex == 0) {
        if (g_introCountdown == 0x3B) {
            PlaySoundEffect(0x35, 0, 0);       /* READY */
        } else if (g_introCountdown == 0x1D) {
            PlaySoundEffect(0x36, 0, 0);       /* SET */
        } else if (g_introTimer == 0x3C) {
            PlaySoundEffect(0x37, 0, 0);       /* GO */
        }
    }
}

/* DrawGroundParticlesD3D (0x0045B9xx) without drawing: a slot owned by this viewport whose corner fails the depth
 * test (behind the camera or past the far distance) is freed. Integer, as the original. */
static void GroundParticleLogic(int vpIdx)
{
    if (g_tpageStateArray[g_tpageParallax1] != 4) {
        return;
    }
    int camY_R2 = g_viewMtx12 * -g_camIntY;
    for (int slot = 0; slot < 16; slot++) {
        GroundParticle *gp = &g_particleSlots[slot];
        if (g_renderStateBlock[slot] == 0) {
            continue;
        }
        for (int c = 0; c < 4; c++) {
            int dX = gp->corners[c].x - g_camIntX;
            int dZ = gp->corners[c].z - g_camIntZ;
            int cz = (g_viewMtx02 * dX + camY_R2 + g_viewMtx22 * dZ) / 4096;
            if (cz <= 0 || cz > g_farClipDepth) {
                if (g_particleOwner[slot] == vpIdx) {
                    g_renderStateBlock[slot] = 0;
                }
                break;
            }
        }
    }
}

void SrFrameLogic(void)
{
    unsigned int startViewport, viewportCount;
    if (g_netSessionActive == 0 && g_isNetworkGame == 0) {
        startViewport = 0;
        viewportCount = g_numHumans;
    }
    else {
        startViewport = (unsigned int)(unsigned short)g_localPlayerIndex;
        viewportCount = 1;
    }

    SetViewportFromConfig(g_viewportArray);
    if (g_numHumans > 1) {
        g_clipLeft = 0; g_clipTop = 0;
        g_clipRight = g_screenWidth - 1; g_clipBottom = g_screenHeight - 1;
    }
    g_scissorEdge = SCISSOR_NONE;
    g_cpuClipEdge = SCISSOR_NONE;

    unsigned int endVp = startViewport + viewportCount;
    for (unsigned int vp = startViewport; vp < endVp; vp++) {
        g_currentRenderCam = (int *)((char *)g_viewportConfigArray + vp * 0xC8);
        SetViewportFromConfig(g_viewportArray + vp * 21);
        SetViewportClipRect(g_currentRenderCam);
        g_scissorEdge = SCISSOR_NONE;
        if (g_numHumans > 1) {
            if (g_clipBottom < g_screenHeight - 1) g_scissorEdge |= SCISSOR_BOTTOM;
            if (g_clipTop > 0) g_scissorEdge |= SCISSOR_TOP;
            if (g_clipRight < g_screenWidth - 1) g_scissorEdge |= SCISSOR_RIGHT;
            if (g_clipLeft > 0) g_scissorEdge |= SCISSOR_LEFT;
        }
        g_cpuClipEdge = g_scissorEdge;

        ComputeParallaxAndPlayfieldState(vp, g_currentRenderCam);

        if (g_demoMode == DEMO_NONE) {
            StatusLogic((g_isNetworkGame != 0) ? g_localPlayerIndex : (int)vp);
        }
        if (g_raceSubMode == SUBMODE_BALLOON) {
            AnimateBalloons();
        }
        if (g_trackId != TRACK_RADIANT_EMERALD) {
            GroundParticleLogic((int)vp);
            DrawSnowParticlesGate(vp);     /* weather.c: also marks the precipitation particles in view */
        }
        DrawOtherParticles();              /* weather.c */

        g_scissorEdge = SCISSOR_NONE;
        g_cpuClipEdge = SCISSOR_NONE;
    }

    SetViewportFromConfig(g_viewportArray + 4 * 21);
    g_scissorEdge = SCISSOR_NONE;
    g_cpuClipEdge = SCISSOR_NONE;
    DrawPauseOverlay();                    /* pause_menu.c */
    if (g_fadeLevel < 0) {
        RenderFadeOverlay();               /* fade_overlay.c */
    }
}

#endif /* SONICR_PS1 */
