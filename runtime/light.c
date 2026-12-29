#include "light.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "gpu/lamps.h"
#include "recomp_types.h"
#include "style.h"

/* docs/game-notes/graphics.md#lights */
enum {
    SCENE_LIGHTS = 0x7C, LIGHTS_BLOCKS = 0x04, LIGHTS_COUNT = 0x24, MOST_LIGHTS = 128, BLOCK = 16, LIGHT = 0x44,
    LIGHT_AT = 0x00, LIGHT_COLOR = 0x20, LIGHT_REACH = 0x38, LIGHT_IS_FAR = 0x3C, LIGHT_USED = 0x41
};

/* One light from when it appears until it has faded. The place stays that of the last frame it was there. */
typedef struct { uint32_t of; bool there; float strength; Lamp lamp; } Known;

static float number(uint32_t at)
{
    const uint32_t bits = MEM32(at);
    float value;

    memcpy(&value, &bits, sizeof value);
    return value;
}

static Known *known_of(Known *known, uint32_t light)
{
    Known *free_one = NULL;

    for (int i = 0; i < MOST_LAMPS; i++) {
        if (known[i].of == light)
            return &known[i];
        if (!known[i].of && !free_one)
            free_one = &known[i];
    }
    if (free_one)
        *free_one = (Known){ .of = light };
    return free_one;
}

static void read_lights(uint32_t lights, Known *known)
{
    static int told = -1;
    const uint32_t count = SDL_min(MEM32(lights + LIGHTS_COUNT), (uint32_t)MOST_LIGHTS);

    if (told < 0)
        told = getenv("HT_LIGHTS") != NULL;
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t block = MEM32(lights + LIGHTS_BLOCKS + 4 * (i / BLOCK)), light = block + LIGHT * (i % BLOCK);
        Known *one;

        if (!block || !MEM8(light + LIGHT_USED) || MEM8(light + LIGHT_IS_FAR) || !(one = known_of(known, light)))
            continue;
        for (uint32_t k = 0; k < 3; k++) {
            one->lamp.at[k] = number(light + LIGHT_AT + 4 * k);
            one->lamp.color[k] = number(light + LIGHT_COLOR + 4 * k);
        }
        one->lamp.reach = number(light + LIGHT_REACH);
        if (told && !one->strength && !one->there)
            fprintf(stderr, "[LIGHT] %u at %.1f %.1f %.1f colour %.2f %.2f %.2f reach %.1f\n", i, one->lamp.at[0], one->lamp.at[1], one->lamp.at[2],
                    one->lamp.color[0], one->lamp.color[1], one->lamp.color[2], one->lamp.reach);
        one->there = true;
    }
}

void light_frame(uint32_t scene)
{
    static Known known[MOST_LAMPS];
    static Uint64 before;
    const float comes = 0.10f, goes = 0.50f;
    const Uint64 now = SDL_GetTicksNS();
    const float passed = SDL_min((float)(now - before) / 1e9f, 0.1f);
    const uint32_t played = MEM32(scene), lights = played ? MEM32(played + SCENE_LIGHTS) : 0;
    Lamp lamps[MOST_LAMPS];
    int count = 0;

    before = now;
    for (int i = 0; i < MOST_LAMPS; i++)
        known[i].there = false;
    if (lights && style_part(SETTING_STYLE_LIGHT))
        read_lights(lights, known);
    for (int i = 0; i < MOST_LAMPS; i++) {
        Known *one = &known[i];

        if (!one->of)
            continue;
        one->strength = SDL_clamp(one->strength + (one->there ? passed / comes : -passed / goes), 0.0f, 1.0f);
        if (one->strength <= 0 && !one->there) {
            one->of = 0;
            continue;
        }
        lamps[count] = one->lamp;
        lamps[count++].strength = one->strength * one->strength * (3 - 2 * one->strength);
    }
    lamps_set(lamps, count);
}
