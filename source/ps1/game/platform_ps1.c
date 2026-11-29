/*
 * platform.h on the console (P07 WP1). The clock is the tick clock (P06 WP1): a frame ends at frameStartMs + 33 ms,
 * as on the host twin, and platform_frame() is where the game's frame ends and its fiber yields to psyqo.
 *
 * TEST kind (SONICR_ORACLE): the oracle's own platform (source/sdl/oracle/platform_oracle.c: virtual clock, pads from
 * the input script, the key map) is linked beside this file, exactly as in the twin; this file adds platform_frame.
 * Other kinds: the same clock and key map here, with pad 1 from the console (docs/ps1/controls.md).
 */
#include <stdint.h>
#include <string.h>

#include "platform.h"
#include "pad_bits.h"
#include "sonicr_types.h"
#include "sonicr_globals.h"
#include "game/sr_console.h"

void platform_frame(uint32_t frameStartMs)
{
    /* source/sdl/twin/platform_twin.c, then the yield */
    int elapsed = (int)(platform_get_time_ms() - frameStartMs);
    if (elapsed < 33) {
        platform_pump_events();
        platform_sleep_ms(33 - elapsed);
    }
    sr_consoleYield();
}

#ifndef SONICR_ORACLE
static uint32_t s_nowMs;
unsigned char s_keystate[256];

/* The oracle's fill_keys (oracle/platform_oracle.c) with the console's pads 1 and 2 as players 1 and 2 (P15b WP1). */
static void fill_keys(void)
{
    static const unsigned short bits[10] = {PAD_START, PAD_LEFT,  PAD_RIGHT,  PAD_UP,     PAD_DOWN,
                                            PAD_JUMP,  PAD_ACCEL, PAD_DRIFTL, PAD_DRIFTR, PAD_CAMERA};
    memset(s_keystate, 0, sizeof(s_keystate));
    for (int p = 0; p < 2; p++) {
        unsigned short pad = sr_consolePadBits(p);
        for (int b = 0; b < 10; b++) {
            if (pad & bits[b]) s_keystate[g_keyMappingData[p * 10 + b] & 0xFF] = 0x80;
        }
    }
    /* P11 WP5: Circle is the PC's ESC (DIK_ESCAPE), the only way out of the Controls page's View Keys, Set Keys and
     * Set Joystick pages (screen_misc.c); no action is bound to it, so a race never sees it (docs/ps1/controls.md) */
    if (sr_consolePadCircle()) s_keystate[0x01] = 0x80;
}

int platform_init(int width, int height, int fullscreen, const char *title)
{
    (void)width; (void)height; (void)fullscreen; (void)title;
    return 0;
}
void platform_shutdown(void) {}
const char *platform_base_path(void) { return "."; }
int platform_poll_events(unsigned char *keystateOut, int keystateSize)
{
    fill_keys();
    memcpy(keystateOut, s_keystate, keystateSize < 256 ? (size_t)keystateSize : 256);
    return 0;
}
void platform_pump_events(void) { fill_keys(); }
int platform_init_gamepads(void) { return 0; }
int platform_poll_gamepads(unsigned short *joySlotState, int maxSlots)
{
    for (int i = 0; i < maxSlots; i++) joySlotState[i] = 0;
    return 0;
}
uint32_t platform_get_time_ms(void) { return s_nowMs; }
void platform_sleep_ms(int ms)
{
    if (ms > 0) s_nowMs += (uint32_t)ms;
}
int platform_audio_init(void) { return 0; }
void platform_audio_shutdown(void) {}
void platform_gl_swap(void) {}
void platform_get_drawable_size(int *w, int *h)
{
    *w = 640;
    *h = 480;
}
int platform_net_init(void) { return 0; }
void platform_net_shutdown(void) {}
int platform_net_is_modem(void) { return 0; }
int platform_get_region(void) { return 0; }

/* The oracle's silent mixer (oracle/sdl_fake.c) reads its clock and writes the sound log through these. */
uint32_t oracle_now_ms(void) { return s_nowMs; }
void oracle_sound_log(const char *fmt, ...) { (void)fmt; }
/* The present (twin/null_r_soft_backend.c FlipD3D) ends the oracle's frame; nothing to do outside the test kind. */
void oracle_frame_end(const uint32_t *fb, int w, int h)
{
    (void)fb; (void)w; (void)h;
}
#endif
