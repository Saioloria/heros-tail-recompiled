#include "measure.h"

#include <stdio.h>

#include <SDL3/SDL.h>

#include "controls.h"
#include "frame_rate.h"
#include "gpu/gpu.h"
#include "profiles.h"
#include "settings.h"

/* A level can be heavier than the title, a thin computer gets slower as it gets warm, and the system wants the card as well. */
#define SHARE 0.55f

enum { SETTLE = 250, LONG = 450, PATIENCE = 6000 /* ms */, SETTLE_FRAMES = 6, GIVE_UP = 90000 };

static struct {
    bool runs;
    const char *folder;
    int width, height, rate;
    int steps[32], count;       /* those that are of use on the screen */
    int low, high, at;          /* of them: the best that was fast enough, the worst that was not, the one on trial */
    int tried, trials;
    bool counting;
    Uint64 since, began;
    uint32_t frames;
    float times[32];            /* ms a frame of each step, 0 for not tried */
} measure;

static Step step_of(int number)
{
    return profile_steps[measure.steps[number]];
}

static void try_step(int number)
{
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

/* ms a frame, 0 while it is not known yet. Short of frames it takes longer. */
static float time_of_step(void)
{
    const Uint64 now = SDL_GetTicks();
    const uint32_t frames = gpu_frames() - measure.frames;
    const float spent = (float)(now - measure.since);

    if (!measure.counting) {
        const bool settled = gpu_draws_as(step_of(measure.at).scale, step_of(measure.at).samples)
                             && spent >= SETTLE && frames >= SETTLE_FRAMES;

        if (!settled && spent < PATIENCE)
            return 0;
        measure.counting = true;
        measure.since = now;
        measure.frames = gpu_frames();
        return 0;
    }
    if ((spent < LONG || frames < 4) && spent < PATIENCE)
        return 0;
    return spent / (float)SDL_max(frames, 1u);
}

/* The highest rate of the screen that both the card and the processor reach with room to spare. The game is at home at 60. */
static int rate_for(float time)
{
    static const int rates[] = { 240, 144, 120 };

    for (size_t i = 0; i < SDL_arraysize(rates); i++)
        if (measure.rate >= rates[i] - 1 && time <= SHARE * 1000 / (float)rates[i])
            return rates[i];
    return 60;
}

static bool finish(void)
{
    const Step step = step_of(measure.low);
    const int rate = rate_for(measure.times[measure.low]);

    /* Somebody may have changed something in the launcher meanwhile. */
    settings_load(measure.folder);
    profile_measured(step, rate);
    fprintf(stderr, "[MEASURE] done %d %d %d %.0f\n", step.scale, step.samples, rate, 1000 / SDL_max(measure.times[measure.low], 0.1f));
    return true;
}

bool measure_step(void)
{
    float time;

    if (!measure.trials) {
        /* The first pictures are black, and shaders are made. */
        if (!controls_at_title() || gpu_frames() < 30) {
            if (SDL_GetTicks() - measure.began < GIVE_UP)
                return false;
            fprintf(stderr, "[MEASURE] the title did not come\n");
            return true;
        }
        for (int i = 0; i < profile_step_count; i++)
            if (profile_step_fits(i, measure.width, measure.height))
                measure.steps[measure.count++] = i;
        measure.high = measure.count;
        for (int span = measure.high; span > 1; span = (span + 1) / 2)
            measure.trials++;
        measure.trials++;
        try_step(0);
        return false;
    }
    time = time_of_step();
    if (time == 0)
        return false;
    measure.times[measure.at] = time;
    measure.tried++;
    fprintf(stderr, "[MEASURE] step %d %d %d %d %.2f %d\n", measure.tried, measure.trials, step_of(measure.at).scale,
            step_of(measure.at).samples, (double)time, time <= SHARE * 1000 / 60);
    if (measure.at == 0 || time <= SHARE * 1000 / 60)
        measure.low = measure.at;
    else
        measure.high = measure.at;
    if (measure.high - measure.low <= 1)
        return finish();
    try_step((measure.low + measure.high) / 2);
    return false;
}
