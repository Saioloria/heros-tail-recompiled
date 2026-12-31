#include "game_options.h"

#include <math.h>
#include <string.h>

#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>

#include "engine.h"
#include "recomp_types.h"
#include "save_import.h"
#include "saves.h"
#include "settings.h"

/* docs/game-notes/saved-games.md */
enum {
    EFFECTS = 0x4, MUSIC = 0x8, FIRST_PERSON = 0xC, BYRD = 0x10, SPARX = 0x14, CAMERA = 0x18, STILL = 0x1C,
    IN_COMMON = 0xC4, PAD_STILL = 0xB6C,
    RESTS = 300
};
static const struct { SettingId id; uint32_t place; } switches[] = {
    { SETTING_FIRST_PERSON_INVERT, FIRST_PERSON }, { SETTING_BYRD_INVERT, BYRD }, { SETTING_SPARX_INVERT, SPARX },
    { SETTING_ACTIVE_CAMERA, CAMERA }
};

/* When a bar was moved last, 0 once the settings have it. */
static Uint64 moved;

void game_options_bar_moved(void)
{
    moved = SDL_GetTicks();
}

bool game_options_bar_moves(void)
{
    return moved != 0;
}

/* A loaded game brings its own along, which are taken back here. */
void game_options_frame(const GameOptionAddresses *game)
{
    const uint32_t pads = MEM32(game->pads), wanted = (uint32_t)setting(SETTING_VIBRATION);

    if (moved && SDL_GetTicks() - moved >= RESTS) {
        setting_change(SETTING_MUSIC_VOLUME, (int)MEM32(game->words + MUSIC));
        setting_change(SETTING_EFFECTS_VOLUME, (int)lroundf(MEMF(game->words + EFFECTS)));
        moved = 0;
    }
    if (!moved) {
        MEM32(game->words + MUSIC) = (uint32_t)setting(SETTING_MUSIC_VOLUME);
        MEMF(game->words + EFFECTS) = (float)setting(SETTING_EFFECTS_VOLUME);
    }
    for (size_t i = 0; i < SDL_arraysize(switches); i++)
        MEM32(game->words + switches[i].place) = (uint32_t)setting(switches[i].id);
    if (pads && (MEM8(pads + MEM32(game->port) + PAD_STILL) == 0) != (wanted != 0))
        engine_call(game->vibrate, 0, 1, &wanted);
}

static uint32_t word(const uint8_t *at)
{
    return (uint32_t)at[0] | (uint32_t)at[1] << 8 | (uint32_t)at[2] << 16 | (uint32_t)at[3] << 24;
}

static void take(SettingId id, int value, bool all)
{
    if (all)
        setting_change(id, value);
    else if (!setting_is_known(id))
        setting_adopt(id, value);
}

static void adopt(const uint8_t *common, bool all)
{
    const uint8_t *words = common + IN_COMMON;
    const uint32_t loud = word(words + EFFECTS);
    float effects;

    memcpy(&effects, &loud, sizeof effects);
    take(SETTING_MUSIC_VOLUME, (int)word(words + MUSIC), all);
    if (effects >= 0 && effects <= 100)
        take(SETTING_EFFECTS_VOLUME, (int)lroundf(effects), all);
    take(SETTING_VIBRATION, !word(words + STILL), all);
    for (size_t i = 0; i < SDL_arraysize(switches); i++)
        take(switches[i].id, word(words + switches[i].place) != 0, all);
}

void game_options_adopt(const char *user_dir)
{
    uint8_t common[SAVE_COMMON];

    if (saves_newest_common(user_dir, common))
        adopt(common, false);
}

void game_options_adopt_from(const uint8_t *common)
{
    for (int id = SETTING_MUSIC_VOLUME; id <= SETTING_SPARX_INVERT; id++)
        if (setting((SettingId)id) != setting_default((SettingId)id))
            return;
    adopt(common, true);
}
