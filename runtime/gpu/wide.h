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

/* While a page of the game is spread out: how much farther its small windows are from the middle, 1 for not at all. The
 * letters in such a window go with the middle of the cell they are in, counted from its corner, NULL without any. */
void wide_set_page(float spread, const SDL_Rect *cells, int count);
/* Its parts that cut off what they hold, as they lie spread out. The game cuts at the edge of its 640 pixels too. */
void wide_set_windows(const SDL_Rect *windows, int count);

/* What to do with a batch and with its clip, which is changed. `picture` is how wide the batch's first texture is, 0
 * without one or when the game drew it itself. */
WideChange wide_change(const Nv2aRawBatch *batch, const Surface *target, int flat, uint32_t picture, SDL_Rect *clip);

#endif
