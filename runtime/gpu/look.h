#ifndef HT_GPU_LOOK_H
#define HT_GPU_LOOK_H

/* What a style (runtime/styles.h) draws over the finished world, before the glow and the display. Without any part nothing of
 * this runs, and the picture is the original's. */

#include <SDL3/SDL_gpu.h>

#include "gpu.h"

void look_start(SDL_GPUDevice *device);
/* Between two frames. */
void look_set(const GpuLook *look);
/* The world is finished when something that is not the world is drawn into first. Does nothing unless a world waits. */
void look_over_world(void);

#endif
