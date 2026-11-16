/* Host twin (P06): the oracle's census and pictures need the desktop renderer; the twin has neither. */
#include <stdint.h>

#include "oracle.h"

void oracle_census_class(int c) { (void)c; }
void oracle_census_obj(int what) { (void)what; }
void oracle_census_view(int horizon, int top, int bottom, int left, int right, double bandH, int screenW,
                        int screenH, int hasWater)
{
    (void)horizon; (void)top; (void)bottom; (void)left; (void)right; (void)bandH; (void)screenW; (void)screenH;
    (void)hasWater;
}
void oracle_census_frame_end(void) {}
void oracle_census_close(void) {}
/* The oracle's far_pct run key is a census aid; the twin keeps the game's far distance. */
int oracle_far(int farClip) { return farClip; }
int oracle_png_write(const char *path, const uint32_t *argb, int w, int h)
{
    (void)path; (void)argb; (void)w; (void)h;
    return 0;
}
