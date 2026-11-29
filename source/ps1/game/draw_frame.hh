/* P08: the console's race frame from the game's state (draw_frame.cpp). */
#pragma once

#include <stdint.h>

namespace sr {
struct Camera;
struct ViewCfg;
class World;
bool gameFrameReady();                              /* a race frame waits: true once, then cleared */
void gameCamera(Camera &cam, unsigned farPercent);  /* the game's camera this frame (single player) */
void gameView(unsigned vp, Camera &cam, ViewCfg &view, unsigned farPercent); /* P15b: viewport vp's camera and rect */
bool gameWorldBind(World &world);                   /* the loaded course bound (again after each course load) */
}  // namespace sr
namespace psyqo {
class GPU;
}
namespace sr {
void gameVramService(psyqo::GPU &gpu);              /* main context: a VRAM copy the fiber asked for (game_glue.cpp) */
}  // namespace sr

extern volatile uint32_t g_srDrawReady, g_srDrawFrames;
