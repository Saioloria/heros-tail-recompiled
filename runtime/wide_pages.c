#include "wide_pages.h"

#include <math.h>
#include <stdbool.h>

#include "engine.h"
#include "gpu/wide.h"
#include "recomp_types.h"
#include "settings.h"
#include "widescreen.h"

/* docs/game-notes/menus.md#boxes */
enum { NUMBER = 0x16C, PAGE_ABILITIES = 0x61000043, PARTS = 0x178, COUNT = 0x17C, ABOVE = 0xC0, X = 0xCC, WIDTH = 0xD8, TEXT = 0x28C, ROOM = 1280, MIDDLE = ROOM / 2, MOST = 96, MODELS = 128 };
/* Its models hang in a list, and a model's matrix is made anew when it is not known. */
enum {
    ABOUT = 0x300, KIND = 0x1C, EGGS = 0x61000016, ABILITIES = 0x61000054,
    ROOT = 0x164, FIRST_MODEL = 0x13C, LINK = 4, NEXT = 4, MODEL_X = 0xC8, MODEL_KNOWN = 0x7E
};
/* A picture's number begins with 6. These three can have any width: frames, and the bar behind a row of eggs. */
enum { PICTURES = 0x06, FRAME = 0x06000010, SHOP_FRAME = 0x0600005B, BAR = 0x060000BE, EASY = 0x2800085F, HARD = 0x28000860, LIST_END = 1036 };

/* The abilities, from the corner of their window: two rows of five and one of four in the middle. */
#define CELLS(row, x) { x, 18 + 100 * row, 88, 100 }, { x + 88, 18 + 100 * row, 88, 100 }, { x + 176, 18 + 100 * row, 88, 100 }, \
                      { x + 264, 18 + 100 * row, 88, 100 }
static const SDL_Rect cells[] = { CELLS(0, 9), { 361, 18, 88, 100 }, CELLS(1, 9), { 361, 118, 88, 100 }, CELLS(2, 49) };

/* The map of the page, and how far its middle may go. When it is drawn it takes over the box of the part it lies in. */
enum { PART_MAP = 0x330, ZOOM = 0x2D8, MAP_X = 0x2DC, MAP_Z = 0x2E4 };
static struct { uint32_t object; float lowest, highest; } map;

static struct { uint32_t part, x, width; } laid[MOST];
/* With the table of its class, by which it can be seen whether it is still there. */
static uint32_t page, page_table, count;
static int frames_left;

/* What stands in rows on a page, such as eggs, are models with places of their own. */
static struct { uint32_t model, x; } moved[MODELS];
static uint32_t models;

enum { WINDOWS = 8 };
static SDL_Rect windows[WINDOWS];
static int window_count;
static bool wide;

void wide_pages_is(uint32_t object)
{
    page = object;
    page_table = MEM32(object);
    map.object = 0;
    /* One of the painters is at work before the page has its next frame. */
    frames_left = 2;
    if (MEM32(page + NUMBER) == PAGE_ABILITIES)
        wide_set_page(wide_pages_spread(), cells, SDL_arraysize(cells));
    else
        wide_set_page(wide_pages_spread(), NULL, 0);
}

void wide_pages_were_drawn(void)
{
    if (frames_left && !--frames_left) {
        page = 0;
        wide_set_page(1, NULL, 0);
        wide_set_windows(windows, 0);
    }
}

float wide_pages_spread(void)
{
    /* From the middle: how far a page goes on the disc, and as much room beside it as there is above. A tube needed more. */
    enum { HALF_PAGE = 240, HALF_SCREEN = 320, MARGIN = 36, WIDEST = 427 };
    const float half = fminf((float)(HALF_SCREEN + widescreen_beside()), WIDEST);

    return setting(SETTING_WIDE_MENUS) && widescreen_beside() ? fmaxf((half - MARGIN) / HALF_PAGE, 1) : 1;
}

float wide_pages_at(float x)
{
    return 320 + (x - 320) * wide_pages_spread();
}

MenuBox wide_pages_box(MenuBox box)
{
    const int left = (int)wide_pages_at((float)box.x), right = (int)wide_pages_at((float)(box.x + box.w));

    return (MenuBox){ left, box.y, right - left, box.h };
}

static float apart(float x)
{
    return MIDDLE + (x - MIDDLE) * wide_pages_spread();
}

static bool has_a_shape(uint32_t part)
{
    const uint32_t text = MEM32(part + TEXT);

    return text >> 24 == PICTURES && text != FRAME && text != SHOP_FRAME && text != BAR;
}

static void lay(uint32_t part)
{
    const float x = MEMF(part + X), width = MEMF(part + WIDTH);
    const uint32_t above = MEM32(part + ABOVE), text = MEM32(part + TEXT);

    if (text == EASY || text == HARD) {
        /* Their columns are counted from the right end of the list below. */
        MEMF(part + X) = x + apart(LIST_END) - LIST_END;
    } else if (!above && has_a_shape(part)) {
        MEMF(part + X) = apart(x + width / 2) - width / 2;
    } else if (!above) {
        MEMF(part + X) = apart(x);
        MEMF(part + WIDTH) = width * wide_pages_spread();
    } else if (has_a_shape(part) && !has_a_shape(above - ABOVE)) {
        /* It is measured in the width of the one it belongs to, and stays at that one's nearer side. */
        MEMF(part + WIDTH) = width / wide_pages_spread();
        if (x + width / 2 < MIDDLE)
            MEMF(part + X) = x + width - MEMF(part + WIDTH);
    }
}

static void move_models(uint32_t part)
{
    const uint32_t about = MEM32(part + ABOUT), kind = about ? MEM32(about + KIND) : 0, root = MEM32(part + ROOT);

    if ((kind != EGGS && kind != ABILITIES) || !root)
        return;
    for (uint32_t link = MEM32(root + FIRST_MODEL); link && models < MODELS; link = MEM32(link + NEXT)) {
        const uint32_t model = link - LINK;

        moved[models].model = model;
        moved[models++].x = MEM32(model + MODEL_X);
        MEMF(model + MODEL_X) *= wide_pages_spread();
        MEM8(model + MODEL_KNOWN) = 0;
    }
}

/* The map and the list of tasks have no text or picture of their own, and nothing is drawn beside them. */
static void note_window(uint32_t part)
{
    enum { NOTHING = 0xFFFFFFFF, Y = 0xD0, HEIGHT = 0xDC };

    if (MEM32(part + TEXT) != NOTHING || MEM32(part + ABOVE) || window_count == WINDOWS)
        return;
    windows[window_count++] = (SDL_Rect){ (int)floorf(MEMF(part + X) / 2 + 0.5f), (int)floorf(MEMF(part + Y) / 2 + 0.5f),
                                          (int)floorf(MEMF(part + WIDTH) / 2 + 0.5f), (int)floorf(MEMF(part + HEIGHT) / 2 + 0.5f) };
    wide_set_windows(windows, window_count);
}

void wide_pages_lay(void)
{
    const uint32_t parts = page && MEM32(page) == page_table ? MEM32(page + PARTS) : 0;

    if (wide || !parts || wide_pages_spread() == 1)
        return;
    wide = true;
    count = 0;
    for (uint32_t i = 0; i < MEM32(page + COUNT) && count < MOST; i++) {
        const uint32_t part = MEM32(parts + 4 * i);

        laid[count].part = part;
        laid[count].x = MEM32(part + X);
        laid[count++].width = MEM32(part + WIDTH);
    }
    models = 0;
    window_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        lay(laid[i].part);
        move_models(laid[i].part);
        note_window(laid[i].part);
        if (map.object && MEM32(laid[i].part + PART_MAP) == map.object)
            MEMF(map.object + MAP_X) = fmaxf(fminf(MEMF(map.object + MAP_X), map.highest), map.lowest);
    }
}

void wide_pages_take_back(void)
{
    if (!wide)
        return;
    wide = false;
    for (uint32_t i = 0; i < count; i++) {
        MEM32(laid[i].part + X) = laid[i].x;
        MEM32(laid[i].part + WIDTH) = laid[i].width;
    }
    for (uint32_t i = 0; i < models; i++) {
        MEM32(moved[i].model + MODEL_X) = moved[i].x;
        MEM8(moved[i].model + MODEL_KNOWN) = 0;
    }
}

/* Where the picture of the map ends. The function stops the map there when the map itself has no width. */
static float ends_at(uint32_t object, uint32_t function, float far)
{
    const uint32_t x = MEM32(object + MAP_X), z = MEM32(object + MAP_Z), width = MEM32(object + WIDTH);
    float end;

    MEMF(object + MAP_X) = far;
    MEMF(object + WIDTH) = 0;
    engine_call(function, object, 0, NULL);
    end = MEMF(object + MAP_X);
    MEM32(object + MAP_X) = x;
    MEM32(object + MAP_Z) = z;
    MEM32(object + WIDTH) = width;
    return end;
}

void wide_pages_measure_map(uint32_t object, uint32_t function)
{
    const float far = 1e6f, zoom = MEMF(object + ZOOM), width = MEMF(object + WIDTH) / 2 + 2;
    float left, right;

    map.object = 0;
    if (wide_pages_spread() == 1 || !(zoom > 0))
        return;
    left = ends_at(object, function, -far);
    right = ends_at(object, function, far);
    if (!(right > left) || right - left > far)
        return;
    if (zoom < width / (right - left))
        MEMF(object + ZOOM) = width / (right - left);
    map.object = object;
    map.lowest = left + width / 2 / MEMF(object + ZOOM);
    map.highest = right - width / 2 / MEMF(object + ZOOM);
}
