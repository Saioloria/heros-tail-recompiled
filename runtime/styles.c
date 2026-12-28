#include "styles.h"

#include <SDL3/SDL_stdinc.h>

#include "settings.h"

static SettingId setting_of(StylePart part)
{
    return (SettingId)(SETTING_STYLE_LIGHT + (int)part);
}

static bool has_mix(void)
{
    return setting(SETTING_STYLE_LIGHT) >= 0;
}

PartLevel style_part(StylePart part)
{
    switch (setting(SETTING_STYLE)) {
    case STYLE_AWAKENED: return PART_HIGH;
    case STYLE_CUSTOM:   return (PartLevel)SDL_max(setting(setting_of(part)), PART_OFF);
    default:             return PART_OFF;
    }
}

static void copy_style(void)
{
    for (int part = 0; part < STYLE_PARTS; part++)
        setting_change(setting_of(part), style_part(part));
}

void style_choose(Style style)
{
    if (style == STYLE_CUSTOM && !has_mix())
        copy_style();
    setting_change(SETTING_STYLE, style);
}

void style_choose_part(StylePart part, PartLevel level)
{
    if (setting(SETTING_STYLE) != STYLE_CUSTOM)
        copy_style();
    setting_change(setting_of(part), level);
    setting_change(SETTING_STYLE, STYLE_CUSTOM);
}

Style style_next(void)
{
    Style next = (Style)((setting(SETTING_STYLE) + 1) % STYLES);

    if (next == STYLE_CUSTOM && !has_mix())
        next = STYLE_ORIGINAL;
    style_choose(next);
    return next;
}
