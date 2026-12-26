#include "stick_history.h"

#include <string.h>

#include <SDL3/SDL_stdinc.h>

#include "frame_rate.h"
#include "recomp_types.h"

enum { WORDS = STICK_SIZE / 4, KEPT = 1024 };
typedef struct { uint32_t words[WORDS]; } Stick;

static struct { double when; Stick stick; } kept[KEPT];
static uint32_t count, owner;
static double now;

static uint32_t place(uint32_t figure, uint32_t ago)
{
    return figure + STICKS + (MEM32(figure + STICK_NEWEST) - ago) % STICK_PLACES * STICK_SIZE;
}

static Stick get(uint32_t address)
{
    Stick stick;

    for (uint32_t i = 0; i < WORDS; i++)
        stick.words[i] = MEM32(address + 4 * i);
    return stick;
}

void stick_history_before(uint32_t figure)
{
    const Stick newest = get(place(figure, 0));

    /* The game empties its places when it puts a figure somewhere. */
    if (count && (figure != owner || memcmp(&newest, &kept[(count - 1) % KEPT].stick, sizeof newest)))
        count = 0;
    owner = figure;
}

void stick_history_after(uint32_t figure)
{
    uint32_t back = 0;

    now += frame_share.length;
    kept[count % KEPT].when = now;
    kept[count++ % KEPT].stick = get(place(figure, 0));
    for (uint32_t ago = 1; ago < STICK_PLACES && frame_share.length < 1; ago++) {
        const uint32_t address = place(figure, ago);

        while (back < SDL_min(count, KEPT) && kept[(count - 1 - back) % KEPT].when > now - ago + 0.01)
            back++;
        if (back == SDL_min(count, KEPT))
            return;
        for (uint32_t i = 0; i < WORDS; i++)
            MEM32(address + 4 * i) = kept[(count - 1 - back) % KEPT].stick.words[i];
    }
}
