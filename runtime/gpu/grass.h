#ifndef HT_GPU_GRASS_H
#define HT_GPU_GRASS_H

/* Draws the grass of the meadows (meadow.h) as single blades. All of it lies on the card from the moment a level is loaded, so nothing is
 * made or dropped while the camera moves. */

#include <SDL3/SDL_gpu.h>

#include "../meadow.h"
#include "shaders.h"

typedef struct GrassLevel GrassLevel;

/* Any thread but the renderer's. NULL for none, or when there is no room on the card. */
GrassLevel *grass_make(const Meadow *meadow);
void grass_free(GrassLevel *level);
/* Any thread, takes it: what grows in the level of a slot of sunlight.h, NULL for nothing. */
void grass_show(int slot, GrassLevel *level);
/* Once a frame of the game, any thread: where the figure that is played stands, NULL without one, and how much time went by for the wind. */
void grass_frame(const float at[3], float seconds);

/* Any thread, for each gem in each frame: the grass stays low around this place. */
void grass_spares(const float at[3]);

/* The rest is for the renderer's thread. */
void grass_start(SDL_GPUDevice *device);
/* 0 is off, 2 the most. */
void grass_set(int strength, SDL_GPUSampleCount samples);
bool grass_on(void);
/* Its own shaders are there for so many samples. */
bool grass_is_made(SDL_GPUSampleCount samples);
void grass_next_frame(void);
/* Into the pass that is open. `constants` are those of a batch of the land. False when nothing was drawn, else the pass has other
 * pipelines, textures and data than before. */
bool grass_draw(const float (*constants)[4], const VertexUniforms *vertex, const PixelUniforms *pixel, SDL_GPUSampleCount samples);

#endif
