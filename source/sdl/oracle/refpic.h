/* Textured reference pictures (P09 WP0, `make ORACLE=1 REFPIC=1`): the raster of oracle/refpic.c and the
 * software backend's texture state it reads (src/r_soft_backend.c, under SONICR_REFPIC). */
#ifndef REFPIC_H
#define REFPIC_H
#include <stdint.h>
#include "r_types.h"

typedef struct {
    int tex, blend, texEnv;               /* tpage (-1 none), R_BlendMode, R_TexEnvMode */
    int depthTest, depthWrite, depthFunc; /* R_DepthFunc */
    int alphaTest;
    float alphaRef;
    int cx0, cy0, cx1, cy1;               /* inclusive clip rectangle in framebuffer pixels */
} RefpicState;

enum { REFPIC_NOKEY, REFPIC_GREEN6 };

int refpic_active(void);                 /* this frame is in dump=: rasterise it */
void refpic_clear(uint32_t *fb, int w, int h, int colour);   /* depth to far (and colour to black) */
void refpic_tex_flag(int tpage, int what, int on);
void refpic_fan(uint32_t *fb, int fw, int fh, float sclX, float sclY, const RenderVertex *v, int n,
                const RefpicState *st);

/* r_soft_backend.c */
const unsigned char *refpic_soft_rgba8(int tpage);
const unsigned char *refpic_soft_pending(int tpage, int *w, int *h);
#endif
