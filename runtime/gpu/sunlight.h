#ifndef HT_GPU_SUNLIGHT_H
#define HT_GPU_SUNLIGHT_H

/* Sun and shadows on what stands still in a level, from the map made when it was loaded (sun_map.h), and the shadows of figures from
 * the same side. A batch is known by where its corners lie in the game's memory, so figures, gems and everything else that moves
 * are never darker than in the original. */

#include <SDL3/SDL_gpu.h>

#include "../bounce.h"
#include "../sun_map.h"
#include "nv2a_backend.h"
#include "shaders.h"

typedef struct SunLevel SunLevel;
/* Corners in the game's memory, which ones of the level's they are, whether they are painted without
 * alpha, and the matrix they are drawn with. */
typedef struct { uint32_t first, count, corner; bool full; float matrix[4][3]; } SunPlace;

/* Any thread, takes the corners and the light of the lava, which may be NULL. By night it is the moon. Without a map there is no sun,
 * but the pieces are known all the same. NULL when there is no room on the card. */
SunLevel *sunlight_make(const SunMap *map, uint8_t (*corners)[4], Bounce *bounce, SunShare share, bool night);
/* Any thread. Takes the level, NULL for none. Its pieces are unknown until they are placed. */
void sunlight_show(SunLevel *level);
/* Any thread, takes the list. */
void sunlight_place(SunPlace *places, uint32_t count);

/* The rest is for the renderer's thread. */
void sunlight_start(SDL_GPUDevice *device);
/* 0 is off, 2 the strongest. */
void sunlight_set(int strength);
void sunlight_next_frame(void);
/* Whether there is a sun in this level and it is wanted. */
bool sunlight_shines(void);
/* What the shader gets as input 1 for each corner of a batch that is a piece of the level, else NULL. */
const uint8_t (*sunlight_piece(const Nv2aRawBatch *batch))[4];
/* For each corner of that batch what is added to its paint, or NULL. */
const uint8_t (*sunlight_paint(void))[4];
/* The light of this level's lava, or NULL. */
const Bounce *sunlight_bounce(void);
/* Of that batch: nothing in its corners lets an alpha test fail. */
bool sunlight_is_full(const Nv2aRawBatch *batch);
const SunVertex *sunlight_vertex(void);
/* A piece in this frame has told where the camera is, so what the above says about places is true. */
bool sunlight_sees(void);
const SunPixel *sunlight_pixel(void);
/* The map of the level and that of the figures. */
enum { SUN_PICTURES = 2 };
void sunlight_pictures(SDL_GPUTextureSamplerBinding out[SUN_PICTURES]);

/* A figure in the game's own texture of shadows, which looks down on them. It is kept until the land says where that looks from. */
void sunlight_figure(const Nv2aRawBatch *batch);
typedef struct { Nv2aRawBatch batch; float constants[VERTEX_CONSTANTS][4]; } SunFigure;
/* With the first batch of a frame that shows that texture. How many figures there are to draw, as the sun sees them. */
int sunlight_figures(const Nv2aRawBatch *land);
/* Some are kept, but nothing in this frame has told yet where the camera is. */
bool sunlight_figures_wait(void);
const SunFigure *sunlight_figure_number(int number);
enum { SUN_FIGURES_SIDE = 1024 };
SDL_GPUTexture *sunlight_figures_target(void);

#endif
