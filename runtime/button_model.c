#include "button_model.h"

#include <math.h>
#include <stdio.h>

#include <SDL3/SDL_stdinc.h>
#include <xbox/xboxrecomp.h>

#include "button_shape.h"
#include "controls.h"
#include "recomp_types.h"
#include "settings.h"

/* docs/game-notes/archives.md#floating-buttons */
enum {
    FILE_MODEL_COUNT = 0x64, FILE_MODELS = 0x68, ROW = 20, ROW_AT = 0x0C,
    TRIANGLE = 0x020002C3, Y_COIN = 0x020002C4, B_COIN = 0x020002C5,

    LOW = 0x10, HIGH = 0x20, BALL = 0x30, TEXTURES = 0x54, STRIPS = 0x58, CORNERS = 0x5C, COLORS = 0x60, FLAGS = 0x64, INDICES = 0x6C,
    CORNER_COUNT = 0x78, TRIANGLE_COUNT = 0x7C, INDEX_COUNT = 0x80, HEAD = 0xB8,
    STRIP_TRIANGLES = 0x00, STRIP_CORNERS = 0x0A, STRIP_SIZE = 0x14, CORNER = 24, NO_AREA = 0x8200,

    ROOM = 0x20000
};

/* Where the graphics chip can read it, once and for good. */
static uint32_t room;

static uint32_t row_of(uint32_t file, uint32_t model)
{
    const uint32_t rows = file + FILE_MODELS + MEM32(file + FILE_MODELS);

    for (uint32_t i = 0; i < MEM16(file + FILE_MODEL_COUNT); i++)
        if (MEM32(rows + ROW * i) == model)
            return rows + ROW * i;
    return 0;
}

static uint32_t follow(uint32_t at)
{
    return at + MEM32(at);
}

static void point_to(uint32_t at, uint32_t target)
{
    MEM32(at) = target - at;
}

static uint32_t packed(const float normal[3])
{
    return ((uint32_t)(int)lroundf(-normal[0] * 1023) & 0x7FF) | ((uint32_t)(int)lroundf(normal[1] * 1023) & 0x7FF) << 11
           | ((uint32_t)(int)lroundf(normal[2] * 511) & 0x3FF) << 22;
}

static void copy(uint32_t from, uint32_t size)
{
    for (uint32_t i = 0; i < size; i += 4)
        MEM32(room + i) = MEM32(from + i);
}

/* Ours has the head, the picture and the look of the disc's coin. The game's x points to the left. */
static bool write_model(const Model *model, uint32_t coin)
{
    const uint32_t strips = room + HEAD, indices = strips + STRIP_SIZE;
    const uint32_t count = (uint32_t)model->corner_count, index_count = (uint32_t)model->strip_count + 1;
    const uint32_t corners = (indices + 2 * index_count + 31) & ~31u, colors = corners + ((CORNER * count + 15) & ~15u);
    const uint32_t flags = colors + 4 * count, textures = (flags + 2 * index_count + 3) & ~3u;
    float low[3] = { 1e9f, 1e9f, 1e9f }, high[3] = { -1e9f, -1e9f, -1e9f }, reach = 0;

    if (model->full || textures + 8 > room + ROOM)
        return false;
    copy(coin, HEAD + STRIP_SIZE);
    for (uint32_t i = 0; i < count; i++) {
        const ModelCorner *from = &model->corners[i];
        const uint32_t at = corners + CORNER * i;
        const float place[3] = { -from->place[0], from->place[1], from->place[2] };

        for (int k = 0; k < 3; k++) {
            MEMF(at + 4 * (uint32_t)k) = place[k];
            low[k] = SDL_min(low[k], place[k]);
            high[k] = SDL_max(high[k], place[k]);
        }
        MEM32(at + 12) = packed(from->normal);
        /* As on the coin, whose picture lies flat on it. */
        MEMF(at + 16) = 0.5f + (0.452f - place[1]) * 1.0757f;
        MEMF(at + 20) = 0.5f - place[0] * 1.0757f;
        MEM32(colors + 4 * i) = from->color;
    }
    /* The first one twice turns all triangles over, for the mirrored x. */
    for (uint32_t i = 0; i < index_count; i++)
        MEM16(indices + 2 * i) = model->strip[i ? i - 1 : 0];
    for (uint32_t i = 0; i < index_count; i++) {
        const uint32_t at = indices + 2 * i;
        const bool flat = i + 2 < index_count && (MEM16(at) == MEM16(at + 2) || MEM16(at + 2) == MEM16(at + 4) || MEM16(at) == MEM16(at + 4));

        MEM16(flags + 2 * i) = flat ? NO_AREA : 0;
    }
    MEM32(textures) = MEM32(follow(coin + TEXTURES));
    MEM32(textures + 4) = 0;
    for (int k = 0; k < 3; k++) {
        const float half = (high[k] - low[k]) / 2;

        MEMF(room + LOW + 4 * (uint32_t)k) = low[k];
        MEMF(room + HIGH + 4 * (uint32_t)k) = high[k];
        MEMF(room + BALL + 4 * (uint32_t)k) = low[k] + half;
        reach += half * half;
    }
    MEMF(room + BALL + 12) = sqrtf(reach);
    MEM32(room + CORNER_COUNT) = count;
    MEM32(room + TRIANGLE_COUNT) = (uint32_t)model->triangles;
    MEM32(room + INDEX_COUNT) = index_count;
    MEM32(strips + STRIP_TRIANGLES) = index_count - 2;
    MEM16(strips + STRIP_CORNERS) = (uint16_t)count;
    point_to(room + TEXTURES, textures);
    point_to(room + STRIPS, strips);
    point_to(room + CORNERS, corners);
    point_to(room + COLORS, colors);
    point_to(room + FLAGS, flags);
    point_to(room + INDICES, indices);
    return true;
}

void button_model_choose(uint32_t file, ButtonKind kind)
{
    static uint32_t shown_file, coin, row;
    static ButtonWanted shown;
    static int shown_names;
    static Shape shape;
    static Model model;
    const ButtonWanted wanted = { kind, kind == BUTTONS_KEYS ? controls_key_for('Y') : gamepads_code(PAD_USE, kind),
                                  setting_language() == LANGUAGE_GERMAN, controls_key_name,
                                  setting(SETTING_BUTTON_STYLE) };
    const int names = controls_key_names();
    uint32_t from = 0;
    DiscButton disc;

    if (!file || (file == shown_file && MEM32(row + ROW_AT) == room && wanted.kind == shown.kind && wanted.code == shown.code && wanted.german == shown.german
                  && wanted.classic == shown.classic && names == shown_names))
        return;
    row = row_of(file, Y_COIN);
    if (!row || !MEM32(row + ROW_AT))
        return;
    if (MEM32(row + ROW_AT) != room)
        coin = MEM32(row + ROW_AT);
    shown_file = file;
    shown = wanted;
    shown_names = names;
    disc = button_shape(&wanted, &shape);
    if (disc == DISC_NOTHING) {
        shape_build(&shape, &model);
    } else {
        const uint32_t other = disc == DISC_Y ? row : row_of(file, disc == DISC_TRIANGLE ? TRIANGLE : B_COIN);

        from = disc == DISC_Y ? coin : other ? MEM32(other + ROW_AT) : 0;
    }
    if (!room && !(room = xbox_ContiguousAlloc(ROOM, 4096))) {
        fprintf(stderr, "[BUTTONS] no memory for a floating button\n");
        return;
    }
    /* Behind the last thing in it, its list of pictures, a model ends. */
    if (from)
        copy(from, follow(from + TEXTURES) + 8 - from);
    MEM32(row + ROW_AT) = from || write_model(&model, coin) ? room : coin;
}
