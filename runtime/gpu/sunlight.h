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
/* So many levels are known at once, each in a slot of its own: what is seen through a passage belongs to another one. */
enum { SUN_LEVELS = 4 };
/* Corners in the game's memory, which ones of the level's they are, which of its meshes, how far behind them their colours for healed land
 * begin, 0 for none, whether they are painted without alpha, and the matrix they are drawn with. */
typedef struct { uint32_t first, count, corner, mesh, healed; bool full; float matrix[4][3]; } SunPlace;

/* Any thread, takes the corners. By night it is the moon. Without a map there is no sun, but the pieces are known all the same.
 * NULL when there is no room on the card. */
SunLevel *sunlight_make(const SunMap *map, uint8_t (*corners)[4], uint32_t mesh_count, SunShare share, bool night);
/* Any thread. Takes the level, NULL for none. Its pieces are unknown until they are placed. */
void sunlight_show(int slot, SunLevel *level);
/* Any thread, takes what is painted anew in the level that is shown, which comes later. It does not appear at once. */
typedef struct SunPaint SunPaint;
void sunlight_paint_anew(int slot, SunPaint *paint);
/* Any thread but the renderer's, takes it. NULL for none, or when there is no memory. */
SunPaint *sunlight_paint_make(Bounce *bounce);
void sunlight_paint_free(SunPaint *paint);
/* Any thread, takes the list. */
void sunlight_place(int slot, SunPlace *places, uint32_t count);

/* The rest is for the renderer's thread. */
void sunlight_start(SDL_GPUDevice *device);
/* 0 is off, 2 the strongest: the sun, and what is painted anew. */
void sunlight_set(int strength, int painted);
void sunlight_next_frame(void);
/* What the shader gets as input 1 for each corner of a batch that is a piece of a level, else NULL. */
const uint8_t (*sunlight_piece(const Nv2aRawBatch *batch))[4];
/* What follows is about the level of the last batch that was a piece of one. This is its slot. */
int sunlight_slot(void);
/* Whether there is a sun in it and it is wanted. */
bool sunlight_shines(void);
/* For each corner of that batch how it is painted anew. */
const BounceCorner *sunlight_paint(void);
/* How far those meshes of a level have gone over to their second paint, 0 to 1. The one that was drawn last counts. */
float sunlight_healed(int slot, const uint16_t *meshes, int count);
/* What is painted anew in the level of a slot, or NULL. */
const Bounce *sunlight_bounce(int slot);
/* Of that batch: nothing in its corners lets an alpha test fail. */
bool sunlight_is_full(const Nv2aRawBatch *batch);
const SunVertex *sunlight_vertex(void);
/* A piece in this frame has told where the camera is, so what the above says about places is true. */
bool sunlight_sees(void);
/* For a level mirror at that height: from what a shader makes of a corner, x, y, w and 1, to the same upside down, and as the fourth row how high it
 * is. False while the camera is not known in this frame, or below it. */
bool sunlight_mirror(float height, float out[4][4]);
/* Where in the world a place of the last batch is that was a piece of a level, from its own coordinates. */
void sunlight_world(const float at[3], float out[3]);
/* The same for any batch, by the matrix it is drawn with. False while the camera is not known in this frame. */
bool sunlight_world_of(const Nv2aRawBatch *batch, const float at[3], float out[3]);
const SunPixel *sunlight_pixel(void);
/* The same for the level of a slot, whether it has a sun, and how much of what is painted anew is seen by now. */
const SunPixel *sunlight_pixel_of(int slot);
bool sunlight_shines_in(int slot);
float sunlight_painted(int slot);
/* The last batch that was a piece of a level is land, whose matrix is the camera's own. */
bool sunlight_is_land(void);
/* The heights of the ground and how open it is, and what the shader needs to know of them. */
enum { GROUND_PICTURES = 2 };
void sunlight_ground(SDL_GPUTextureSamplerBinding out[GROUND_PICTURES]);
void sunlight_ground_place(float ground[4], float size[4]);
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
