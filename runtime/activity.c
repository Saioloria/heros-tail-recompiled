#include "activity.h"

#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>

#include "console.h"
#include "discord.h"
#include "menu_texts.h"
#include "recomp_types.h"

/* docs/game-notes/saved-games.md */
enum { PLAYS = 3, MAP = 0x8, FIGURES = 0x2028, LIGHT_GEMS = 0x56, DARK_GEMS = 0x57, EGGS = 0x58, TASKS = 0x2144, LAST_TASK = 0x84 };
enum { ALL_LIGHT_GEMS = 100, ALL_DARK_GEMS = 40, ALL_EGGS = 80, ALL = ALL_LIGHT_GEMS + ALL_DARK_GEMS + ALL_EGGS + 1 };
/* Discord takes no more than five changes in 20 seconds. */
enum { LOOK_MS = 2000, TURN_MS = 15000 };

/* As the game counts it. */
static int percent(uint32_t state)
{
    const uint32_t figures = state + FIGURES;
    const int last = MEM8(state + TASKS + LAST_TASK / 8) >> LAST_TASK % 8 & 1;

    return (MEM8(figures + LIGHT_GEMS) + MEM8(figures + DARK_GEMS) + MEM8(figures + EGGS) + last) * 100 / ALL;
}

void activity_frame(const ActivityAddresses *game, const SaveAddresses *texts)
{
    static const struct { MenuText text; int place, all; const char *picture; } turns[] = {
        { T_DONE, 0, 0, "progress" }, { T_LIGHT_GEMS, LIGHT_GEMS, ALL_LIGHT_GEMS, "light-gem" },
        { T_DARK_GEMS, DARK_GEMS, ALL_DARK_GEMS, "dark-gem" }, { T_EGGS, EGGS, ALL_EGGS, "egg" }
    };
    static Uint64 next;
    const Uint64 now = SDL_GetTicks();
    const size_t turn = now / TURN_MS % SDL_arraysize(turns);
    const Language language = console_language_of(MEM8(game->language));
    char where[SAVE_TITLE] = "", line[96];

    if (now < next)
        return;
    next = now + LOOK_MS;
    if (MEM32(game->mode) != PLAYS) {
        discord_show(menu_text(T_IN_TITLE, language), "", "");
        return;
    }
    /* False while the texts are not there yet. */
    if (!saves_level_title(texts, MEM32(game->state + MAP), where, sizeof where))
        return;
    if (turns[turn].all)
        SDL_snprintf(line, sizeof line, menu_text(turns[turn].text, language), MEM8(game->state + FIGURES + (uint32_t)turns[turn].place), turns[turn].all);
    else
        SDL_snprintf(line, sizeof line, menu_text(turns[turn].text, language), percent(game->state));
    discord_show(where, line, turns[turn].picture);
}
