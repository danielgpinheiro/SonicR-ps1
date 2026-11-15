/* platform.h for the host oracle: no SDL, no window, no audio device, no events.
 * Time is the oracle's virtual clock; the keyboard is filled from the input
 * script through the game's own key map (pad 0 = player 1 keys, pad 1 =
 * player 2 keys), so menus and races read scripted input on the normal path. */
#include "oracle.h"
#include "platform.h"
#include "pad_bits.h"
#include "sonicr_types.h"
#include "sonicr_globals.h"
#include <string.h>

unsigned char s_keystate[256];

static void fill_keys(void)
{
    static const unsigned short bits[10] = {
        PAD_START, PAD_LEFT, PAD_RIGHT, PAD_UP, PAD_DOWN,
        PAD_JUMP, PAD_ACCEL, PAD_DRIFTL, PAD_DRIFTR, PAD_CAMERA
    };
    unsigned short pad[4];
    oracle_pads(pad);
    memset(s_keystate, 0, sizeof(s_keystate));
    for (int p = 0; p < 2; p++) {
        for (int b = 0; b < 10; b++) {
            if (pad[p] & bits[b]) {
                s_keystate[g_keyMappingData[p * 10 + b] & 0xFF] = 0x80;
            }
        }
    }
}

int platform_init(int width, int height, int fullscreen, const char *title)
{
    (void)width; (void)height; (void)fullscreen; (void)title;
    oracle_cfg();
    return 0;
}

void platform_shutdown(void)
{
}

const char *platform_base_path(void)
{
    return oracle_cfg()->game;
}

int platform_poll_events(unsigned char *keystateOut, int keystateSize)
{
    fill_keys();
    memcpy(keystateOut, s_keystate, keystateSize < 256 ? (size_t)keystateSize : 256);
    return 0;
}

void platform_pump_events(void)
{
    fill_keys();
}

int platform_init_gamepads(void)
{
    return 0;
}

int platform_poll_gamepads(unsigned short *joySlotState, int maxSlots)
{
    for (int i = 0; i < maxSlots; i++) joySlotState[i] = 0;
    return 0;
}

uint32_t platform_get_time_ms(void)
{
    return oracle_now_ms();
}

void platform_sleep_ms(int ms)
{
    oracle_sleep_ms(ms);
}

int platform_audio_init(void)
{
    return 0;
}

void platform_audio_shutdown(void)
{
}

void platform_gl_swap(void)
{
}

void platform_get_drawable_size(int *w, int *h)
{
    *w = 640;
    *h = 480;
}

int platform_net_init(void)
{
    return 0;
}

void platform_net_shutdown(void)
{
}

int platform_net_is_modem(void)
{
    return 0;
}

int platform_get_region(void)
{
    return 0;
}
