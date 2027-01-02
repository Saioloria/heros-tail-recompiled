#include "breath.h"

#include <stdbool.h>
#include <stddef.h>

#include "engine.h"
#include "imports.h"
#include "recomp_types.h"
#include "settings.h"

/* docs/game-notes/controls.md#breathing */
enum { EFFECT = 0x4, WAIT = 0x20, PHASE = 0x38, LEFT = 0x5FC, IS_THERE = 0x8 };
enum { BODY = 0x4, ANIMATION = 0x178, MOMENTS = 0x7A8, ENDED = 1 };
enum { BREATHE = 4 };
enum { IN = 0x0900002C, OUT_FIRE = 0x0900006B, OUT_LIGHTNING = 0x090001AB, OUT_WATER = 0x090001AD };

static bool goes_on(const BreathAddresses *game)
{
    static const uint32_t action[] = { BREATHE };
    const uint32_t figure = MEM32(game->figure);

    return setting(SETTING_CONTINUOUS_BREATH) && figure && (engine_call(game->held, figure, 1, action) & 0xFF);
}

void breath_frame(const BreathAddresses *game)
{
    /* In sixtieths. Then its light goes out, and two at once would be too bright. */
    static const float full = 100;
    static uint32_t effect;
    static float age;
    const uint32_t breath = g_ecx;

    if (!(engine_call_own(IS_THERE, breath, 0, NULL) & 0xFF))
        return;
    if (MEM32(breath + EFFECT) != effect) {
        effect = MEM32(breath + EFFECT);
        age = 0;
    }
    age += MEMF(game->frame_time);
    if (age < full || !goes_on(game))
        return;
    /* The game forgets it and begins another one in the next frame. */
    MEM32(breath + EFFECT) = 0;
    MEMF(breath + WAIT) = 0;
}

void breath_lightning(const BreathAddresses *game)
{
    static const float least = 10;

    if (MEM32(g_ecx + PHASE) == 1 && MEMF(g_ecx + LEFT) < least && goes_on(game))
        MEMF(g_ecx + LEFT) = least;
}

void breath_pose(const BreathAddresses *game)
{
    const uint32_t figure = g_ecx, body = MEM32(figure + BODY), animation = MEM32(body + ANIMATION);

    if (ARGUMENT(0) || !(MEM32(figure + MOMENTS) & ENDED) || !goes_on(game)
        || (animation != OUT_FIRE && (animation < OUT_LIGHTNING || animation > OUT_WATER)))
        return;
    /* The game does not begin one anew that is there already, but it does after breathing in. */
    MEM32(body + ANIMATION) = IN;
    engine_call(game->animate, figure, 1, &animation);
}
