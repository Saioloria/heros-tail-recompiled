#include "lamps.h"

#include <math.h>
#include <string.h>

#include <SDL3/SDL_mutex.h>
#include <SDL3/SDL_stdinc.h>

static SDL_SpinLock lock;
static struct { Lamp lamps[MOST_LAMPS]; int count; } next;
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

/* The game's light ends at its reach and is weak long before, so ours goes further. */
static float further(void)
{
    return strength > 1 ? 2.0f : 1.6f;
}

void lamps_next_frame(void)
{
    /* What reaches further than a breath, as the flash when Spyro is lost, is bright enough. */
    const float gain = strength > 1 ? 3.0f : 1.5f, ordinary = 10.5f;
    Lamp lamps[MOST_LAMPS];
    int count;

    memset(&pixel, 0, sizeof pixel);
    if (!strength)
        return;
    SDL_LockSpinlock(&lock);
    count = next.count;
    memcpy(lamps, next.lamps, sizeof lamps);
    SDL_UnlockSpinlock(&lock);
    pixel.count[0] = (float)count;
    for (int i = 0; i < count; i++) {
        const Lamp *lamp = &lamps[i];
        const float reach = SDL_max(lamp->reach * further(), 0.1f), half = SDL_max(lamp->reach * 0.45f, 0.1f);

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
    return &pixel;
}

float lamps_figures(void)
{
    return strength > 1 ? 1.5f : 1.2f;
}
