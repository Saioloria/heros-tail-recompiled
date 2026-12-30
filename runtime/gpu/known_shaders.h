#ifndef HT_GPU_KNOWN_SHADERS_H
#define HT_GPU_KNOWN_SHADERS_H

#include <stddef.h>
#include <stdint.h>

#include "pipelines.h"
#include "shaders.h"

/* Every shader and pipeline that was needed, each made only once and on threads of our own. What shader_list.h knows of and what
 * an earlier start needed, from shaders.bin in the user folder, is made ahead of the game. */

typedef struct {
    uint32_t inputs;
    int on_screen;              /* takes positions on the screen */
    uint64_t name;              /* for known_draw() */
} VertexShader;

void known_start(SDL_GPUDevice *device);
/* Begins to make what is known, for this many samples a pixel. */
void known_prepare(const char *folder, SDL_GPUSampleCount samples);
/* 1 when everything the game has used so far is there for this many samples, else it is being made. */
int known_ready(SDL_GPUSampleCount samples);
/* One the game may need. It is made ahead of it after known_prepare(), or else after known_more(). */
void known_learn(const uint32_t (*program)[4], uint32_t length, int kind, const PixelState *pixel, const PipelineState *state);
void known_more(void);
/* While nothing else is done: more threads until all that is known by now is made. */
void known_hurry(void);
/* How many of all that are made ahead are still missing, with those the game waits for. Any thread. */
uint32_t known_left(uint32_t *all);

/* For the renderer's thread. Nothing is made yet: these only give the two names. */
const VertexShader *known_vertex(const uint32_t (*program)[4], uint32_t start, uint32_t length, int kind);
uint64_t known_pixel(const PixelState *state);
/* The pipeline of the two with this state, whose own shaders stay NULL. One that is new takes a while: with `wait` it is
 * made now, else this is NULL until it is there. Also NULL when the card refuses it. */
SDL_GPUGraphicsPipeline *known_draw(const VertexShader *vertex, uint64_t pixel, const PipelineState *state, int wait);
/* One of the renderer's own, with its shaders in the state. */
SDL_GPUGraphicsPipeline *known_pipeline(const PipelineState *state);

#endif
