/*
 * Host twin (P06): the PlayStation platform calls the twin implements on the oracle's virtual clock.
 */
#include <stdint.h>

#include "platform.h"

/* WaitForFrameCap for SONICR_PS1: the frame ends at frameStartMs + 33 ms of the tick clock, the same end the
 * desktop loop reaches on the oracle (it sleeps until 33 ms have passed and pumps the input in between). */
void platform_frame(uint32_t frameStartMs)
{
    int elapsed = (int)(platform_get_time_ms() - frameStartMs);
    if (elapsed < 33) {
        platform_pump_events();
        platform_sleep_ms(33 - elapsed);
    }
}
