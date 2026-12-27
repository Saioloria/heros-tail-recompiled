#include "seek.h"

#include <stdio.h>
#include <stdlib.h>

#include <SDL3/SDL.h>

#include "recomp_types.h"

/* The figure that is played, and its body, which has a place. */
enum { BODY = 0x4, SPEED = 0x6B0, STATE = 0x7EC };
enum { PLACE = 0xC8, FACING = 0xDC };

void seek_frame(uint32_t figure, uint32_t frame_time, uint32_t learned)
{
    static const char *print, *places, *moves;
    static bool looked;
    const uint32_t body = figure ? MEM32(figure + BODY) : 0;
    char *end;

    if (!looked) {
        print = getenv("HT_FIGURE");
        places = getenv("HT_PLACE");
        moves = getenv("HT_LEARNED");
        looked = true;
    }
    if (moves && body)
        MEM32(learned) |= (uint32_t)strtoul(moves, NULL, 0);
    if (places && body && SDL_GetTicks() >= strtoul(places, &end, 10)) {
        for (uint32_t i = 0; i < 3 && *end == ':'; i++)
            MEMF(body + PLACE + 4 * i) = strtof(end + 1, &end);
        if (*end == ':')
            MEMF(body + FACING) = strtof(end + 1, &end);
        places = *end == ',' ? end + 1 : NULL;
    }
    if (print && body)
        fprintf(stderr, "[FIGURE] %.3f at %.4f %.4f %.4f facing %.4f state %X speed %.4f length %.4f\n",
                (double)SDL_GetTicksNS() / SDL_NS_PER_MS, MEMF(body + PLACE), MEMF(body + PLACE + 4), MEMF(body + PLACE + 8),
                MEMF(body + FACING), MEM32(figure + STATE), MEMF(figure + SPEED), MEMF(frame_time));
}
