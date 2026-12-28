#include "wide.h"

#include <SDL3/SDL_stdinc.h>

#include "vertices.h"

enum { WIDTH = 640, HEIGHT = 480, MIDDLE = WIDTH / 2, WINDOWS = 8 };

static float squeeze = 1.0f;

void wide_set_squeeze(float value)
{
    squeeze = value;
}

static struct { float spread; const SDL_Rect *cells; int count; } page = { 1.0f, NULL, 0 };

void wide_set_page(float spread, const SDL_Rect *cells, int count)
{
    page.spread = spread;
    page.cells = cells;
    page.count = count;
}

static SDL_Rect windows[WINDOWS];
static int window_count;

void wide_set_windows(const SDL_Rect *all, int count)
{
    window_count = SDL_min(count, WINDOWS);
    SDL_memcpy(windows, all, (size_t)window_count * sizeof *windows);
}

/* The whole window of which the clip is what lies on the game's screen. */
static bool find_window(SDL_Rect *clip)
{
    for (int i = 0; i < window_count; i++) {
        const SDL_Rect *whole = &windows[i];
        const int left = SDL_max(whole->x, 0), right = SDL_min(whole->x + whole->w, WIDTH);

        if (SDL_abs(clip->y - whole->y) <= 1 && SDL_abs(clip->h - whole->h) <= 1 && SDL_abs(clip->x - left) <= 1
            && SDL_abs(clip->x + clip->w - right) <= 1) {
            clip->x = whole->x;
            clip->w = whole->w;
            return true;
        }
    }
    return false;
}

static float apart(float x)
{
    return MIDDLE + (x - MIDDLE) * page.spread;
}

/* How far the cell goes in which this lies. */
static float cell_moves(const Nv2aRawBatch *batch, int window_x, int window_y)
{
    float left, right, top, bottom;

    if (!vertices_span(batch, 0, 0, &left, &right) || !vertices_span(batch, 0, 1, &top, &bottom))
        return 0;
    for (int i = 0; i < page.count; i++) {
        const SDL_Rect *cell = &page.cells[i];
        const float x = (left + right) / 2 - (float)(window_x + cell->x), y = (top + bottom) / 2 - (float)(window_y + cell->y);

        if (x >= 0 && x < (float)cell->w && y >= 0 && y < (float)cell->h) {
            const float middle = (float)(window_x + cell->x) + (float)cell->w / 2;

            return apart(middle) - middle;
        }
    }
    return 0;
}

static float moved(float x)
{
    return MIDDLE + (x - MIDDLE) * squeeze;
}

WideChange wide_change(const Nv2aRawBatch *batch, const Surface *target, int flat, uint32_t picture, SDL_Rect *clip)
{
    enum { REAL_PICTURE = 128, VIEWPORT_OFFSET = 96 - 37 };
    const bool spread = page.spread != 1.0f && target->width == WIDTH && target->height == HEIGHT;
    const bool window = (spread && flat && find_window(clip)) || clip->x > 0 || clip->w < WIDTH;
    const int right = clip->x + clip->w;
    float low, high, middle;

    if (squeeze == 1.0f || target->width != WIDTH || target->height != HEIGHT)
        return (WideChange){ 1.0f, 0.0f };
    /* Drawn into the corner before the picture itself, and then copied from there, as the shopkeeper's hologram is. */
    if (window && !clip->x && !clip->y && clip->h < HEIGHT)
        return (WideChange){ 1.0f, 0.0f };
    /* The windows with models are as narrow as ever. The others belong to parts that are drawn wide already. */
    if (window && spread && (!flat || page.cells)) {
        const float left = apart((float)clip->x), end = apart((float)right), more = flat ? cell_moves(batch, clip->x, clip->y) : 0;

        clip->x = (int)SDL_floorf(moved(left));
        clip->w = (int)SDL_ceilf(moved(end)) - clip->x;
        middle = batch->constants[VIEWPORT_OFFSET][0];
        return flat ? (WideChange){ squeeze, more * squeeze / MIDDLE }
                    : (WideChange){ 1.0f, (moved(apart(middle)) - middle) / MIDDLE };
    }
    if (window) {
        clip->x = (int)SDL_floorf(moved((float)clip->x));
        clip->w = (int)SDL_ceilf(moved((float)right)) - clip->x;
    }
    if (!flat) {
        middle = batch->constants[VIEWPORT_OFFSET][0];
        return (WideChange){ 1.0f, window ? (moved(middle) - middle) / MIDDLE : 0.0f };
    }
    /* Fades, the glow and whatever else covers the whole screen goes on doing so. A plain colour is a small white
     * texture. The frames of a wide page can be as wide, but not as high. */
    if (picture < REAL_PICTURE && vertices_span(batch, 0, 0, &low, &high) && low < 1.0f && high >= WIDTH
        && (!spread || (vertices_span(batch, 0, 1, &low, &high) && low < 1.0f && high >= HEIGHT)))
        return (WideChange){ 1.0f, 0.0f };
    return (WideChange){ squeeze, 0.0f };
}
