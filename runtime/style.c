#include "style.h"

#include <stdio.h>

#include <SDL3/SDL_atomic.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>

#include "console.h"
#include "menu_texts.h"
#include "rate_display.h"
#include "recomp_types.h"

#define ONE(name, text) + 1
enum { PARTS = 0 STYLE_PARTS(ONE), FIRST_PART = SETTING_STYLE + 1, SHOWN = 1600, FADE = 400, NAME_Y = 60 };

static SDL_AtomicInt shown_until;

bool style_is_part(int id)
{
    return id >= FIRST_PART && id < FIRST_PART + PARTS;
}

PartStrength style_part(SettingId part)
{
#if HT_AWAKENED
    const Style style = (Style)setting(SETTING_STYLE);
#else
    /* The setting stays as it is, for a build that has the others. */
    const Style style = STYLE_ORIGINAL;
#endif

    return style == STYLE_AWAKENED ? PART_HIGH : style == STYLE_CUSTOM ? (PartStrength)setting(part) : PART_OFF;
}

void style_change_part(SettingId part, PartStrength strength)
{
    for (int id = FIRST_PART; style_is_part(id); id++)
        setting_change((SettingId)id, id == (int)part ? strength : style_part((SettingId)id));
    setting_change(SETTING_STYLE, STYLE_CUSTOM);
}

int style_text(Style style)
{
    return style == STYLE_ORIGINAL ? T_ORIGINAL : style == STYLE_AWAKENED ? T_AWAKENED : T_OWN_STYLE;
}

static bool has_own(void)
{
    for (int id = FIRST_PART; style_is_part(id); id++)
        if (setting((SettingId)id) != PART_HIGH)
            return true;
    return false;
}

void style_next(void)
{
    int next = (setting(SETTING_STYLE) + 1) % STYLES;

    if (next == STYLE_CUSTOM && !has_own())
        next = STYLE_ORIGINAL;
    setting_change(SETTING_STYLE, next);
    SDL_SetAtomicInt(&shown_until, (int)SDL_GetTicks() + SHOWN);
    fprintf(stderr, "[STYLE] F10: %s\n", menu_text((MenuText)style_text((Style)next), LANGUAGE_ENGLISH));
}

void style_paint(const SkipAddresses *game, uint32_t painter)
{
    const int left = SDL_GetAtomicInt(&shown_until) - (int)SDL_GetTicks();

    if (left > 0 && SDL_GetAtomicInt(&shown_until))
        rate_display_say(game, painter, menu_text((MenuText)style_text((Style)setting(SETTING_STYLE)), console_language_of(MEM8(game->language))), NAME_Y, 1.5f,
                         0x80 * SDL_min(left, FADE) / FADE);
}
