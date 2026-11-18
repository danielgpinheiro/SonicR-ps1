/*
 * P07: the console's powf (source/ps1/libc/sr_math.c) against the host libm, on every input sound/sfx_sdl.c can give
 * it. sfx_ds_linear(dsVolume) = powf(t, 1.5f) with t = (dsVolume + 2500) / 2500 for dsVolume in -2500..0; the result
 * only leaves the file as integers: (int)(v * 256) and (int)(v * 128), v times the slot trim (1 or 154/256). Those
 * must be equal; the float itself may differ in its last bit (the host's powf is not correctly rounded).
 *   tools/ps1/twin/powcheck.sh
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
float sr_powf(float, float);
int main(void)
{
    static const float trims[2] = {1.0f, 154.0f / 256.0f};
    int n = 0, bits = 0, ints = 0;
    for (int ds = -2500; ds <= 0; ds++) {
        float t = (float)(ds + 2500) / (float)2500;
        float a = powf(t, 1.5f), b = sr_powf(t, 1.5f);
        bits += memcmp(&a, &b, 4) != 0;
        for (int k = 0; k < 2; k++) {
            float la = a * trims[k], lb = b * trims[k];
            n++;
            if ((int)(la * 256.0f) != (int)(lb * 256.0f) || (int)(la * 128) != (int)(lb * 128)) {
                ints++;
                printf("ds %d trim %d: gains differ\n", ds, k);
            }
        }
    }
    printf("powcheck: %d volume cases, integer gains differ in %d; float last-bit differences %d of 2501\n", n, ints,
           bits);
    return ints != 0;
}
