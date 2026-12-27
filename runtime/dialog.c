#include "dialog.h"

#include <SDL3/SDL_stdinc.h>

#include "controls.h"
#include "imports.h"
#include "library_host.h"
#include "recomp_types.h"
#include "settings.h"
#include "skip.h"

enum {
    /* From the state on. */
    FLAGS = 0x08, ENDS = 0x20, NOW = 0x24, TYPED = 0x2C,
    TYPES = 2,
    ENDS_BY_ITSELF = 1, TAKES_NO_BUTTON = 2, HINT = 0x10
};

static uint32_t box, lines;
static bool whole;

void dialog_begins(void)
{
    if (ARGUMENT(2) & HINT)
        return;
    box = g_ecx;
    whole = false;
    lines++;
    skip_line_begins();
}

uint32_t dialog_lines(void)
{
    return lines;
}

bool dialog_open(const DialogAddresses *game)
{
    const uint32_t state = box + game->state;

    return box && MEM32(state) == TYPES && MEM32(state + FLAGS) & TAKES_NO_BUTTON && !(MEM32(state + FLAGS) & HINT);
}

bool dialog_complete(const DialogAddresses *game)
{
    const bool was = whole || MEMF(box + game->state + NOW) >= MEMF(box + game->state + TYPED);

    whole = true;
    return !was;
}

void dialog_draw(const DialogAddresses *game)
{
    const uint32_t now = g_ecx + game->state + NOW;
    const float keep = MEMF(now);

    /* Only for the drawing, so that the line stays as long as the voice needs. */
    if (whole && g_ecx == box)
        MEMF(now) = SDL_max(keep, MEMF(g_ecx + game->state + TYPED));
    library_original(game->draw);
    MEMF(now) = keep;
}

/* One that waits for A shows all of itself with the first press already. B ends it like the second one. */
void dialog_frame(const DialogAddresses *game)
{
    const uint32_t state = g_ecx + game->state;

    if (!setting(SETTING_SKIP_SCENES) || MEM32(state) != TYPES || MEM32(state + FLAGS) & (ENDS_BY_ITSELF | TAKES_NO_BUTTON | HINT) || !controls_line_skipped())
        return;
    MEMF(state + NOW) = MEMF(state + ENDS);
    MEM32(state + FLAGS) |= ENDS_BY_ITSELF;
}
