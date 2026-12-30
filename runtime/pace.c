#include "pace.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "frame_rate.h"
#include "gpu/gpu.h"
#include "gpu/timing.h"
#include "settings.h"
#include "skip.h"
#include "style.h"

enum { PERIOD = 5 * 60 * 1000, SHORTEST = 20 * 1000 /* worth a line */, SETTLES = 2000, BETWEEN = 10 * 1000 /* two warnings */ };
/* A stutter is as long as three of the usual pictures, and long enough to be seen. */
static const float times_usual = 3, seen_from = 30;
/* A quarter of a ms each, the last one for all that is longer. */
enum { STEPS = 4, PLACES = 100 * STEPS };

static struct {
    Uint64 last_said;
    uint32_t count, by_time[PLACES], drawn;
    double sum, over;                       /* ms, of all and of those in the last of `by_time` */
    float longest;
    int stutters, unsaid;
} period;
static SDL_Mutex *lock;
/* The last stutter, said a few pictures later: the frame that took so long is only done with once the window has shown it. */
static struct { Uint64 began; float took, usual; int waits; } stutter;
enum { A_FEW = 5 };

/* Written by the game's thread. */
static SDL_AtomicU32 level_now, part_now, level_since;

/* What the picture is made with. Another one begins a new period. */
typedef struct { int scale, samples, style, rate, vsync, packs; } Picture;
static Picture picture;

static Picture picture_now(void)
{
    return (Picture){ setting(SETTING_RENDER_SCALE), setting(SETTING_ANTI_ALIASING), setting(SETTING_STYLE), setting(SETTING_FRAME_RATE),
                      setting(SETTING_VSYNC), setting(SETTING_TEXTURE_PACKS) };
}

void pace_level(uint32_t level, uint32_t part)
{
    if (SDL_GetAtomicU32(&level_now) == level && SDL_GetAtomicU32(&part_now) == part)
        return;
    /* Only where it was loaded the first moment is no part of the game: other ones lie side by side. */
    if (!SDL_GetAtomicU32(&level_now))
        SDL_SetAtomicU32(&level_since, (Uint32)SDL_GetTicks());
    SDL_SetAtomicU32(&part_now, part);
    SDL_SetAtomicU32(&level_now, level);
}

/* Pictures a second in the slowest hundredth. */
static float low(void)
{
    const uint32_t wanted = SDL_max(period.count / 100, 1u);
    uint32_t found = SDL_min(period.by_time[PLACES - 1], wanted);
    double sum = period.by_time[PLACES - 1] ? period.over * found / period.by_time[PLACES - 1] : 0;

    for (int i = PLACES - 2; i >= 0 && found < wanted; i--) {
        const uint32_t more = SDL_min(period.by_time[i], wanted - found);

        found += more;
        sum += (i + 0.5) / STEPS * more;
    }
    return sum > 0 ? (float)(1000 * found / sum) : 0;
}

/* Called with the lock held. */
static void say(void)
{
    static const char *const styles[STYLES] = { "Original", "Awakened", "own style" };
    char rate[24] = "no limit";

    if (period.sum < SHORTEST)
        return;
    if (picture.rate != FRAME_RATE_UNLIMITED)
        SDL_snprintf(rate, sizeof rate, picture.rate ? "%d" : "the disc's rate", picture.rate);
    fprintf(stderr, "[PACE] %.1f min: %.0f pictures a second (%.0f drawn), 1%% low %.0f, the longest %.0f ms, %d stutter%s; %dx%d, %dx, %s, %s, VSync %s\n",
            period.sum / 60000, 1000 * period.count / period.sum, 1000 * period.drawn / period.sum, (double)low(), (double)period.longest, period.stutters, period.stutters == 1 ? "" : "s",
            640 * picture.scale, 480 * picture.scale, picture.samples, styles[SDL_clamp(picture.style, 0, STYLES - 1)], rate, picture.vsync ? "on" : "off");
}

static void begin(void)
{
    const Uint64 said = period.last_said;

    memset(&period, 0, sizeof period);
    period.last_said = said;
}

static void warn(void)
{
    const float took = stutter.took;
    const Uint64 ticks = SDL_GetTicks();
    const uint32_t level = SDL_GetAtomicU32(&level_now), part = SDL_GetAtomicU32(&part_now);
    char more[60] = "", why[160];
    TimingWhy longest;

    timing_why(stutter.began, &longest);
    if (longest.lacking)
        SDL_snprintf(why, sizeof why, "%d frames lacked something whose shaders were new", longest.lacking);
    else if (longest.took < 0.6f * took)
        SDL_strlcpy(why, "the game went on drawing, so it was the window or the system", sizeof why);
    else
        SDL_snprintf(why, sizeof why, "the longest frame: game %.0f ms, renderer %.0f (shaders %.0f, textures %.0f, waiting for the card %.0f)",
                     (double)SDL_max(longest.took - longest.drawing, 0), (double)longest.drawing, (double)longest.shaders, (double)longest.textures,
                     (double)longest.waiting);
    if (period.unsaid)
        SDL_snprintf(more, sizeof more, ", and %d since the last line", period.unsaid);
    fprintf(stderr, "[PACE] a stutter of %.0f ms where %.0f are usual%s, in 0x%08X:0x%08X: %s\n", (double)took, (double)stutter.usual, more, level, part, why);
    period.last_said = ticks;
    period.unsaid = 0;
}

static void note(float took, float usual)
{
    period.stutters++;
    if (stutter.waits || (period.last_said && SDL_GetTicks() - period.last_said < BETWEEN)) {
        period.unsaid++;
        return;
    }
    stutter.took = took;
    stutter.usual = usual;
    /* The frame may have been drawn a moment before it was shown. */
    stutter.began = SDL_GetTicksNS() - (Uint64)((took + 2 * usual) * SDL_NS_PER_MS);
    stutter.waits = A_FEW;
}

/* Whether somebody plays and sees it. */
static bool counts(SDL_Window *window)
{
    const SDL_WindowFlags away = SDL_WINDOW_HIDDEN | SDL_WINDOW_MINIMIZED | SDL_WINDOW_OCCLUDED;

    return SDL_GetAtomicU32(&level_now) && (Uint32)SDL_GetTicks() - SDL_GetAtomicU32(&level_since) > SETTLES && !skip_running() && !skip_film_runs()
           && (!(SDL_GetWindowFlags(window) & away) || SDL_getenv("HT_HIDE_WINDOW"));
}

void pace_shown(SDL_Window *window, float took)
{
    static float usual;
    static Uint64 changed;
    static uint32_t drawn_before;
    static bool counted;
    const Picture picture_next = picture_now();
    const uint32_t drawn = gpu_frames();
    const bool is_new = memcmp(&picture, &picture_next, sizeof picture) != 0, before = counted;

    if (!lock)
        lock = SDL_CreateMutex();
    SDL_LockMutex(lock);
    if (is_new) {
        say();
        begin();
        picture = picture_next;
        changed = SDL_GetTicks();
        usual = 0;
    }
    counted = SDL_GetTicks() - changed > SETTLES && counts(window);
    /* What lies between something that does not count and something that does is neither. */
    if (counted && before && took > 0) {
        const int step = SDL_min((int)(took * STEPS), PLACES - 1);

        period.count++;
        period.by_time[step]++;
        period.drawn += drawn - drawn_before;
        period.sum += took;
        period.over += step == PLACES - 1 ? took : 0;
        period.longest = SDL_max(period.longest, took);
        if (period.count > 30 && took > SDL_max(seen_from, times_usual * usual))
            note(took, usual);
        usual = usual > 0 ? usual + 0.03f * (SDL_min(took, 3 * usual) - usual) : took;
        if (period.sum >= PERIOD) {
            say();
            begin();
        }
    }
    if (stutter.waits && !--stutter.waits)
        warn();
    drawn_before = drawn;
    SDL_UnlockMutex(lock);
}

void pace_ends(void)
{
    if (!lock)
        return;
    SDL_LockMutex(lock);
    say();
    begin();
    SDL_UnlockMutex(lock);
}
