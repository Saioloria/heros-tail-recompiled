#ifndef HT_GPU_PASSES_H
#define HT_GPU_PASSES_H

/* Writes down the draws of a frame instead of sending them at once. Before they go to the card, passes into the same
 * targets are joined, and only what is needed later is stored and loaded again: with several samples a pixel that is far
 * more memory than the drawing itself touches, above all on cards that draw in tiles. */

#include <SDL3/SDL_gpu.h>

typedef struct {
    SDL_GPUTexture *color, *depth;
    int clear_color, clear_depth, clear_stencil;
    float color_value[4], depth_value;
    uint8_t stencil_value;
} Targets;

/* What follows is drawn into these. It goes on with the pass before when that has the same ones and nothing is cleared. */
void passes_target(const Targets *targets);
/* How many were begun so far: a new one starts without any state. */
uint32_t passes_number(void);
/* What is drawn next shows this picture, which may be the target of another pass. */
void passes_reads(SDL_GPUTexture *picture);
/* Makes the picture of the samples. */
void passes_resolve(SDL_GPUTexture *samples, SDL_GPUTexture *picture);
/* Whether the samples of a target were not kept at the end of a frame: only its picture is good. */
int passes_dropped(const SDL_GPUTexture *samples);
/* They are gone on with all the same: from now on they are kept. */
void passes_keep(const SDL_GPUTexture *samples);
/* A texture that is gone, whose address another one can get. */
void passes_forget(const SDL_GPUTexture *texture);

/* What is drawn between these two goes into a pass beside the others with targets of its own, which is sent before all of them.
 * With `anew` it begins empty and what waited there is forgotten. */
void passes_beside(SDL_GPUTexture *color, SDL_GPUTexture *depth, int anew);
void passes_beside_ends(void);

/* As SDL's functions of these names. */
void pass_viewport(float width, float height);
void pass_scissor(SDL_Rect area);
void pass_blend_color(SDL_FColor color);
void pass_stencil(uint8_t reference);
/* `tests` says that it looks at the depth or the stencil, or writes them. */
void pass_pipeline(SDL_GPUGraphicsPipeline *pipeline, int tests);
void pass_vertex_data(uint32_t slot, const void *data, uint32_t size);
void pass_pixel_data(const void *data, uint32_t size);
void pass_textures(const SDL_GPUTextureSamplerBinding *textures, uint32_t count);
void pass_draw(uint32_t vertices);
void pass_draw_indexed(uint32_t vertex_offset, uint32_t index_offset, int wide, uint32_t count);

/* Vertices of the pipeline's own, once for each of `count` entries of a buffer from an offset in bytes on. */
void pass_draw_instances(SDL_GPUBuffer *buffer, uint32_t offset, uint32_t vertices, uint32_t count);

/* Whether anything waits to be sent. */
int passes_waiting(void);
/* Sends it. With `frame_ends` samples and depth that the next frame begins by clearing are not kept. */
void passes_send(SDL_GPUCommandBuffer *buffer, SDL_GPUBuffer *vertices, SDL_GPUBuffer *indices, int frame_ends);

#endif
