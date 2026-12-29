#include "lamps.h"

#include <math.h>
#include <string.h>

#include <SDL3/SDL_mutex.h>
#include <SDL3/SDL_stdinc.h>

#include "glows.h"
#include "sunlight.h"

static SDL_SpinLock lock;
static struct { Lamp lamps[MOST_LAMPS]; int count; } next;
static Lamp lamps[MOST_LAMPS];
static int own_count, count;                /* the game's own come first */
static LampPixel pixel;
static int strength;

void lamps_set(const Lamp *list, int length)
{
    SDL_LockSpinlock(&lock);
    next.count = SDL_min(length, MOST_LAMPS);
    memcpy(next.lamps, list, (size_t)next.count * sizeof *list);
    SDL_UnlockSpinlock(&lock);
}

void lamps_strength(int wanted)
{
    strength = wanted;
}

/* The game's light ends at its reach and is weak long before, so ours goes further. A breath fades sooner than what glows, or it would
 * fill a whole cave evenly. */
static float further(int i)
{
    return strength < 2 ? 1.6f : i < own_count ? 1.7f : 2.0f;
}

void lamps_next_frame(void)
{
    /* What reaches further than a breath, as the flash when Spyro is lost, is bright enough. */
    const float ordinary = 10.5f;

    memset(&pixel, 0, sizeof pixel);
    if (!strength)
        return;
    SDL_LockSpinlock(&lock);
    own_count = next.count;
    memcpy(lamps, next.lamps, sizeof lamps);
    SDL_UnlockSpinlock(&lock);
    count = own_count + glows_next_frame(lamps, own_count, lamps + own_count, MOST_LAMPS - own_count);
    pixel.count[0] = (float)count;
    for (int i = 0; i < count; i++) {
        const Lamp *lamp = &lamps[i];
        const float reach = SDL_max(lamp->reach * further(i), 0.1f), half = SDL_max(lamp->reach * (i < own_count ? 0.28f : 0.45f), 0.1f);
        const float gain = strength < 2 ? 1.5f : i < own_count ? 2.4f : 3.0f;

        memcpy(pixel.at[i], lamp->at, sizeof lamp->at);
        pixel.at[i][3] = 1 / (reach * reach);
        for (int k = 0; k < 3; k++)
            pixel.color[i][k] = lamp->color[k] * lamp->strength * SDL_min(gain, gain * powf(ordinary / lamp->reach, 3));
        pixel.color[i][3] = 1 / (half * half);
    }
}

bool lamps_on(void)
{
    return strength != 0;
}

const LampPixel *lamps_pixel(void)
{
    sunlight_ground_place(pixel.ground, pixel.ground_size);
    return &pixel;
}

float lamps_figures(void)
{
    return strength > 1 ? 1.5f : 1.2f;
}

/* What the glows and the lava give a thing at this place, and the direction most of it comes from. The game's own lights are not in it. */
static bool falls_on(const float at[3], float light[3], float from[3])
{
    float all = 0;

    memset(light, 0, 3 * sizeof *light);
    memset(from, 0, 3 * sizeof *from);
    for (int i = own_count; i < count; i++) {
        const float *to = pixel.at[i], x = to[0] - at[0], y = to[1] - at[1], z = to[2] - at[2], square = x * x + y * y + z * z;
        const float fades = SDL_max(1 - square * to[3], 0.0f), much = fades * fades / (1 + square * pixel.color[i][3]);
        const float most = much * SDL_max(pixel.color[i][0], SDL_max(pixel.color[i][1], pixel.color[i][2])), length = sqrtf(square) + 0.5f;

        for (int k = 0; k < 3; k++)
            light[k] += pixel.color[i][k] * much;
        from[0] += most * x / length;
        from[1] += most * y / length;
        from[2] += most * z / length;
        all += most;
    }
    for (int slot = 0; slot < SUN_LEVELS; slot++) {
        const float gain = strength > 1 ? 1.0f : 0.5f;
        float lava[3] = { 0 }, side[3] = { 0 };

        if (!sunlight_bounce(slot))
            continue;
        bounce_at(sunlight_bounce(slot), at, lava, side);
        for (int k = 0; k < 3; k++) {
            light[k] += lava[k] * gain;
            from[k] += side[k] * gain;
            all += lava[k] * gain;
        }
    }
    return all > 0.01f;
}

void lamps_shine_on(float (*constants)[4], bool is_figure)
{
    enum { ALL = 96 + 11, AROUND = 96 + 12, SECOND_AT = 96 + 5, SECOND = 96 + 7, ABOVE = 1 };
    const float (*back)[4] = sunlight_vertex()->place;
    float model[4][3], light[3], from[3], length;

    /* From the thing itself to the world: its matrix without the camera's. */
    for (int i = 0; i < 4; i++) {
        const float *c = constants[96 + i];

        for (int j = 0; j < 3; j++)
            model[i][j] = back[j][0] * c[0] + back[j][1] * c[1] + back[j][2] * c[3] + (i == 3 ? back[j][3] : 0);
    }
    model[3][1] += ABOVE;
    if (!falls_on(model[3], light, from))
        return;
    length = sqrtf(from[0] * from[0] + from[1] * from[1] + from[2] * from[2]);
    if (!is_figure) {
        for (int k = 0; k < 3; k++)
            constants[ALL][k] *= 1 + SDL_min(light[k], 1.5f) * 0.6f;
        return;
    }
    /* Figures have room for three lights and the game uses one. */
    if (constants[SECOND][0] + constants[SECOND][1] + constants[SECOND][2] > 0 || length < 1e-4f)
        return;
    /* Not all of its colour, or Spyro would be pink beside lava. */
    for (int k = 0, high = light[1] > light[0] ? light[2] > light[1] ? 2 : 1 : light[2] > light[0] ? 2 : 0; k < 3; k++)
        light[k] += (light[high] - light[k]) * 0.35f;
    for (int i = 0; i < 3; i++) {
        const float *axis = model[i], size = sqrtf(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);

        constants[SECOND_AT][i] = (axis[0] * from[0] + axis[1] * from[1] + axis[2] * from[2]) / SDL_max(size * length, 1e-6f);
        constants[SECOND][i] = SDL_min(light[i], 1.2f) * 0.35f;
        constants[AROUND][i] += SDL_min(light[i], 1.2f) * 0.1f;
    }
}
