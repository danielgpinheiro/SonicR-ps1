/* P08: the console's race frame from the game's state (draw_frame.cpp). */
#pragma once

#include <stdint.h>

namespace sr {
struct Camera;
class World;
bool gameFrameReady();                              /* a race frame waits: true once, then cleared */
void gameCamera(Camera &cam, unsigned farPercent);  /* the game's camera this frame */
bool gameWorldBind(World &world);                   /* the loaded course bound (again after each course load) */
}  // namespace sr

extern volatile uint32_t g_srDrawReady, g_srDrawFrames;
