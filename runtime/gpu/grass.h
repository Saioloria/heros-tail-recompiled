#ifndef HT_GPU_GRASS_H
#define HT_GPU_GRASS_H

/* Blades on every piece of land that has one of the disc's grass textures. Each takes the colour, the painted light and the
 * shadow of the place it grows on, so that it belongs to the ground whatever level or texture pack that is. */

#include <SDL3/SDL_gpu.h>

#include "nv2a_backend.h"
#include "shaders.h"

/* The draw of the land the blades stand on, which has just been written down. */
typedef struct {
    const Nv2aRawBatch *batch;
    const VertexUniforms *vertex;
    const PixelUniforms *pixel;
    const SDL_GPUTextureSamplerBinding *textures;
    uint32_t texture_count;                     /* 2: the second one is the figures' shadow */
    uint32_t texture_id;                        /* its number in texture packs */
    int is_layer;                               /* it is itself such a second layer */
} GrassDraw;

void grass_start(SDL_GPUDevice *device);
/* 0 none, 1 thinner, 2 all of it. Between two frames. */
void grass_set(int level);
/* Any other land of a frame. Paths lie on the grass or a little above it, and nothing grows through them. Where one is `soft`, its
 * alpha says how much of it there is. */
void grass_covered(const Nv2aRawBatch *batch, uint32_t texture_id, int soft);
/* Whether it drew anything into the open pass, which then has a state of its own. */
int grass_draw(const GrassDraw *draw);
/* What was new in this frame is planted in the next one, when all that lies on it is known. */
void grass_next_frame(void);

#endif
