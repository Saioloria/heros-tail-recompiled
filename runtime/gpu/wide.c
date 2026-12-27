#include "wide.h"

#include <SDL3/SDL_stdinc.h>

#include "vertices.h"

enum { WIDTH = 640, HEIGHT = 480, MIDDLE = WIDTH / 2 };

static float squeeze = 1.0f;

void wide_set_squeeze(float value)
{
    squeeze = value;
}

static float moved(float x)
{
    return MIDDLE + (x - MIDDLE) * squeeze;
}

WideChange wide_change(const Nv2aRawBatch *batch, const Surface *target, int flat, uint32_t picture, SDL_Rect *clip)
{
    enum { REAL_PICTURE = 128, VIEWPORT_OFFSET = 96 - 37 };
    const bool window = clip->x > 0 || clip->w < WIDTH;
    const int right = clip->x + clip->w;
    float low, high, middle;

    if (squeeze == 1.0f || target->width != WIDTH || target->height != HEIGHT)
        return (WideChange){ 1.0f, 0.0f };
    /* Drawn into the corner before the picture itself, and then copied from there, as the shopkeeper's hologram is. */
    if (window && !clip->x && !clip->y && clip->h < HEIGHT)
        return (WideChange){ 1.0f, 0.0f };
    if (window) {
        clip->x = (int)SDL_floorf(moved((float)clip->x));
        clip->w = (int)SDL_ceilf(moved((float)right)) - clip->x;
    }
    if (!flat) {
        middle = batch->constants[VIEWPORT_OFFSET][0];
        return (WideChange){ 1.0f, window ? (moved(middle) - middle) / MIDDLE : 0.0f };
    }
    /* Fades, the glow and whatever else covers the whole screen goes on doing so. A plain colour is a small white
     * texture. */
    if (picture < REAL_PICTURE && vertices_span(batch, 0, 0, &low, &high) && low < 1.0f && high >= WIDTH)
        return (WideChange){ 1.0f, 0.0f };
    return (WideChange){ squeeze, 0.0f };
}
