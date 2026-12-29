#include "measure.h"

#include <stdio.h>

#include <SDL3/SDL.h>

#include "controls.h"
#include "disc.h"
#include "frame_rate.h"
#include "gpu/gpu.h"
#include "gpu/timing.h"
#include "profiles.h"
#include "settings.h"
#include "style.h"
#include "sun.h"

/* How much of the time of a frame may be used, by all of them on the mean and by the slowest tenth: some places are heavier, a thin
 * computer gets slower as it gets warm, and the system wants the card as well. */
static const float share = 0.40f, share_slowest = 0.60f;
/* With a sun the title is more work than a level: 17 ms where five of those took 9 to 13. */
static const float lit_title = 0.8f;

enum { SETTLE = 500, LONG = 1000, HOLD = 3000, PATIENCE = 10000, LIGHT = 20000 /* ms */, SETTLE_FRAMES = 12, FEWEST = 10, GIVE_UP = 90000 };

/* ms a frame, on the mean and for the slowest tenth */
typedef struct { float mean, slowest; } Took;

static struct {
    bool runs;
    const char *folder;
    int width, height, rate;
    int steps[32], count;       /* those that are of use on the screen */
    int low, high, at;          /* of them: the best that was fast enough, the worst that was not, the one on trial */
    int tried, trials;
    bool counting, again;       /* it was too slow once, which can have been somebody else's work */
    bool holds;                 /* the chosen one has to last for longer */
    Uint64 since, began, title;
    uint32_t frames;
    Took took[32];              /* of each step, 0 for not tried */
} measure;

static Step step_of(int number)
{
    return profile_steps[measure.steps[number]];
}

static bool fast_enough(Took took, int rate)
{
    return took.mean <= share * 1000 / (float)rate && took.slowest <= share_slowest * 1000 / (float)rate;
}

static void try_step(int number, bool again)
{
    measure.again = again;
    measure.at = number;
    setting_override(SETTING_RENDER_SCALE, step_of(number).scale);
    setting_override(SETTING_ANTI_ALIASING, step_of(number).samples);
    measure.counting = false;
    measure.since = SDL_GetTicks();
    measure.frames = gpu_frames();
}

bool measure_begin(const char *screen, const char *folder)
{
    if (SDL_sscanf(screen, "%dx%d@%d", &measure.width, &measure.height, &measure.rate) != 3 || measure.width < 1 || measure.height < 1)
        return false;
    measure.runs = true;
    measure.folder = folder;
    setting_override(SETTING_FRAME_RATE, FRAME_RATE_UNLIMITED);
    setting_override(SETTING_WIDESCREEN, 1);
    setting_override(SETTING_ANISOTROPY, 16);
    setting_override(SETTING_SKIP_INTRO, 1);
    setting_override(SETTING_RENDER_SCALE, 1);
    setting_override(SETTING_ANTI_ALIASING, 1);
    measure.began = SDL_GetTicks();
    return true;
}

bool measure_runs(void)
{
    return measure.runs;
}

/* False while it is not known yet. Short of frames it takes longer. */
static bool step_took(Took *took)
{
    const Uint64 now = SDL_GetTicks();
    const uint32_t frames = gpu_frames() - measure.frames;
    const Uint64 spent = now - measure.since;
    uint32_t all;

    if (!measure.counting) {
        const bool settled = gpu_draws_as(step_of(measure.at).scale, step_of(measure.at).samples) && !gpu_shaders_left(&all)
                             && spent >= SETTLE && frames >= SETTLE_FRAMES;

        if (settled || spent >= PATIENCE) {
            measure.counting = true;
            measure.since = now;
            measure.frames = gpu_frames();
        }
        return false;
    }
    if ((spent < (measure.holds ? HOLD : LONG) || frames < FEWEST) && spent < PATIENCE)
        return false;
    if (!timing_since(SDL_MS_TO_NS(measure.since), &took->mean, &took->slowest))
        took->mean = took->slowest = (float)spent;
    if (style_part(SETTING_STYLE_SUN)) {
        took->mean *= lit_title;
        took->slowest *= lit_title;
    }
    return true;
}

/* The highest rate of the screen that both the card and the processor reach with room to spare. The game is at home at 60. */
static int rate_for(Took took)
{
    static const int rates[] = { 240, 144, 120 };

    for (size_t i = 0; i < SDL_arraysize(rates); i++)
        if (measure.rate >= rates[i] - 1 && fast_enough(took, rates[i]))
            return rates[i];
    return 60;
}

static bool finish(void)
{
    const Step step = step_of(measure.low);
    const Took took = measure.took[measure.low];
    const int rate = rate_for(took);

    /* Somebody may have changed something in the launcher meanwhile. */
    settings_load(measure.folder);
    profile_measured(step, rate);
    fprintf(stderr, "[MEASURE] done %d %d %d %.0f\n", step.scale, step.samples, rate, (double)(1000 / SDL_max(took.mean, 0.1f)));
    return true;
}

/* 1 when the first step can be tried, -1 when that will never be. */
static int title_is_there(void)
{
    const Uint64 now = SDL_GetTicks();

    /* The first pictures are black, and shaders are made. */
    if (!controls_at_title() || gpu_frames() < 30) {
        if (now - measure.began < GIVE_UP)
            return 0;
        fprintf(stderr, "[MEASURE] the title did not come\n");
        return -1;
    }
    if (!measure.title)
        measure.title = now;
    return !(style_part(SETTING_STYLE_SUN) || style_part(SETTING_STYLE_LIGHT)) || sun_is_ready() || now - measure.title > LIGHT;
}

static void begin_trials(void)
{
    for (int i = 0; i < profile_step_count; i++)
        if (profile_step_fits(i, measure.width, measure.height))
            measure.steps[measure.count++] = i;
    measure.high = measure.count;
    for (int span = measure.high; span > 1; span = (span + 1) / 2)
        measure.trials++;
    /* The first one, and the chosen one for longer. */
    measure.trials += 2;
    try_step(0, false);
}

/* Half of what is left falls away with each step tried. Then the best one has to last, or it is the one below. */
static bool next_step(bool good)
{
    if (measure.holds) {
        if (good || !measure.at)
            return finish();
        measure.low = measure.at - 1;
    } else {
        if (measure.at == 0 || good)
            measure.low = measure.at;
        else
            measure.high = measure.at;
        measure.holds = measure.high - measure.low <= 1;
    }
    try_step(measure.holds ? measure.low : (measure.low + measure.high) / 2, false);
    return false;
}

bool measure_step(void)
{
    Took *const known = &measure.took[measure.at], took;
    bool good;

    if (!measure.trials) {
        const int there = title_is_there();

        if (there > 0)
            begin_trials();
        return there < 0;
    }
    if (!step_took(&took))
        return false;
    if (measure.again && took.mean > known->mean)
        took = *known;
    *known = took;
    good = fast_enough(took, 60);
    if (!good && !measure.again) {
        try_step(measure.at, true);
        return false;
    }
    fprintf(stderr, "[MEASURE] step %d %d %d %d %.2f %d, the slowest tenth %.2f\n", ++measure.tried, measure.trials, step_of(measure.at).scale,
            step_of(measure.at).samples, (double)took.mean, good, (double)took.slowest);
    return next_step(good);
}

/* The rate that can be seen: the screen holds the game back with vsync. */
int measure_rate_wanted(SDL_Window *window)
{
    const SDL_DisplayMode *mode = window && setting(SETTING_VSYNC) ? SDL_GetCurrentDisplayMode(SDL_GetDisplayForWindow(window)) : NULL;
    const int wanted = setting(SETTING_FRAME_RATE) ? setting(SETTING_FRAME_RATE) : disc->refresh;

    return mode && mode->refresh_rate > 1 ? SDL_min(wanted, (int)mode->refresh_rate) : wanted;
}

void measure_watch(SDL_Window *window)
{
    enum { SECOND = 1000, LATE = 4, REST = 6 };
    static Uint64 since;
    static uint32_t frames, waited;
    static int late, rest;
    const Uint64 now = SDL_GetTicks();
    int wanted;
    const uint32_t frames_now = gpu_frames(), waited_now = gpu_waited();
    float rate, waits;

    if (since && now - since < SECOND)
        return;
    rate = (float)(frames_now - frames) * SECOND / (float)SDL_max(now - since, 1u);
    waits = (float)(waited_now - waited) / (float)SDL_max(now - since, 1u);
    frames = frames_now;
    waited = waited_now;
    if (!since || rest > 0) {
        rest -= since != 0;
        since = now;
        late = 0;
        return;
    }
    since = now;
    if (!setting(SETTING_STEADY) || profile_now() != PROFILE_AUTOMATIC || !profile_is_measured()
        || setting(SETTING_FRAME_RATE) == FRAME_RATE_UNLIMITED)
        return;
    wanted = measure_rate_wanted(window);
    /* Loading and a slow processor make pictures late as well, but then the card has nothing to be waited for. */
    late = rate > 1 && rate < 0.93f * (float)wanted && waits > 0.10f ? late + 1 : 0;
    if (late < LATE)
        return;
    late = 0;
    rest = REST;
    if (profile_step_down())
        fprintf(stderr, "[GRAPHICS] %.0f of %d pictures a second for %d s: down to %d times the size, %d samples, %d a second\n", (double)rate, wanted,
                LATE, setting(SETTING_AUTO_SCALE), setting(SETTING_AUTO_ANTI_ALIASING), setting(SETTING_FRAME_RATE));
}
