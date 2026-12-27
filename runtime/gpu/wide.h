#ifndef HT_GPU_WIDE_H
#define HT_GPU_WIDE_H

/* The game draws the wider world by itself (widescreen.c). What lies on top is made for 4:3 and gets its shape back
 * here: everything flat, and the small windows with something of the world in them, such as the shop's. */

#include <SDL3/SDL_rect.h>

#include "nv2a_backend.h"
#include "surfaces.h"

typedef struct {
    float scale, offset;        /* of x, from -1 to 1 across the screen */
} WideChange;

/* The width of 4:3 over that of the picture, 1 for no change at all. */
void wide_set_squeeze(float squeeze);

/* What to do with a batch and with its clip, which is changed. `picture` is how wide the batch's first texture is, 0
 * without one or when the game drew it itself. */
WideChange wide_change(const Nv2aRawBatch *batch, const Surface *target, int flat, uint32_t picture, SDL_Rect *clip);

#endif
