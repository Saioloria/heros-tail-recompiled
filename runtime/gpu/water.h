#ifndef HT_GPU_WATER_H
#define HT_GPU_WATER_H

/* Draws the water of a level: its own colour, clear where it is shallow, waves, foam at the shore (shore.h), rings around the figure, and what it
 * mirrors. For that the draws of a frame are sent once more, small and upside down (passes.h). */

#include <SDL3/SDL_gpu.h>

#include "../shore.h"
#include "passes.h"
#include "shaders.h"

typedef struct WaterLevel WaterLevel;

/* Any thread but the renderer's. NULL for none, or when there is no room on the card. */
WaterLevel *water_make(const Shore *shore, const LandWater *pictures, uint32_t count);
void water_free(WaterLevel *level);
/* Any thread, takes it: the water in the level of a slot of sunlight.h, NULL for none. */
void water_show(int slot, WaterLevel *level);
/* Any thread: where the file of that level lies in the game's memory. */
void water_place(int slot, uint32_t file);
/* Once a frame of the game, any thread: where the figure that is played stands, NULL without one, and how much time went by. */
void water_frame(const float at[3], float seconds);

/* The rest is for the renderer's thread. */
void water_start(SDL_GPUDevice *device);
/* 0 is off, 2 the most. */
void water_set(int strength);
void water_next_frame(void);
/* Whether there is any work for it in this frame. */
bool water_on(void);
/* What the picture at an address of the game's memory shows, NO_WATER while this is off. */
WaterKind water_kind(uint32_t address);

/* A batch of the sea of this height, which is so far from the camera, squared: `constants` are its own. Decides what the mirror of the next frame is level with. */
enum { WATER_PICTURES = 5 };        /* with the game's own as the first */
void water_batch(float height, float away, bool blended, const float (*constants)[4], const VertexUniforms *vertex, const float fog_color[4], uint32_t width, uint32_t height_in_pixels);
void water_pictures(SDL_GPUTextureSamplerBinding out[WATER_PICTURES - 1]);
/* The same for what only mirrors (MIRRORS): pictures and data for a shader that has others before them. */
enum { SHINE_PICTURES = 3, SHINE_DATA = 3 /* the block's number */ };
void water_shine(WaterKind kind, bool blended, uint32_t width, uint32_t height_in_pixels, const float fog_color[4]);
void water_shine_pictures(SDL_GPUTextureSamplerBinding out[SHINE_PICTURES]);
const void *water_shine_pixel(uint32_t *size);
/* Tells of a level piece, so that the mirror can be put there: its height and how far away it is, squared. */
void water_level_at(float height, float away);
/* Whether water of about this height was drawn in this frame. */
bool water_is_at(float height);
/* The block "Water", and its size. */
const void *water_pixel(uint32_t *size);
/* Whether what is drawn now has to be drawn in the mirror as well: at low strength only the sky is. */
bool water_mirrors(bool sky);

void water_shader_write(Text *out);
/* The function shines(), with its pictures from a number on. */
void water_shine_write(Text *out, int first_picture);

#endif
