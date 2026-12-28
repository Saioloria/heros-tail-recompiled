#include "prompt_art.h"

#include <math.h>
#include <string.h>

#include <SDL3/SDL_stdinc.h>

#include "key_art.h"
#include "prompt_shape.h"

/* How much of each pixel the loops of one part cover, 0 to 255. */
static void cover_part(const PromptShape *shape, PromptPart part, int side, float size, unsigned char *out)
{
    static stbtt_vertex lines[PROMPT_LINES];
    const float middle = (float)side / 2;
    stbtt__bitmap picture = { side, side, side, out };
    int count = 0;

    memset(out, 0, (size_t)side * (size_t)side);
    for (int i = 0; i < shape->loops; i++) {
        const int from = shape->start[i], loop = shape->start[i + 1] - from;

        if (shape->part[i] != part)
            continue;
        memcpy(&lines[count], &shape->lines[from], sizeof *lines * (size_t)loop);
        count += loop;
    }
    if (count)
        stbtt_Rasterize(&picture, 0.2f, lines, count, size, size, middle - (shape->low[0] + shape->high[0]) / 2 * size,
                        middle + (shape->low[1] + shape->high[1]) / 2 * size, 0, 0, 1, NULL);
}

/* Makes what is covered wider by `far` pixels on all sides. */
static void widen(const unsigned char *from, unsigned char *to, int side, float far)
{
    enum { ANGLES = 32 };

    memcpy(to, from, (size_t)side * (size_t)side);
    for (int i = 0; i < ANGLES; i++) {
        const float angle = (float)i * 2 * SDL_PI_F / ANGLES;
        const int dx = (int)lroundf(far * cosf(angle)), dy = (int)lroundf(far * sinf(angle));

        for (int y = SDL_max(0, dy); y < SDL_min(side, side + dy); y++)
            for (int x = SDL_max(0, dx); x < SDL_min(side, side + dx); x++)
                to[y * side + x] = SDL_max(to[y * side + x], from[(y - dy) * side + x - dx]);
    }
}

static void lay(uint32_t *pixels, const unsigned char *cover, int count, uint32_t color)
{
    for (int i = 0; i < count; i++) {
        const uint32_t part = cover[i], below = (pixels[i] >> 24) * (255 - part) / 255, solid = part + below;
        uint32_t out = solid << 24;

        if (!part)
            continue;
        for (int shift = 0; shift < 24; shift += 8)
            out |= (((color >> shift & 0xFF) * part + (pixels[i] >> shift & 0xFF) * below + solid / 2) / solid) << shift;
        pixels[i] = out;
    }
}

bool prompt_art_make(uint32_t *pixels, int times, const ButtonWanted *wanted, int *width, int *height)
{
    /* Around it goes a dark edge, which sets it off from a bright background, and beside that some room to the text. */
    enum { WIDEST = 27, HIGHEST = 18, EDGE = 1, ROOM = 1 };
    static PromptShape shape;
    const int side = KEY_ART_UNITS * times, count = side * side;
    unsigned char *part = prompt_shape(wanted, &shape) ? SDL_calloc(3, (size_t)count) : NULL;
    unsigned char *all = part + count, *edge = all + count;
    float w, h, size;

    if (!part)
        return false;
    w = shape.high[0] - shape.low[0];
    h = shape.high[1] - shape.low[1];
    size = SDL_min(WIDEST / w, HIGHEST / h);
    memset(pixels, 0, sizeof *pixels * (size_t)count);
    for (PromptPart each = PROMPT_BODY; each <= PROMPT_MARK; each++) {
        cover_part(&shape, each, side, size * (float)times, part);
        for (int i = 0; i < count; i++)
            all[i] = SDL_max(all[i], part[i]);
    }
    widen(all, edge, side, (float)(EDGE * times));
    lay(pixels, edge, count, PROMPT_DARK);
    for (PromptPart each = PROMPT_BODY; each <= PROMPT_INK; each++) {
        cover_part(&shape, each, side, size * (float)times, part);
        lay(pixels, part, count, each == PROMPT_BODY ? shape.color : each == PROMPT_MARK ? PROMPT_RED : PROMPT_DARK);
    }
    SDL_free(part);
    *width = SDL_min((int)ceilf(w * size) + 2 * (EDGE + ROOM), KEY_ART_UNITS);
    *height = SDL_min((int)ceilf(h * size) + 2 * EDGE, KEY_ART_UNITS);
    return true;
}
