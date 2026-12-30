#include "probe.h"

#include <SDL3/SDL.h>

#include "engine.h"
#include "measure.h"
#include "recomp_types.h"
#include "skip.h"

/* Dragon Shores: no other level has as much land, water and grass at once, and none begins as soon. */
enum { LEVEL = 0x0100003A };
static const float before[4] = { 641, 14.8f, -428, 0 }, start[4] = { 638, 14.8f, -415, 0 };

/* In sixtieths of a second. It stands a little before the beginning first, so that the camera comes to be behind it. The best view comes
 * before what counts, as whoever takes a picture of it holds a frame up. */
enum { BEGINS = 20, SETS_OFF = 60, VIEW = SETS_OFF + 65, COUNTS = VIEW + 12, ARRIVED = COUNTS + 200, RESTS = 60 };

static SDL_AtomicInt there, wanted, poses, still, in_view;
static SDL_AtomicU32 since, arrived;           /* ms, 0 for not yet */
/* The game's thread's own. */
static int begun, frame;

void probe_title(const ProbeAddresses *game)
{
    enum { STATE = 0x3B0, WAITS_FOR_START = 1, LEAVES = 10, END = 0x10, SAVED = 0x7C, MAP = 0x8, HASH = 0xDC };
    const uint32_t title = g_ecx, saved = MEM32(game->save) + SAVED;

    if (!measure_runs() || MEM32(title + STATE) != WAITS_FOR_START)
        return;
    engine_call(game->empty, saved, 0, NULL);
    for (uint32_t i = 0; i < MEM32(game->map_count); i++)
        if (MEM32(MEM32(game->maps + 4 * i) + HASH) == LEVEL)
            MEM32(saved + MAP) = i;
    engine_call_own(END, title, 1, (const uint32_t[1]){ 0 });
    MEM32(title + STATE) = LEAVES;
}

static void put(uint32_t figure, const float place[4])
{
    enum { BODY = 0x4, PLACE = 0xC8, FACING = 0xDC, PLACE_BEFORE = 0x874 };
    const uint32_t body = MEM32(figure + BODY);

    for (uint32_t i = 0; body && i < 3; i++)
        MEMF(body + PLACE + 4 * i) = MEMF(figure + PLACE_BEFORE + 4 * i) = place[i];
    if (body)
        MEMF(body + FACING) = place[3];
}

void probe_frame(uint32_t figure)
{
    if (!measure_runs())
        return;
    SDL_SetAtomicInt(&there, figure && !skip_running());
    if (!figure)
        return;
    if (begun != SDL_GetAtomicInt(&wanted)) {
        begun = SDL_GetAtomicInt(&wanted);
        frame = 0;
    }
    if (!begun)
        return;
    if (frame == VIEW && SDL_GetAtomicInt(&poses)) {
        SDL_SetAtomicInt(&still, 1);
        return;
    }
    if (frame == 0 || frame == BEGINS)
        put(figure, frame ? start : before);
    if (frame == VIEW)
        SDL_SetAtomicInt(&in_view, 1);
    if (frame == COUNTS)
        SDL_SetAtomicU32(&since, (Uint32)SDL_GetTicks());
    if (frame == ARRIVED)
        SDL_SetAtomicU32(&arrived, (Uint32)SDL_GetTicks());
    frame = SDL_min(frame + 1, ARRIVED + RESTS);
}

bool probe_walks(float *right, float *forward)
{
    if (!measure_runs() || !begun || frame < SETS_OFF || frame > ARRIVED)
        return false;
    *right = 0;
    *forward = 1;
    return true;
}

float probe_length(float took)
{
    const float nothing = 1e-5f;

    return !measure_runs() || !begun ? took : SDL_GetAtomicInt(&still) ? nothing : 1.0f / 60;
}

bool probe_is_there(void)
{
    return SDL_GetAtomicInt(&there);
}

static void run(bool until_the_view)
{
    SDL_SetAtomicU32(&since, 0);
    SDL_SetAtomicU32(&arrived, 0);
    SDL_SetAtomicInt(&still, 0);
    SDL_SetAtomicInt(&in_view, 0);
    SDL_SetAtomicInt(&poses, until_the_view);
    SDL_AddAtomicInt(&wanted, 1);
}

void probe_run(void)
{
    run(false);
}

void probe_pose(void)
{
    run(true);
}

bool probe_has_view(void)
{
    return SDL_GetAtomicInt(&in_view) != 0;
}

bool probe_poses(void)
{
    return SDL_GetAtomicInt(&still) != 0;
}

uint64_t probe_since(bool *over)
{
    *over = SDL_GetAtomicU32(&arrived) != 0;
    return SDL_MS_TO_NS((uint64_t)SDL_GetAtomicU32(&since));
}
