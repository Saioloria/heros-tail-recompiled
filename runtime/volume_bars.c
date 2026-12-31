#include "volume_bars.h"

#include <SDL3/SDL_stdinc.h>
#include <xbox/xboxrecomp.h>

#include "engine.h"
#include "game_options.h"
#include "imports.h"
#include "recomp_types.h"
#include "settings.h"

/* docs/game-notes/menus.md */
enum {
    MENU_LIST = 0x15C, NEXT = 0x0, NODE_ROW = 0xC,
    ROW_DRAW = 0x5C, ROW_FRAME = 0xA4, BAR_SET = 0xBC, ROW_WORDS = 48, BAR_VALUE = 0x2F0, BAR_EDGE = 6, BAR_TOP = 24,
    FONTS = 0x01000028, FONT = 0x07000001, WHITE = 0x80808080, LEFT = 0,
    PAINTER_BOX = 0x3DC, LETTERS = 5, GAP = 8, LINE_WIDTH = 60, LINE_HEIGHT = 24, LINE_MIDDLE = 11,
    BARS = 2
};

/* For each kind of bar a copy of its table with our functions in it, in memory the game can read. */
static struct { uint32_t original, copy; } tables[BARS];
static uint32_t line;
static const MenuAddresses *places;
static const SkipAddresses *paints;

static uint32_t table_with_ours(uint32_t original)
{
    int i = 0;

    while (i < BARS && tables[i].original && tables[i].original != original)
        i++;
    if (i == BARS)
        return original;
    if (!tables[i].original) {
        const uint32_t copy = xbox_HeapAlloc(4 * ROW_WORDS, 16);

        if (!copy)
            return original;
        for (uint32_t word = 0; word < 4 * ROW_WORDS; word += 4)
            MEM32(copy + word) = MEM32(original + word);
        MEM32(copy + ROW_DRAW) = VOLUME_BARS_DRAW;
        MEM32(copy + BAR_SET) = VOLUME_BARS_SET;
        tables[i].original = original;
        tables[i].copy = copy;
    }
    return tables[i].copy;
}

void volume_bars_menu(const MenuAddresses *menus, const SkipAddresses *painter)
{
    const uint32_t menu = g_ecx;

    if (!line && !(line = xbox_HeapAlloc(2 * LETTERS, 16)))
        return;
    places = menus;
    paints = painter;
    for (uint32_t node = MEM32(menu + MENU_LIST); node; node = MEM32(node + NEXT)) {
        const uint32_t row = MEM32(node + NODE_ROW), table = MEM32(row);

        if (MEM32(table + ROW_FRAME) == menus->bar_frame && MEM32(table + ROW_DRAW) != VOLUME_BARS_DRAW)
            MEM32(row) = table_with_ours(table);
    }
}

/* What the game does in this place of the row's table. */
static void original_of(uint32_t table, uint32_t place)
{
    for (int i = 0; i < BARS; i++)
        if (tables[i].copy == table)
            recomp_lookup(MEM32(tables[i].original + place))();
}

void volume_bars_set(void)
{
    original_of(MEM32(g_ecx), BAR_SET);
    game_options_bar_moved();
}

void volume_bars_draw(void)
{
    const uint32_t row = g_ecx, painter = ARGUMENT(0), table = MEM32(row), one = (union { float f; uint32_t u; }){ 1 }.u;
    char text[LETTERS] = "";
    MenuBox box;

    original_of(table, ROW_DRAW);
    if (!setting(SETTING_VOLUME_PERCENT))
        return;
    box = menu_pointer_box(places, row);
    SDL_snprintf(text, sizeof text, "%d%%", (int)(SDL_clamp(MEMF(row + BAR_VALUE), 0.0f, 100.0f) + 0.5f));
    for (uint32_t i = 0; i < LETTERS; i++)
        MEM16(line + 2 * i) = (uint16_t)text[i];
    engine_call(paints->style, painter, 5, (const uint32_t[5]){ FONTS, FONT, WHITE, one, LEFT });
    MEM32(painter + PAINTER_BOX) = (uint32_t)(box.x + box.w - BAR_EDGE + GAP);
    MEM32(painter + PAINTER_BOX + 4) = (uint32_t)(box.y + (BAR_TOP + box.h) / 2 - LINE_MIDDLE);
    MEM32(painter + PAINTER_BOX + 8) = LINE_WIDTH;
    MEM32(painter + PAINTER_BOX + 12) = LINE_HEIGHT;
    engine_call(paints->write, painter, 1, &line);
}
