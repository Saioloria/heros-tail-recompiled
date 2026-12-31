#include "screen_text.h"

#include <string.h>

#include <SDL3/SDL_stdinc.h>
#include <xbox/xboxrecomp.h>

#include "engine.h"
#include "gpu/gpu.h"
#include "recomp_types.h"

enum { PAINTER_BOX = 0x3DC, PAINTER_MEASURE = 0x120, FONTS = 0x01000028, FONT = 0x07000001, LEFT = 0, CENTRED = 4 };

static uint32_t line, box;          /* in the game's memory */

static uint32_t bits(float number)
{
    return (union { float f; uint32_t u; }){ number }.u;
}

bool screen_text_ready(const SkipAddresses *game, uint32_t painter)
{
    /* Others come here in the same frame, among them the one for the hologram above a shop pad. */
    if (!MEM32(game->fonts) || MEM32(painter) != game->painter)
        return false;
    if (!line) {
        line = xbox_HeapAlloc(SCREEN_TEXT_MOST * 2 + 16, 16);
        box = line + SCREEN_TEXT_MOST * 2;
    }
    return line != 0;
}

static void write_line(const SkipAddresses *game, uint32_t painter, const char *what, int x, int y, float size, uint32_t color, bool edge,
                       uint32_t place, uint32_t strength)
{
    /* The last one is the line, the others are its dark edge. */
    static const int offsets[][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 }, { 1, 1 }, { 0, 0 } };
    const size_t last = SDL_arraysize(offsets) - 1;
    uint32_t length = 0;

    for (uint32_t character; length < SCREEN_TEXT_MOST - 1 && (character = SDL_StepUTF8(&what, NULL)); length++)
        MEM16(line + 2 * length) = (uint16_t)character;
    MEM16(line + 2 * length) = 0;
    for (size_t i = edge ? 0 : last; i <= last; i++) {
        engine_call(game->style, painter, 5, (const uint32_t[5]){ FONTS, FONT, strength << 24 | (i < last ? 0 : color), bits(size), place });
        MEM32(painter + PAINTER_BOX) = (uint32_t)(x + offsets[i][0]);
        MEM32(painter + PAINTER_BOX + 4) = (uint32_t)(y + offsets[i][1]);
        MEM32(painter + PAINTER_BOX + 8) = 640;
        MEM32(painter + PAINTER_BOX + 12) = 40;
        engine_call(game->write, painter, 1, &line);
    }
}

void screen_text(const SkipAddresses *game, uint32_t painter, const char *what, int x, int y, float size, uint32_t color, bool edge)
{
    if (screen_text_ready(game, painter))
        write_line(game, painter, what, x, y, size, color, edge, LEFT, 0x80);
}

int screen_text_width(uint32_t painter, float size)
{
    engine_call_own(PAINTER_MEASURE, painter, 3, (const uint32_t[3]){ box, line, bits(size) });
    return (int)MEM32(box);
}

void screen_text_middle(const SkipAddresses *game, uint32_t painter, const char *what, int y, float size, int strength)
{
    if (screen_text_ready(game, painter))
        write_line(game, painter, what, 0, y, size, SCREEN_WHITE, true, CENTRED, (uint32_t)strength);
}

void screen_text_sentence(const SkipAddresses *game, uint32_t painter, const char *what, int bottom, int strength)
{
    enum { MOST = SCREEN_TEXT_MOST - 2, LINES = 3 };
    /* Small letters cannot be read where a texel is a pixel. */
    const bool sharp = gpu_picture_scale() > 1;
    const int step = sharp ? 15 : 19;
    char lines[LINES][4 * MOST] = { "" };
    int count = 0, letters = 0;

    while (*what && count < LINES) {
        const size_t word = strcspn(what, " ");
        const int more = (int)SDL_utf8strnlen(what, word);

        if (letters && letters + 1 + more > MOST) {
            count++;
            letters = 0;
            continue;
        }
        if (letters)
            SDL_strlcat(lines[count], " ", sizeof *lines);
        SDL_strlcat(lines[count], what, SDL_min(sizeof *lines, strlen(lines[count]) + word + 1));
        letters += more + (letters > 0);
        what += word + (what[word] == ' ');
    }
    count += letters > 0;
    for (int i = 0; i < count; i++)
        screen_text_middle(game, painter, lines[i], bottom - (count - i) * step, sharp ? 0.75f : 1.0f, strength);
}

void screen_fill(const SkipAddresses *game, uint32_t painter, int x, int y, int w, int h, uint32_t color)
{
    const int area[4] = { x, y, w, h };

    if (!screen_text_ready(game, painter))
        return;
    for (uint32_t i = 0; i < 4; i++)
        MEM32(box + 4 * i) = (uint32_t)area[i];
    engine_call(game->fill, painter, 2, (const uint32_t[2]){ box, color });
}
