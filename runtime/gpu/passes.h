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

/* Before the pass that shows a mirror, whatever is drawn there with a mirrored pipeline is drawn once more into `color`, small and upside down, as
 * the water shows it. `matrix` is what those shaders need as their block 3. `sky` leaves out everything else. Good for one frame. */
typedef struct {
    SDL_GPUTexture *color, *depth, *picture;
    uint32_t width, height;
    float matrix[4][4], empty[4];       /* and the colour of what nothing is drawn on */
    bool sky;
} Mirror;
void passes_mirror(const Mirror *mirror);
/* What is drawn next shows it. */
void passes_show_mirror(void);

/* As SDL's functions of these names. */
void pass_viewport(float width, float height);
void pass_scissor(SDL_Rect area);
void pass_blend_color(SDL_FColor color);
void pass_stencil(uint8_t reference);
/* `tests` says that it looks at the depth or the stencil, or writes them. */
void pass_pipeline(SDL_GPUGraphicsPipeline *pipeline, int tests);
/* `mirrored` draws the same in the mirror, NULL for what is not seen there. */
void pass_pipeline_mirrored(SDL_GPUGraphicsPipeline *pipeline, int tests, SDL_GPUGraphicsPipeline *mirrored, bool sky);
void pass_vertex_data(uint32_t slot, const void *data, uint32_t size);
void pass_pixel_data(uint32_t slot, const void *data, uint32_t size);
void pass_textures(const SDL_GPUTextureSamplerBinding *textures, uint32_t count);
void pass_draw(uint32_t vertices);
void pass_draw_indexed(uint32_t vertex_offset, uint32_t index_offset, int wide, uint32_t count);
/* From buffers that stay on the card: `first` from an offset on, for each corner or each of `times`, and `second`, NULL for none. */
void pass_draw_own(SDL_GPUBuffer *first, uint32_t offset, SDL_GPUBuffer *second, SDL_GPUBuffer *indices, int wide, uint32_t first_index,
                   uint32_t count, uint32_t times);

/* Whether anything waits to be sent. */
int passes_waiting(void);
/* Sends it. With `frame_ends` samples and depth that the next frame begins by clearing are not kept. */
void passes_send(SDL_GPUCommandBuffer *buffer, SDL_GPUBuffer *vertices, SDL_GPUBuffer *indices, int frame_ends);

#endif
