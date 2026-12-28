#include "font_places.h"

#include <stdbool.h>

#include <SDL3/SDL_stdinc.h>

#include "gpu/gpu.h"
#include "recomp_types.h"

/* docs/game-notes/archives.md#fonts */
enum { ARCHIVE_DATA = 0x24, FONTS = 0xB4, FONT_SIZE = 16, FONT_AT = 0xC, PAGES = 256, CHARACTERS = 256, KEPT = 256 };

static const struct { uint32_t number; float width, height; } fonts_there_are[] = {
    { 0x07000001, 256, 128 }, { 0x07000002, 256, 64 }
};

/* What the game had, and the floats that were put there instead. */
static struct { uint32_t at, was[4], is[4]; } kept[KEPT];
static int count;

/* 0 for nothing, else how far from here. */
static uint32_t follow(uint32_t at)
{
    return MEM32(at) ? at + MEM32(at) : 0;
}

static uint32_t find_font(uint32_t data, uint32_t number)
{
    const uint32_t table = data + FONTS, rows = table + 4 + MEM32(table + 4);

    for (uint32_t i = 0; i < MEM16(table); i++)
        if (MEM32(rows + FONT_SIZE * i) == number)
            return MEM32(rows + FONT_SIZE * i + FONT_AT);
    return 0;
}

/* The disc's numbers are texels divided by the size less one. A little behind the texel's edge they are safe from rounding. */
static void fit(uint32_t character, float width, float height)
{
    const float behind = 1.0f / 16;
    float places[4];

    if (count == KEPT)
        return;
    for (uint32_t i = 0; i < 4; i++) {
        const float size = i % 2 ? height : width, place = MEMF(character + 4 * i) * (size - 1), texel = SDL_roundf(place);

        if (SDL_fabsf(place - texel) > 0.001f)
            return;
        places[i] = (texel + behind) / size;
    }
    kept[count].at = character;
    for (uint32_t i = 0; i < 4; i++) {
        kept[count].was[i] = MEM32(character + 4 * i);
        MEMF(character + 4 * i) = places[i];
        kept[count].is[i] = MEM32(character + 4 * i);
    }
    count++;
}

static void fit_font(uint32_t font, float width, float height)
{
    for (uint32_t page = 0; font && page < PAGES; page++) {
        const uint32_t characters = follow(font + 4 + 4 * page);

        for (uint32_t i = 0; characters && i < CHARACTERS; i++) {
            const uint32_t character = follow(characters + 4 * i);

            if (character)
                fit(character, width, height);
        }
    }
}

static void put_back(void)
{
    while (count > 0) {
        count--;
        for (uint32_t i = 0; i < 4; i++)
            if (MEM32(kept[count].at + 4 * i) == kept[count].is[i])
                MEM32(kept[count].at + 4 * i) = kept[count].was[i];
    }
}

void font_places_fit(uint32_t fonts)
{
    static uint32_t fitted;
    const uint32_t archive = MEM32(fonts), data = archive ? MEM32(archive + ARCHIVE_DATA) : 0;
    const bool larger = gpu_picture_scale() > 1;

    /* The archive was loaded anew. */
    if (count && (data != fitted || MEM32(kept[0].at) != kept[0].is[0]))
        count = 0;
    if (!data || larger == (count > 0))
        return;
    if (!larger) {
        put_back();
        return;
    }
    fitted = data;
    for (size_t i = 0; i < SDL_arraysize(fonts_there_are); i++)
        fit_font(find_font(data, fonts_there_are[i].number), fonts_there_are[i].width, fonts_there_are[i].height);
}
