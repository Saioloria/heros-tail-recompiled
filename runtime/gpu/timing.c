#include "timing.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL_atomic.h>
#include <SDL3/SDL_mutex.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>

#include "kernel.h"

static struct {
    uint64_t spent;
    uint32_t count;
} times[TIMES];

/* The last frames, one after the other round and round. */
enum { KEPT = 4096 };
typedef struct { uint64_t at; float took, drawing, waiting; } KeptFrame;
static struct {
    SDL_SpinLock lock;
    KeptFrame frame[KEPT];
    uint32_t count;
} kept;

uint64_t timing_start(void)
{
    return SDL_GetTicksNS();
}

void timing_end(TimeOf what, uint64_t start)
{
    times[what].spent += SDL_GetTicksNS() - start;
    times[what].count++;
}

static double milliseconds(uint64_t time)
{
    return (double)time / 1e6;
}

void timing_moment(Moment what, uint64_t start)
{
    static SDL_InitState opened;
    static FILE *file;

    if (SDL_ShouldInit(&opened)) {
        const char *path = getenv("HT_FRAME_TIMES");

        file = path ? fopen(path, "w") : NULL;
        SDL_SetInitialized(&opened, true);
    }
    if (file)
        fprintf(file, "%c %.3f %.3f %u\n", "gdsf"[what], milliseconds(start),
                milliseconds(SDL_GetTicksNS()), xbox_VblankCount());
}

static void keep(uint64_t now, uint64_t before)
{
    const KeptFrame frame = {
        now, (float)milliseconds(now - before), (float)milliseconds(times[TIME_DRAWING].spent), (float)milliseconds(times[TIME_WAITING].spent)
    };

    SDL_LockSpinlock(&kept.lock);
    kept.frame[kept.count++ % KEPT] = frame;
    SDL_UnlockSpinlock(&kept.lock);
}

static int SDLCALL longer_first(const void *a, const void *b)
{
    const float one = *(const float *)a, other = *(const float *)b;

    return (one < other) - (one > other);
}

void timing_look(TimingSeen *seen)
{
    enum { HUNDREDTH = 100 };
    static const uint64_t second = SDL_NS_PER_SECOND, slice = SDL_NS_PER_SECOND / 16;
    const uint64_t now = SDL_GetTicksNS(), newest = now / slice;
    float *took = SDL_malloc(KEPT * sizeof *took), slowest = 0;
    uint32_t count, frames = 0, slow;
    float sum = 0;

    memset(seen, 0, sizeof *seen);
    if (!took)
        return;
    SDL_LockSpinlock(&kept.lock);
    for (count = 0; count < SDL_min(kept.count, KEPT); count++) {
        const KeptFrame *frame = &kept.frame[(kept.count - 1 - count) % KEPT];
        const uint64_t age = newest - SDL_min(frame->at / slice, newest);

        if (now - SDL_min(frame->at, now) > 10 * second)
            break;
        took[count] = frame->took;
        /* The slice that is still going on would grow while one looks. */
        if (age >= 1 && age <= TIMING_SLICES)
            seen->slices[TIMING_SLICES - age] = SDL_max(seen->slices[TIMING_SLICES - age], frame->took);
        if (now - SDL_min(frame->at, now) > second)
            continue;
        frames++;
        sum += frame->took;
        seen->longest = SDL_max(seen->longest, frame->took);
        seen->drawing += frame->drawing;
        seen->waiting += frame->waiting;
    }
    SDL_UnlockSpinlock(&kept.lock);
    if (frames && sum > 0) {
        seen->mean = sum / (float)frames;
        seen->rate = 1000 / seen->mean;
        seen->drawing /= (float)frames;
        seen->waiting /= (float)frames;
    }
    slow = count / HUNDREDTH;
    if (slow) {
        SDL_qsort(took, count, sizeof *took, longer_first);
        for (uint32_t i = 0; i < slow; i++)
            slowest += took[i];
        seen->low = 1000 * (float)slow / slowest;
    }
    SDL_free(took);
}

static double slow_limit(void)
{
    static double limit = -1;

    if (limit < 0)
        limit = getenv("HT_SLOW_FRAMES") ? atof(getenv("HT_SLOW_FRAMES")) : 0;
    return limit;
}

void timing_left_out(int draws, int stays)
{
    if (slow_limit() > 0)
        fprintf(stderr, "[SLOW] at %.2f s %d draws wait for their shaders, %s\n", milliseconds(SDL_GetTicksNS()) / 1000, draws,
                stays ? "the last picture stays" : "shown without them");
}

uint32_t timing_since(uint64_t start, TimingTook *out)
{
    float *took = SDL_malloc(KEPT * sizeof *took);
    uint32_t count = 0, slow;

    memset(out, 0, sizeof *out);
    if (!took)
        return 0;
    SDL_LockSpinlock(&kept.lock);
    for (; count < SDL_min(kept.count, KEPT); count++) {
        const KeptFrame *frame = &kept.frame[(kept.count - 1 - count) % KEPT];

        if (frame->at < start)
            break;
        took[count] = frame->took;
        out->waits += frame->waiting;
    }
    SDL_UnlockSpinlock(&kept.lock);
    out->waits /= (float)SDL_max(count, 1u);
    slow = (count + 9) / 10;
    SDL_qsort(took, count, sizeof *took, longer_first);
    for (uint32_t i = 0; i < count; i++) {
        out->mean += took[i] / (float)count;
        if (i < slow)
            out->slowest += took[i] / (float)slow;
    }
    SDL_free(took);
    return count;
}

void timing_frame(void)
{
    static const char *const names[TIMES] = { "batches", "shaders", "pipelines", "textures", "waits", "reads" };
    static uint64_t before;
    static uint32_t number;
    const uint64_t now = SDL_GetTicksNS();

    number++;
    if (slow_limit() > 0 && before && milliseconds(now - before) > slow_limit()) {
        char line[300];
        int used = snprintf(line, sizeof line, "[SLOW] frame %u at %.2f s: %.1f ms", number, milliseconds(now) / 1000,
                            milliseconds(now - before));

        for (int i = 0; i < TIMES; i++)
            used += snprintf(line + used, sizeof line - (size_t)used, ", %u %s %.1f", times[i].count, names[i],
                             milliseconds(times[i].spent));
        fprintf(stderr, "%s\n", line);
    }
    if (before)
        keep(now, before);
    before = now;
    memset(times, 0, sizeof times);
}
