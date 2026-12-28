#include "atlas.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "controls.h"
#include "engine.h"
#include "frame_rate.h"
#include "recomp_types.h"
#include "shop.h"
#include "wide_pages.h"

/* docs/game-notes/menus.md */
enum {
    PAGE_NUMBER = 0x16C, PAGE_PARTS = 0x178, PAGE_COUNT = 0x17C, PAGE_MODE = 0x1A4,
    PART_FLAGS = 0x3C, PART_HIDDEN = 0x40, PART_TEXT = 0x28C, PART_STATE = 0x2D8, PART_STANDS = 4, PART_ABOUT = 0x300,
    PART_ROW = 0x330, PART_ABILITY = 0x33C,
    ABOUT_NUMBER = 0x14, ABOUT_KIND = 0x1C, KIND_ABILITIES = 0x61000054,
    WORDS_BELOW = 0x61000013, MAP = 0x61000051, ARROW = 0x06000057, SELECT_AND_EXIT = 0x280005BE,
    ROWS = 8, ABILITIES = 14, ABILITIES_WIDE = 5, ABILITY_SIZE = 24,

    SOUND_ROW = 0x1AF00010, SOUND_PLACE = 0x1AF00015, SOUND_ABILITY = 0x1AF0001A,

    MAP_FLAGS = 0xB4, MAP_FOLLOWS_POINTS = 4, MAP_ZOOM = 0x2D8, MAP_X = 0x2DC, MAP_Z = 0x2E4, MAP_PLACE = 0x2FC,
    PLACE_X = 0x4, PLACE_Z = 0xC, PLACE_KIND = 1, PLACE_REACH = 14,

    GAMES = 4, GAME_ROW = 0x332, GAME_HARD = 0x333, GAME_HEIGHT = 40, GAME_ABOVE = 9, GAME_WIDTH = 110,

    MODEL_ANGLE = 0x330, MODEL_DISTANCE = 0x334, MODEL_FARTHEST = 0x338,

    LEFT = 0x4, RIGHT = 0x8, MIDDLE = 320
};

/* What the game's own texts say about themselves. */
static const struct { uint32_t text; MenuAct act; } labels[] = {
    { 0x2800085B, MENU_BACK }, { 0x280001EE, MENU_BACK }, { 0x2800021F, MENU_BACK },
    { 0x2800085E, MENU_CONFIRM }, { 0x280001B5, MENU_CONFIRM }, { 0x280004CE, MENU_CONFIRM },
    { 0x2800085D, MENU_STATUS }, { 0x2800085C, MENU_TASKS },
    { 0x280005AA, MENU_PAGE_BEFORE }, { 0x280005AD, MENU_PAGE_BEFORE },
    { 0x280005AB, MENU_PAGE_NEXT }, { 0x280005AC, MENU_PAGE_NEXT },
    /* The shop: buy, leave, and the question whether one is sure. */
    { 0x28000033, MENU_CONFIRM }, { 0x28000039, MENU_BACK }, { 0x28000208, MENU_CONFIRM }, { 0x28000209, MENU_BACK }
};

/* The map that goes to the place chosen on it, from its own frame to the next one of the page. */
static uint32_t followed;
/* Where the part with the map is. The map itself only knows its place in there. */
static MenuBox map_box;

static bool listing(void)
{
    static int wanted = -1;

    if (wanted < 0)
        wanted = getenv("HT_MENUS") != NULL;
    return wanted;
}

static uint32_t number_of(uint32_t part)
{
    return MEM32(part + PART_ABOUT) ? MEM32(MEM32(part + PART_ABOUT) + ABOUT_NUMBER) : 0;
}

/* HT_MENUS=1 writes down every page with its parts. */
static void list(const MenuAddresses *game, uint32_t page, uint32_t parts, uint32_t count)
{
    static uint32_t last_sum;
    uint32_t sum = page + MEM32(page + PAGE_NUMBER);

    for (uint32_t i = 0; i < count; i++) {
        const uint32_t part = MEM32(parts + 4 * i);

        sum = sum * 31 + MEM32(part + PART_FLAGS) * 7 + MEM32(part + PART_TEXT) + MEM32(part + PART_STATE) * 131;
    }
    if (sum == last_sum)
        return;
    last_sum = sum;
    fprintf(stderr, "[PAGE] %08X, mode %u\n", MEM32(page + PAGE_NUMBER), MEM32(page + PAGE_MODE));
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t part = MEM32(parts + 4 * i);
        const MenuBox box = menu_pointer_box(game, part);
        char name[64];

        engine_name(part, name, sizeof name);
        fprintf(stderr, "[PAGE]   %s %08X, text %08X, flags %X, state %u, at %d %d, %d x %d\n", name, number_of(part),
                MEM32(part + PART_TEXT), MEM32(part + PART_FLAGS), MEM32(part + PART_STATE), box.x, box.y, box.w, box.h);
    }
}

/* The status has a row for each set of eggs. The game draws a frame round the chosen one and says below what it is. */
static void choose_row(const MenuAddresses *game, uint32_t part)
{
    for (uint32_t i = 0; i < ROWS; i++) {
        const uint32_t sound = SOUND_ROW;

        if (!menu_pointer_comes(wide_pages_box((MenuBox){ 184, 92 + 37 * (int32_t)i, 377, 37 })) || i == MEM32(part + PART_ROW))
            continue;
        MEM32(part + PART_ROW) = i;
        engine_call(game->sound, 0, 1, &sound);
    }
}

/* Two rows of five and one of four, which stands in the middle. */
static void choose_ability(const MenuAddresses *game, uint32_t part, uint32_t words)
{
    for (uint32_t i = 0; i < ABILITIES; i++) {
        const int32_t row = (int32_t)(i / ABILITIES_WIDE), column = (int32_t)(i % ABILITIES_WIDE);
        const uint32_t sound = SOUND_ABILITY;

        if (!menu_pointer_comes(wide_pages_box((MenuBox){ 102 + 88 * column + (row == 2 ? 40 : 0), 89 + 100 * row, 88, 100 }))
            || i == MEM32(part + PART_ABILITY))
            continue;
        MEM32(part + PART_ABILITY) = i;
        if (words)
            MEM32(words + PART_TEXT) = MEM32(game->abilities + ABILITY_SIZE * i);
        engine_call(game->sound, 0, 1, &sound);
    }
}

/* How far the hand that holds this place went since the frame before. */
static bool drags(MenuBox box, float *right, float *down)
{
    static bool holds;
    static float held_x, held_y;
    float x, y;

    if (menu_pointer_clicks(box)) {
        holds = true;
        menu_pointer_at(&held_x, &held_y);
    }
    if (!menu_pointer_at(&x, &y))
        holds = false;
    if (!holds)
        return false;
    *right = x - held_x;
    *down = y - held_y;
    held_x = x;
    held_y = y;
    return true;
}

/* A click chooses a pad on the map, one on the pad that is chosen goes there. */
static void choose_place(const MenuAddresses *game, uint32_t map, MenuBox box)
{
    enum { MOST = 64 };
    const float zoom = MEMF(map + MAP_ZOOM);

    for (uint32_t i = 0; i < MOST; i++) {
        const uint32_t question[] = { i, PLACE_KIND, MEM32(game->places.level), MEM32(game->places.level + 4), game->places.counts, 0 };
        const uint32_t place = engine_call(game->places.find, game->places.list, 6, question), sound = SOUND_PLACE;
        float x, y, left, top;

        if (!place)
            return;
        x = (float)(box.x + box.w / 2) + (MEMF(place + PLACE_X) - MEMF(map + MAP_X)) * zoom;
        y = (float)(box.y + box.h / 2) - (MEMF(place + PLACE_Z) - MEMF(map + MAP_Z)) * zoom;
        /* One at the edge can be clicked as far as it is on the map. */
        left = fmaxf(x - PLACE_REACH, (float)box.x);
        top = fmaxf(y - PLACE_REACH, (float)box.y);
        if (!menu_pointer_clicks((MenuBox){ (int32_t)left, (int32_t)top,
                                            (int32_t)(fminf(x + PLACE_REACH, (float)(box.x + box.w)) - left),
                                            (int32_t)(fminf(y + PLACE_REACH, (float)(box.y + box.h)) - top) }))
            continue;
        if (i == MEM32(map + MAP_PLACE)) {
            controls_menu_act(MENU_CONFIRM);
            return;
        }
        MEM32(map + MAP_PLACE) = i - 1;
        engine_call(game->places.next, map, 0, NULL);
        engine_call(game->sound, 0, 1, &sound);
        return;
    }
}

/* Four minigames, each easy and hard. Its name is as good as the one of the two that is chosen. */
static void choose_game(const MenuAddresses *game, uint32_t part)
{
    const MenuBox box = menu_pointer_box(game, part);
    const int32_t names = box.w - 2 * GAME_WIDTH;

    for (int32_t i = 0; i < 3 * GAMES; i++) {
        const uint8_t row = (uint8_t)(i / 3), hard = i % 3 ? (uint8_t)(i % 3 - 1) : MEM8(part + GAME_HARD);
        const MenuBox cell = { box.x + (i % 3 ? names + (i % 3 - 1) * GAME_WIDTH : 0), box.y - GAME_ABOVE + row * GAME_HEIGHT,
                               i % 3 ? GAME_WIDTH : names, GAME_HEIGHT };
        const uint32_t sound = SOUND_ROW;

        if (!menu_pointer_comes(cell))
            continue;
        if (row != MEM8(part + GAME_ROW) || hard != MEM8(part + GAME_HARD)) {
            MEM8(part + GAME_ROW) = row;
            MEM8(part + GAME_HARD) = hard;
            engine_call(game->sound, 0, 1, &sound);
        }
        if (menu_pointer_clicks(cell))
            controls_menu_act(MENU_CONFIRM);
        return;
    }
}

/* The game has the right stick for this and nothing else. */
static void turn_model(const MenuAddresses *game, uint32_t part)
{
    const float whole = 6.2831853f, for_a_pixel = 0.01f, for_a_notch = 0.1f, for_a_frame = 1.0f / 6;
    const float farthest = MEMF(part + MODEL_FARTHEST), distance = MEMF(part + MODEL_DISTANCE);
    float right, down, forward;

    if (drags(menu_pointer_box(game, part), &right, &down))
        MEMF(part + MODEL_ANGLE) = fmodf(MEMF(part + MODEL_ANGLE) + right * for_a_pixel + whole, whole);
    controls_direction(&right, &forward);
    forward = distance * for_a_notch * controls_wheel() + for_a_frame * frame_share.length * (controls_wheel() == 0 ? forward : 0);
    if (forward != 0 && farthest > 2)
        MEMF(part + MODEL_DISTANCE) = fminf(fmaxf(distance - forward, 2), farthest);
    if (listing() && (forward != 0 || menu_pointer_at(&right, &down)))
        fprintf(stderr, "[MODEL] angle %.3f, distance %.3f of %.3f\n", MEMF(part + MODEL_ANGLE), MEMF(part + MODEL_DISTANCE), farthest);
}

/* The pages of the extras stand at once and never say so. */
static bool is_extras(uint32_t page)
{
    return engine_is(page, "GUI_ArtView") || engine_is(page, "GUI_ModelView") || engine_is(page, "GUI_MiniGames");
}

/* "Select" and "Exit" are one text in the middle of its line. */
static void click_words(MenuBox box)
{
    enum { REACH = 110 };

    if (menu_pointer_clicks((MenuBox){ MIDDLE - REACH, box.y, REACH, box.h }))
        controls_menu_act(MENU_CONFIRM);
    else if (menu_pointer_clicks((MenuBox){ MIDDLE, box.y, REACH, box.h }))
        controls_menu_act(MENU_BACK);
}

static void click_arrow(uint32_t shop, MenuBox box)
{
    const bool right = box.x + box.w / 2 > MIDDLE;

    if (shop && menu_pointer_holds(box))
        shop_arrow(shop, right);
    else if (!shop && menu_pointer_clicks(box))
        controls_menu_press(right ? RIGHT : LEFT);
}

static void look_at(const MenuAddresses *game, uint32_t page, uint32_t parts, uint32_t count)
{
    const bool extras = is_extras(page);
    uint32_t words = 0, shop = 0;

    for (uint32_t i = 0; i < count; i++) {
        const uint32_t part = MEM32(parts + 4 * i);

        if (number_of(part) == WORDS_BELOW)
            words = part;
        else if (number_of(part) == MAP)
            map_box = menu_pointer_box(game, part);
        else if (engine_is(part, "GUI_ShopList"))
            shop = part;
    }
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t part = MEM32(parts + 4 * i), number = number_of(part);

        if (MEM32(part + PART_FLAGS) & PART_HIDDEN || (!extras && MEM32(part + PART_STATE) != PART_STANDS))
            continue;
        if (engine_is(part, "GUI_EggSelector"))
            choose_row(game, part);
        else if (number && MEM32(MEM32(part + PART_ABOUT) + ABOUT_KIND) == KIND_ABILITIES)
            choose_ability(game, part, words);
        else if (MEM32(part + PART_TEXT) == ARROW)
            click_arrow(shop, menu_pointer_box(game, part));
        else if (engine_is(part, "GUI_MGList"))
            choose_game(game, part);
        else if (engine_is(part, "GUI_ModelViewer"))
            turn_model(game, part);
        else if (extras && MEM32(part + PART_TEXT) == SELECT_AND_EXIT)
            click_words(menu_pointer_box(game, part));
        for (size_t k = 0; k < sizeof labels / sizeof *labels; k++)
            if (MEM32(part + PART_TEXT) == labels[k].text && menu_pointer_clicks(menu_pointer_box(game, part))) {
                controls_menu_act(labels[k].act);
                return;
            }
    }
    /* The words lie on the map, and so come before it. */
    if (followed)
        choose_place(game, followed, map_box);
    followed = 0;
}

void atlas_page(const MenuAddresses *game)
{
    const uint32_t page = g_ecx, parts = MEM32(page + PAGE_PARTS), count = parts ? MEM32(page + PAGE_COUNT) : 0;

    if (!count)
        return;
    wide_pages_is(page);
    if (listing())
        list(game, page, parts, count);
    menu_pointer_claim();
    wide_pages_lay();
    look_at(game, page, parts, count);
    wide_pages_take_back();
}

void atlas_places(void)
{
    followed = g_ecx;
}

void atlas_extras(const MenuAddresses *game)
{
    if (is_extras(g_ecx))
        atlas_page(game);
}

static void move_map(void)
{
    /* What the stick does in a frame when it is pushed all the way. */
    const float step = 10;
    const uint32_t map = g_ecx;
    const float zoom = MEMF(map + MAP_ZOOM);
    float right, forward, down;

    if (!(zoom > 0) || MEM32(map + MAP_FLAGS) & MAP_FOLLOWS_POINTS)
        return;
    controls_direction(&right, &forward);
    MEMF(map + MAP_X) += right * step * frame_share.length / zoom;
    MEMF(map + MAP_Z) += forward * step * frame_share.length / zoom;

    if (!drags(map_box, &right, &down))
        return;
    MEMF(map + MAP_X) -= right / zoom;
    MEMF(map + MAP_Z) += down / zoom;
    if (listing())
        fprintf(stderr, "[MAP] by %.1f %.1f, zoom %.4f, to %.2f %.2f\n", right, down, zoom, MEMF(map + MAP_X), MEMF(map + MAP_Z));
}

void atlas_map(uint32_t function)
{
    /* To learn where the map ends, the function is called once more in here. */
    static bool asking;

    if (asking)
        return;
    move_map();
    asking = true;
    wide_pages_measure_map(g_ecx, function);
    asking = false;
}
