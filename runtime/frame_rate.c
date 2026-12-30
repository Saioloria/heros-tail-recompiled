#include "frame_rate.h"

#include <float.h>
#include <math.h>
#include <stdio.h>

#include <SDL3/SDL_atomic.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>

#include "disc.h"
#include "imports.h"
#include "kernel.h"
#include "library_host.h"
#include "probe.h"
#include "recomp_types.h"
#include "settings.h"
#include "skip.h"

enum {
    DEVICE_REFRESH = 0x84, DEVICE_BLANKS = 0x978, DEVICE_KNOWN = 0x980,
    RATE = 0x0, HALF = 0x4, WANTED = 0x8, MEASURED = 0x10, SECONDS = 0x14, OF_60 = 0x18, LENGTH = 0x1C, OF_60_TOO = 0x20,
    LENGTH_TOO = 0x24, SCALE = 0x28, OF_60_SCALED = 0x2C, LENGTH_SCALED = 0x30, OF_60_SCALED_TOO = 0x34, LENGTH_SCALED_TOO = 0x38
};

/* 0 while the game runs at the disc's own rate. */
static SDL_AtomicInt pace;

static float part_of_the_way(float part)
{
    return part >= 1 || frame_share.length == 1 ? part : 1 - SDL_powf(1 - part, frame_share.length);
}

/* For tools/frame_steps.py: whether what is at `at` goes on in every frame from where it was in the one before. */
enum { WATCHED = 1 << 16 };
static struct { uint32_t at, who, frame; float after; } *watched;
static struct { uint32_t at, on, off, twice; double size; } sites[4096];
static uint32_t frame_number;

static void watch(uint32_t at, uint32_t who, float before, float change)
{
    uint32_t place = (at * 2654435761u ^ who * 40503u) % WATCHED, site = at * 2654435761u % SDL_arraysize(sites);

    if (!watched)
        watched = SDL_calloc(WATCHED, sizeof *watched);
    while (sites[site].at && sites[site].at != at)
        site = (site + 1) % SDL_arraysize(sites);
    sites[site].at = at;
    sites[site].size += SDL_fabsf(change);
    if (watched[place].at != at || watched[place].who != who || frame_number - watched[place].frame > 1)
        sites[site].off++;
    else if (watched[place].frame == frame_number)
        sites[site].twice++;
    else if (SDL_fabsf(before - watched[place].after) <= SDL_fabsf(change) * 0.01f)
        sites[site].on++;
    else
        sites[site].off++;
    watched[place].at = at;
    watched[place].who = who;
    watched[place].frame = frame_number;
    watched[place].after = before + change;
}

static void print_watched(void)
{
    if (!watched || frame_number % 600)
        return;
    for (size_t i = 0; i < SDL_arraysize(sites); i++)
        if (sites[i].at)
            fprintf(stderr, "[WATCH] %08X goes on %u, not %u, twice %u, by %.6g\n", sites[i].at, sites[i].on, sites[i].off,
                    sites[i].twice, sites[i].size / (sites[i].on + sites[i].off + sites[i].twice));
}

/* At 60 what the frame before did is a sixtieth of a second old. Shorter frames have to look further back for that. */
static double sixtieths;

static float late(uint32_t at, float value)
{
    enum { KEPT = 32 };
    static struct { uint32_t at, frame, count; struct { double when; float value; } kept[KEPT]; } readers[16];
    size_t i = 0;
    uint32_t back = 0;

    while (i < SDL_arraysize(readers) - 1 && readers[i].at && readers[i].at != at)
        i++;
    if (readers[i].at != at || frame_number - readers[i].frame > 1)
        readers[i].count = 0;
    readers[i].at = at;
    readers[i].frame = frame_number;
    readers[i].kept[readers[i].count % KEPT].when = sixtieths;
    readers[i].kept[readers[i].count++ % KEPT].value = value;
    while (back + 1 < SDL_min(readers[i].count, KEPT)
           && sixtieths - readers[i].kept[(readers[i].count - 1 - back) % KEPT].when < 0.99 - (double)frame_share.length)
        back++;
    return readers[i].kept[(readers[i].count - 1 - back) % KEPT].value;
}

FrameShare frame_share = { 1, 1, part_of_the_way, watch, late };

void frame_rate_frame(const FrameRateAddresses *game)
{
    const int wanted = setting(SETTING_FRAME_RATE), rate = wanted ? wanted : disc->refresh;
    const uint32_t device = MEM32(game->device);

    /* The game begins no frame before a vertical blank. */
    if (skip_running() && device)
        MEM32(device + DEVICE_BLANKS) = 1;
    if (wanted == SDL_GetAtomicInt(&pace) || !device)
        return;
    xbox_SetVblankRate((unsigned)wanted);
    /* The game would make its pictures anew for a rate it does not know, and in a level there is no memory for that. */
    MEM32(device + DEVICE_REFRESH) = MEM32(device + DEVICE_KNOWN) = (uint32_t)rate;
    MEM32(game->rates + RATE) = MEM32(game->rates + WANTED) = (uint32_t)rate;
    MEM32(game->rates + HALF) = (uint32_t)rate / 2;
    SDL_SetAtomicInt(&pace, wanted);
}

void frame_rate_length(const FrameRateAddresses *game, uint32_t original)
{
    /* The engine was made for 15 frames a second and more. */
    static const float longest = 1.0f / 15;
    static Uint64 last;
    static float part;
    const Uint64 now = SDL_GetTicksNS();
    const int rate = SDL_GetAtomicInt(&pace);
    float took = last && now > last ? (float)(now - last) / (float)SDL_NS_PER_SECOND : 0, scale;

    library_original(original);
    last = now;
    frame_number++;
    print_watched();
    if ((!rate && !skip_running()) || took <= 0) {
        frame_share.length = 1;
        frame_share.count = 1;
        return;
    }
    /* The game measures in whole frames a second and lags behind. A paced frame takes a whole number of blanks. */
    if (rate < FRAME_RATE_UNLIMITED)
        took = SDL_max(SDL_roundf(took * (float)rate), 1) / (float)rate;
    took = skip_running() ? skip_step() : probe_length(SDL_min(took, longest));
    frame_share.length = 60 * took;
    sixtieths += frame_share.length;
    part += frame_share.length;
    frame_share.count = part >= 1;
    part = SDL_min(part - (float)frame_share.count, 1);
    scale = MEMF(game->rates + SCALE);
    MEMF(game->rates + MEASURED) = 1 / took;
    MEMF(game->rates + SECONDS) = took;
    MEMF(game->rates + LENGTH) = MEMF(game->rates + LENGTH_TOO) = 60 * took;
    MEMF(game->rates + OF_60) = MEMF(game->rates + OF_60_TOO) = 1 / (60 * took);
    MEMF(game->rates + LENGTH_SCALED) = MEMF(game->rates + LENGTH_SCALED_TOO) = scale * 60 * took;
    MEMF(game->rates + OF_60_SCALED) = MEMF(game->rates + OF_60_SCALED_TOO) = 1 / (scale * 60 * took);
}

/* A body gets faster first and then falls for the whole frame at that speed, which makes jumps lower the longer the frame is.
 * What a frame of a sixtieth would add to its way is added here, so that they are as high as at 60. */
void frame_rate_fall(uint32_t original, float fastest)
{
    enum { FLAGS = 0x8, WEIGHTLESS = 1, TOUCHES_GROUND = 2, REST = 0xA, RESTS = 1, SPEED = 0x7C, GRAVITY = 0x80, FASTEST = 0x88, WAY = 0x94 };
    const uint32_t body = g_ecx, flags = MEM16(body + FLAGS);
    const float length = frame_share.length, gravity = MEMF(body + GRAVITY);

    if (fastest == 0)
        fastest = MEMF(body + FASTEST) > 0 ? MEMF(body + FASTEST) : FLT_MAX;
    /* Water takes the speed back to 0 in every frame and makes the next way from the last one: the fall is a push like any other. */
    if (length < 1 && MEMF(body + SPEED) != 0 && !(flags & WEIGHTLESS) && (flags & TOUCHES_GROUND || !(MEM8(body + REST) & RESTS))
        && MEMF(body + SPEED) - length * gravity > -fastest)
        MEMF(body + WAY) -= gravity * (1 - length) / 2 * length / 60;
    library_original(original);
}

void frame_rate_move(const uint32_t *callers, int count)
{
    enum { PLACE = 0xC8, NUMBERS = 4 };
    const uint32_t item = g_ecx, way = ARGUMENT(0), back = MEM32(g_esp);

    for (int i = 0; i < count; i++)
        for (uint32_t k = 0; callers[i] == back && k < NUMBERS; k++)
            MEMF(item + PLACE + 4 * k) -= (1 - frame_share.length) * MEMF(way + 4 * k);
}

/* From this way the game makes the speed that a figure keeps. In a short frame the way is so small that rounding the place takes
 * more of it than the water does, and a figure would drift for good. What was added to the place is still known. */
void frame_rate_way(uint32_t original)
{
    enum { BODY = 0x4, PLACE = 0xC8, ADDED = 0x854 };
    const uint32_t figure = g_ecx, way = ARGUMENT(0);

    library_original(original);
    for (uint32_t i = 0; frame_share.length < 1 && i < 3; i++) {
        const float place = MEMF(MEM32(figure + BODY) + PLACE + 4 * i), added = MEMF(figure + ADDED + 4 * i);

        if (fabsf(MEMF(way + 4 * i) - added) <= FLT_EPSILON * fabsf(place))
            MEMF(way + 4 * i) = added;
    }
}

void frame_rate_field_status(uint32_t original)
{
    enum { COUNT = 4 };
    static int rate;
    static uint32_t told, from, since;
    const uint32_t status = ARGUMENT(0);
    const int now = SDL_GetAtomicInt(&pace);
    uint32_t counted;

    library_original(original);
    counted = MEM32(status + COUNT);
    /* The rate can change during a film, whose clock must not jump. */
    if (now != rate) {
        from = told;
        since = counted;
        rate = now;
    }
    told = from + (rate ? (uint32_t)((uint64_t)(counted - since) * (unsigned)disc->refresh / (unsigned)rate)
                        : counted - since);
    MEM32(status + COUNT) = told;
}
