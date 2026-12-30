#include "dialog.h"

#include <math.h>

#include <SDL3/SDL_stdinc.h>
#include <xbox/xboxrecomp.h>

#include "controls.h"
#include "engine.h"
#include "imports.h"
#include "library_host.h"
#include "recomp_types.h"
#include "settings.h"
#include "skip.h"

enum {
    /* From the state on. */
    FLAGS = 0x08, TEXT = 0x18, ENDS = 0x20, NOW = 0x24, TYPED = 0x2C,
    TYPES = 2, ASKS = 4,
    ENDS_BY_ITSELF = 1, TAKES_NO_BUTTON = 2, HINT = 0x10, SHOWN_AT_ONCE = 0x20,
    /* The painter's function that breaks a text into rows, and what it says of them. */
    LAYOUT = 0xF0, FIT = 0x01, LETTERS = 0x08, ROW = 0x0C, ROW_SIZE = 0x10, ROW_LENGTH = 0x04, MOST = 20
};

static uint32_t box;
static bool answers, waits;
/* The rows of the line, 0 before it was drawn, how many go into the box, and how many the player has asked for. */
static struct { int count, fit, wanted, letters, length[MOST]; uint32_t begin[MOST]; } rows;

void dialog_begins(void)
{
    rows.count = rows.wanted = 0;
    if (ARGUMENT(2) & HINT)
        return;
    box = g_ecx;
    skip_line_begins();
}

bool dialog_open(const DialogAddresses *game)
{
    const uint32_t state = box + game->state;

    return box && MEM32(state) == TYPES && MEM32(state + FLAGS) & TAKES_NO_BUTTON && !(MEM32(state + FLAGS) & HINT);
}

void dialog_look(const DialogAddresses *game)
{
    answers = box && MEM32(box + game->state) == ASKS;
    waits = false;
}

bool dialog_answers(void)
{
    return answers;
}

bool dialog_waits(void)
{
    return waits;
}

/* Without the place of the painter the line counts as one row, which is shown at once. */
static void read_rows(const DialogAddresses *game)
{
    static uint32_t layout;
    const uint32_t text = MEM32(box + game->state + TEXT), one = (union { float f; uint32_t u; }){ 1 }.u;

    rows.count = rows.fit = 1;
    rows.letters = 0;
    if (!game->painter || !text || (!layout && !(layout = xbox_HeapAlloc(ROW + MOST * ROW_SIZE, 16))))
        return;
    engine_call_own(LAYOUT, MEM32(box + game->painter), 6, (const uint32_t[6]){ text, box + game->letters, layout, 0, one, 1 });
    if (!MEM8(layout) || MEM8(layout) > MOST || !MEM8(layout + FIT))
        return;
    rows.count = MEM8(layout);
    rows.fit = MEM8(layout + FIT);
    rows.letters = MEM16(layout + LETTERS);
    for (int i = 0; i < rows.count; i++) {
        rows.begin[i] = MEM32(layout + ROW + ROW_SIZE * (uint32_t)i);
        rows.length[i] = MEM8(layout + ROW + ROW_SIZE * (uint32_t)i + ROW_LENGTH);
    }
    /* A press that came before the line was drawn. */
    if (rows.wanted)
        rows.wanted = SDL_min(rows.fit, rows.count);
}

/* How many rows the game has begun to write. The last of them is always in the box. */
static int begun(uint32_t state)
{
    const float now = MEMF(state + NOW), typed = MEMF(state + TYPED);
    int count = 0, left;

    if (now >= typed)
        return rows.count;
    left = (int)ceilf(now * (float)rows.letters / typed);
    while (count < rows.count && left >= 0)
        left -= rows.length[count++];
    return count;
}

bool dialog_complete(const DialogAddresses *game)
{
    const uint32_t state = box + game->state;
    int seen;

    if (MEMF(state + NOW) >= MEMF(state + TYPED) || (rows.wanted && rows.wanted >= rows.count))
        return false;
    seen = begun(state);
    rows.wanted = SDL_min(rows.wanted < seen ? SDL_max(seen, rows.fit) : rows.wanted + rows.fit, SDL_max(rows.count, 1));
    return true;
}

void dialog_draw(const DialogAddresses *game)
{
    const uint32_t state = g_ecx + game->state, now = state + NOW;
    const bool pretends = g_ecx == box && rows.wanted && rows.wanted >= begun(state);
    /* Where the first row begins that is still to come. The text ends there for the moment. */
    const uint32_t end = pretends && rows.wanted < rows.count ? rows.begin[rows.wanted] : 0;
    const uint16_t letter = end ? MEM16(end) : 0;
    const float keep = MEMF(now);

    /* Only for the drawing, so that the line stays as long as the voice needs. */
    if (pretends)
        MEMF(now) = SDL_max(keep, MEMF(state + TYPED));
    if (end)
        MEM16(end) = 0;
    library_original(game->draw);
    MEMF(now) = keep;
    if (end)
        MEM16(end) = letter;
    if (state - game->state == box && !rows.count)
        read_rows(game);
}

/* One that waits for A shows all of itself with the first press already. B ends it like the second one. Keys that are no A for the
 * game do both here. */
void dialog_frame(const DialogAddresses *game)
{
    const uint32_t state = g_ecx + game->state;

    if (!setting(SETTING_SKIP_SCENES) || MEM32(state) != TYPES || MEM32(state + FLAGS) & (ENDS_BY_ITSELF | TAKES_NO_BUTTON | HINT))
        return;
    waits = true;
    if (!controls_line_skipped() && !skip_running()) {
        if (!controls_take_line_next())
            return;
        if (MEMF(state + NOW) < MEMF(state + TYPED)) {
            MEMF(state + NOW) = MEMF(state + TYPED);
            MEM32(state + FLAGS) |= SHOWN_AT_ONCE;
            return;
        }
    }
    MEMF(state + NOW) = MEMF(state + ENDS);
    MEM32(state + FLAGS) |= ENDS_BY_ITSELF;
}
