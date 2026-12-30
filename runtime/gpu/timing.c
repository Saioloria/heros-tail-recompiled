#include "timing.h"

#include <stdbool.h>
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

/* The last frames, one after the other round and round. Not each that is drawn comes to the window. */
enum { KEPT = 4096 };
typedef struct { uint64_t at; float took, drawing, waiting, shaders, textures; bool lacks; } KeptFrame;
typedef struct {
    KeptFrame frame[KEPT];
    uint32_t count;
} Kept;
static Kept drawn, shown;
static SDL_SpinLock lock;           /* for both */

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

static void keep(Kept *in, KeptFrame frame)
{
    SDL_LockSpinlock(&lock);
    in->frame[in->count++ % KEPT] = frame;
    SDL_UnlockSpinlock(&lock);
}

/* From the newest one back, 0 for that one. NULL behind the last one that is young enough. */
static const KeptFrame *kept_at(const Kept *in, uint32_t back, uint64_t since)
{
    const KeptFrame *frame = back < SDL_min(in->count, KEPT) ? &in->frame[(in->count - 1 - back) % KEPT] : NULL;

    return frame && frame->at >= since ? frame : NULL;
}

float timing_shown(void)
{
    static uint64_t before;
    const uint64_t now = SDL_GetTicksNS();
    const float took = before ? (float)milliseconds(now - before) : 0;

    if (before)
        keep(&shown, (KeptFrame){ .at = now, .took = took });
    before = now;
    return took;
}

void timing_why(uint64_t start, TimingWhy *out)
{
    const KeptFrame *frame;

    memset(out, 0, sizeof *out);
    SDL_LockSpinlock(&lock);
    for (uint32_t i = 0; (frame = kept_at(&drawn, i, start)) != NULL; i++) {
        out->lacking += frame->lacks;
        if (frame->took > out->took)
            *out = (TimingWhy){ frame->took, frame->drawing, frame->waiting, frame->shaders, frame->textures, out->lacking };
    }
    SDL_UnlockSpinlock(&lock);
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
    const uint64_t last_second = now - SDL_min(second, now), last_ten = now - SDL_min(10 * second, now);
    float *took = SDL_malloc(KEPT * sizeof *took), slowest = 0;
    const KeptFrame *frame;
    const Kept *in;
    uint32_t count, frames = 0, slow;
    float sum = 0;

    memset(seen, 0, sizeof *seen);
    if (!took)
        return;
    SDL_LockSpinlock(&lock);
    /* Without a window nothing is ever shown. */
    in = shown.count ? &shown : &drawn;
    for (count = 0; (frame = kept_at(in, count, last_ten)) != NULL; count++) {
        const uint64_t age = newest - SDL_min(frame->at / slice, newest);

        took[count] = frame->took;
        /* The slice that is still going on would grow while one looks. */
        if (age >= 1 && age <= TIMING_SLICES)
            seen->slices[TIMING_SLICES - age] = SDL_max(seen->slices[TIMING_SLICES - age], frame->took);
        if (frame->at < last_second)
            continue;
        frames++;
        sum += frame->took;
        seen->longest = SDL_max(seen->longest, frame->took);
    }
    if (frames && sum > 0) {
        seen->mean = sum / (float)frames;
        seen->rate = 1000 / seen->mean;
    }
    for (frames = 0; (frame = kept_at(&drawn, frames, last_second)) != NULL; frames++) {
        seen->drawing += frame->drawing;
        seen->waiting += frame->waiting;
    }
    SDL_UnlockSpinlock(&lock);
    seen->drawing /= (float)SDL_max(frames, 1u);
    seen->waiting /= (float)SDL_max(frames, 1u);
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

static bool lacks;

void timing_left_out(int draws, int stays)
{
    lacks = true;
    if (slow_limit() > 0)
        fprintf(stderr, "[SLOW] at %.2f s %d draws wait for their shaders, %s\n", milliseconds(SDL_GetTicksNS()) / 1000, draws,
                stays ? "the last picture stays" : "shown without them");
}

uint32_t timing_since(uint64_t start, TimingTook *out)
{
    float *took = SDL_malloc(KEPT * sizeof *took);
    const KeptFrame *frame;
    uint32_t count, slow;

    memset(out, 0, sizeof *out);
    if (!took)
        return 0;
    SDL_LockSpinlock(&lock);
    for (count = 0; (frame = kept_at(&drawn, count, start)) != NULL; count++) {
        took[count] = frame->took;
        out->waits += frame->waiting;
    }
    SDL_UnlockSpinlock(&lock);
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
        keep(&drawn, (KeptFrame){ now, (float)milliseconds(now - before), (float)milliseconds(times[TIME_DRAWING].spent),
                                  (float)milliseconds(times[TIME_WAITING].spent),
                                  (float)milliseconds(times[TIME_SHADERS].spent + times[TIME_PIPELINES].spent), (float)milliseconds(times[TIME_TEXTURES].spent), lacks });
    before = now;
    lacks = false;
    memset(times, 0, sizeof times);
}
