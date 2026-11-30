/*
 * P11 WP4: the front end's overlay (front.ld). Resident code calls the screens only through these stubs (the link
 * wraps each entry: -Wl,--wrap=<name>, source/ps1/build.mk): a stub loads FRONT.OVL into the course arena when it is
 * not there (dropping the course pack: every race setup loads its course again) and flushes the I-cache. A course
 * load takes the arena back (sr_frontOverlayLost, game/front.c sr_frontRaceLoad). tools/ps1/ovlgraph.py --check
 * fails the build when resident code names another front function.
 */
#include <stdint.h>
#include <stdio.h>

#include "common/syscalls/syscalls.h"
#include "game/sr_console.h"
#include "platform/debug_overlay.h"

extern uint8_t __sr_front_start[], __sr_front_end[];
extern void sr_courseDrop(void); /* sr_course.c */
void sr_frontOverlayLost(void);

static int s_loaded;
int sr_frontLoaded(void) { return s_loaded; }
void sr_cardFlushPending(void);
#ifdef SONICR_ORACLE
void sr_testOverlay(int done); /* gametest (testmode.c): heap in use and load time at each load */
#endif
volatile uint32_t g_srOverlayLoads; /* times FRONT.OVL was read (the round-trip check reads it) */

static void stopWith(const char *what)
{
    static char msg[64];
    snprintf(msg, sizeof(msg), "overlay: %s", what);
    sr_consoleStop(msg);
}

void sr_frontOverlay(void)
{
    if (s_loaded) return;
    const uint32_t want = (uint32_t)(__sr_front_end - __sr_front_start);
    sr_courseDrop();
#ifdef SONICR_ORACLE
    sr_testOverlay(0);
#endif
    FILE *fp = fopen("UI/FRONT.OVL", "rb");
    if (!fp) stopWith("no UI/FRONT.OVL");
    fseek(fp, 0, SEEK_END);
    const long size = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    /* the disc's file is the ELF's section padded to whole sectors */
    if (size < (long)want || size > (long)want + 2048) stopWith("FRONT.OVL is not this build's");
    if (fread(__sr_front_start, 1, want, fp) != want) stopWith("read failed: FRONT.OVL");
    fclose(fp);
    syscall_flushCache(); /* the BIOS A(44h): the new code, not the I-cache's old lines */
    s_loaded = 1;
    sr_cardFlushPending();
    g_srOverlayLoads++;
#ifdef SONICR_ORACLE
    sr_testOverlay(1);
#endif
}

void sr_frontOverlayLost(void) { s_loaded = 0; }

#define STUB(name)                                                                                                     \
    int __real_##name(void);                                                                                           \
    int __wrap_##name(void)                                                                                            \
    {                                                                                                                  \
        sr_frontOverlay();                                                                                             \
        return __real_##name();                                                                                        \
    }
STUB(SegaLogoScreen)
STUB(TravellersTalesLogoScreen)
/* Title screen build stamp (RSDK convention: "v <commit8>" read once from VERSION.TXT at disc root). */
volatile uint32_t sr_frontTitle;
volatile uint32_t g_srVersionFound;
char g_srVersionText[24] = "v unknown";
#ifndef SONICR_ORACLE
static int s_versionLoaded;
static void loadVersionTxt(void)
{
    if (s_versionLoaded) return;
    s_versionLoaded = 1;
    FILE *fp = fopen("VERSION.TXT", "rb");
    if (!fp) return;
    char buf[20];
    size_t got = fread(buf, 1, sizeof(buf) - 1, fp);
    fclose(fp);
    int n = 2; /* after "v " */
    for (size_t i = 0; i < got && i < 16 && buf[i] > ' '; i++) g_srVersionText[n++] = buf[i];
    if (n > 2) {
        g_srVersionText[n] = '\0';
        g_srVersionFound = 1;
    }
#if SR_DEBUG_OVERLAY
    const char *dev = " dev";
    for (int i = 0; dev[i] && n < (int)sizeof(g_srVersionText) - 1; i++) g_srVersionText[n++] = dev[i];
    g_srVersionText[n] = '\0';
#endif
}
#endif
int __real_TitleScreen(void);
int __wrap_TitleScreen(void)
{
    sr_frontOverlay();
#ifndef SONICR_ORACLE
    loadVersionTxt();
#endif
    sr_frontTitle = 1;
    int r = __real_TitleScreen();
    sr_frontTitle = 0;
    return r;
}
STUB(MainMenuScreen)
STUB(CharacterSelectScreen)
STUB(CourseSelectScreen)
/* P15: the VS lobby's whole duration, so the scene can put the cut's notice over its frames */
volatile uint32_t sr_frontVs;
int __real_MultiPlayerScreen(void);
int __wrap_MultiPlayerScreen(void) {
    sr_frontOverlay();
    sr_frontVs = 1;
    int r = __real_MultiPlayerScreen();
    sr_frontVs = 0;
    return r;
}
STUB(TimeAttackModeSelect)
STUB(MultiPlayerModeSelect)
STUB(OptionsMenuScreen)
STUB(LoadSaveScreen)
STUB(TimeRankingScreen)
STUB(CreditsScreen)
STUB(NetworkScreen)
STUB(NetworkScreenReentry)

int __real_ResultsScreen(int screenType);
int __wrap_ResultsScreen(int screenType)
{
    sr_frontOverlay();
    return __real_ResultsScreen(screenType);
}

#if SR_DEBUG_OVERLAY
/* P12e: FRONT.OVL's code in the arena (192 KiB on) while it is loaded */
uint32_t sr_dbgOverlayBytes(void) { return s_loaded ? (uint32_t)(__sr_front_end - __sr_front_start) : 0; }
#endif
