#ifndef HT_GPU_COMMANDS_H
#define HT_GPU_COMMANDS_H

/* Collects draws and their data and sends both to the card. A batch's uploads all run before its
 * draws: a texture that was already drawn with needs a commands_flush() before its contents change. */

#include <SDL3/SDL_gpu.h>

void commands_start(SDL_GPUDevice *device);

/* The command buffer being recorded, with all draws so far in it, for whatever is no draw. commands_number() changes
 * with it. */
SDL_GPUCommandBuffer *commands_buffer(void);
uint32_t commands_number(void);

/* Makes sure that a draw's vertices and indices fit, which may flush. */
int commands_reserve(uint32_t vertex_bytes, uint32_t index_bytes);
/* Room for them, at `offset` in commands_vertices() and commands_indices(). */
void *commands_vertex_room(uint32_t size, uint32_t *offset);
void *commands_index_room(uint32_t size, uint32_t *offset);
SDL_GPUBuffer *commands_vertices(void);
SDL_GPUBuffer *commands_indices(void);

/* Room for a picture, copied to `region` before the recorded draws.
 * `row_pixels` is the width a row has in memory. */
void *commands_upload(const SDL_GPUTextureRegion *region, uint32_t size, uint32_t row_pixels);
/* Makes the smaller levels from the first after this batch's uploads. The
 * texture has to be one that can be drawn into. */
void commands_mipmaps(SDL_GPUTexture *texture);

/* As SDL_ReleaseGPUTexture(), but only once nothing that was recorded needs it any more. */
void commands_release(SDL_GPUTexture *texture);

/* Sends what was recorded. */
void commands_flush(void);
/* After a frame was sent: waits for those before it that the card should be done with by now. Without that the window's pictures stand in line
 * behind all of them, and most are never shown. */
void commands_keep_up(void);
/* For how many ms the card was waited for since the start. Any thread. */
uint32_t commands_waited(void);
/* What was drawn is on the way to the card, with nothing more to come for this frame (passes.h). Copies of it can follow. */
void commands_frame_ends(void);
/* Flushes and waits until the card is done. */
void commands_finish(void);

#endif
