#include "measure.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>

#include <SDL3/SDL.h>

#include "disc.h"
#include "frame_rate.h"
#include "gpu/gpu.h"
#include "gpu/timing.h"
#include "probe.h"
#include "profiles.h"
#include "settings.h"
#include "style.h"
#include "sun.h"

/* How much of the time of a frame may be used, by all of them on the mean and by the slowest tenth: a thin computer gets slower as it
 * gets warm, and the system wants the card as well. Whoever is that much slower need not run to the end. */
static const float share = 0.40f, share_slowest = 0.60f, hopeless = 1.6f;

enum { SETTLE = 300, ENOUGH = 700, PATIENCE = 20000, GIVE_UP = 90000 /* ms */, SETTLE_FRAMES = 6, FEWEST = 10 };
/* Times the game's size: a picture of a trial, and one of those that are compared. */
enum { SMALL = 2, LARGE = 4, WARM = 2 };

typedef struct { float mean, slowest; } Took;       /* ms a frame, on the mean and for the slowest tenth */

/* What it waits for: the level, what a look needs, the picture to be drawn as wanted, the figure to arrive, the figure to stand still,
 * a picture to be written. */
typedef enum { LEVEL, LOOK, DRAWING, RUN, POSE, PICTURE } Wait;

static struct {
    bool runs;
    const char *folder;
    int width, height, rate, style;
    int steps[32], count;       /* those of profile_steps[] that are of use on the screen */

    Wait wait;
    Uint64 since, began;
    uint32_t frames;            /* when it began to wait */

    MeasuredLook looks[LOOKS_MEASURED];
    int look_count, look;       /* in this order, and the one on trial */
    struct { bool known; int step; Took took; } found[LOOKS_MEASURED];  /* -1 when even the first step was too slow */

    int warm;                   /* how often it has run for nothing, WARM times: then the land is loaded, and the camera comes from where it always will */
    int low, high, at;          /* the best step that was fast enough, the worst that was not, the one on trial */
    int tried, trials;
    bool again;                 /* it was too slow once, which can have been somebody else's work */
    bool holds;                 /* the chosen one has to do it once more */
    Took took[32];

    int views;                  /* all is known, and this many of the two that are compared were begun */
    MeasuredLook view;
    char picture[1200];         /* the last one that was asked for, "" once the launcher knows of it */
    int pictures;
} measure;

static Step step_of(int number)
{
    return profile_steps[measure.steps[SDL_max(number, 0)]];
}

static bool fast_enough(Took took, int rate)
{
    return took.mean <= share * 1000 / (float)rate && took.slowest <= share_slowest * 1000 / (float)rate;
}

/* The highest rate of the screen that both the card and the processor reach with room to spare. The game is at home at 60, which is also
 * for a look that was not tried, as even the other one was too much. */
static int rate_for(Took took)
{
    static const int rates[] = { 240, 144, 120 };

    for (size_t i = 0; i < SDL_arraysize(rates); i++)
        if (took.mean > 0 && measure.rate >= rates[i] - 1 && fast_enough(took, rates[i]))
            return rates[i];
    return 60;
}

bool measure_begin(const char *screen, const char *folder)
{
    if (SDL_sscanf(screen, "%dx%d@%d", &measure.width, &measure.height, &measure.rate) != 3 || measure.width < 1 || measure.height < 1)
        return false;
    measure.runs = true;
    measure.folder = folder;
    measure.style = setting(SETTING_STYLE);
    measure.look_count = LOOK_LITTLE;
    /* The style that is wanted comes first. */
    for (int i = 0; i < measure.look_count; i++)
        measure.looks[i] = (MeasuredLook)((i + (measure.style != STYLE_ORIGINAL)) % measure.look_count);
    for (int i = 0; i < profile_step_count; i++)
        if (profile_step_fits(i, measure.width, measure.height))
            measure.steps[measure.count++] = i;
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

static void wait_for(Wait wait)
{
    measure.wait = wait;
    measure.since = SDL_GetTicks();
    measure.frames = gpu_frames();
}

static void draw_as(Step step, int largest)
{
    setting_override(SETTING_RENDER_SCALE, SDL_min(step.scale, largest));
    setting_override(SETTING_ANTI_ALIASING, step.samples);
}

/* ---- trials ---- */

static void try_step(int number, bool again)
{
    measure.again = again;
    measure.at = number;
    draw_as(step_of(number), INT_MAX);
    wait_for(DRAWING);
}

static void begin_look(int number)
{
    const MeasuredLook look = measure.looks[number];

    measure.look = number;
    measure.tried = 0;
    measure.trials = 1;
    measure.holds = false;
    SDL_zeroa(measure.took);
    measure.low = -1;
    measure.high = measure.count;
    /* More light never makes it faster. */
    if (look != LOOK_PLAIN && measure.found[LOOK_PLAIN].known)
        measure.high = SDL_min(measure.found[LOOK_PLAIN].step + 1, measure.count);
    if (look == LOOK_PLAIN && measure.found[LOOK_AWAKENED].known)
        measure.low = measure.found[LOOK_AWAKENED].step;
    for (int span = measure.high - measure.low; span > 1; span = (span + 1) / 2)
        measure.trials++;
    profile_wear(look);
    fprintf(stderr, "[MEASURE] look %d\n", look);
    wait_for(LOOK);
}

static void end_look(void)
{
    const MeasuredLook look = measure.looks[measure.look];
    const Took took = measure.took[SDL_max(measure.low, 0)];
    const Step step = step_of(measure.low);

    measure.found[look].known = true;
    measure.found[look].step = measure.low;
    measure.found[look].took = took;
    fprintf(stderr, "[MEASURE] found %d %d %d %d %.0f %d\n", look, step.scale, step.samples, rate_for(took),
            took.mean > 0 ? (double)(1000 / took.mean) : 0.0, measure.low >= 0);
    /* Where all of the light is too much, a little of it may do, unless there is no room for any. */
    if (measure.look == LOOK_LITTLE - 1 && step_of(measure.found[LOOK_AWAKENED].step).scale < 2 && step_of(measure.found[LOOK_PLAIN].step).scale > 1)
        measure.looks[measure.look_count++] = LOOK_LITTLE;
    if (measure.look + 1 < measure.look_count) {
        begin_look(measure.look + 1);
        return;
    }
    probe_pose();
    wait_for(POSE);
}

/* Half of what is left falls away with each step tried. */
static void next_step(void)
{
    if (measure.high - measure.low > 1) {
        try_step((measure.low + measure.high) / 2, false);
    } else if (measure.low < 0) {
        end_look();
    } else {
        /* It may only be known from the other look so far. */
        measure.holds = true;
        try_step(measure.low, false);
    }
}

static void learn_from_trial(bool good)
{
    if (measure.holds && good) {
        end_look();
        return;
    }
    if (measure.holds)
        measure.low = measure.at - 1;
    else if (good)
        measure.low = measure.at;
    if (!good)
        measure.high = measure.at;
    next_step();
}

/* For tests: HT_SLOWER=4 takes this computer for one that is four times slower. */
static float slower(void)
{
    static float times;

    if (!times)
        times = getenv("HT_SLOWER") ? SDL_max((float)atof(getenv("HT_SLOWER")), 0.01f) : 1;
    return times;
}

/* False while it is not known yet. */
static bool step_took(Took *took)
{
    const float too_long = hopeless * share * 1000 / 60;
    const Uint64 spent = SDL_GetTicks() - measure.since;
    bool over;
    const uint64_t since = probe_since(&over);
    uint32_t frames;

    /* A slow computer already shows that before the figure sets off. */
    if (!since) {
        took->mean = took->slowest = slower() * (float)spent / (float)SDL_max(gpu_frames() - measure.frames, 1u);
        return spent > 2 * ENOUGH && took->mean > too_long;
    }
    frames = timing_since(since, &took->mean, &took->slowest);
    took->mean *= slower();
    took->slowest *= slower();
    return over || spent > PATIENCE || (frames >= FEWEST && SDL_GetTicksNS() - since > SDL_MS_TO_NS(ENOUGH) && took->mean > too_long);
}

/* For the launcher. */
static void take_picture(const char *name, int number, int scale)
{
    char folder[1100];

    SDL_snprintf(folder, sizeof folder, "%s/" MEASURE_FOLDER, measure.folder);
    SDL_CreateDirectory(folder);
    SDL_snprintf(measure.picture, sizeof measure.picture, "%s/%s-%d.bmp", folder, name, number);
    gpu_screenshot_larger(measure.picture, scale);
}

static void hand_over(const char *what)
{
    if (measure.picture[0] && !gpu_screenshot_waits())
        fprintf(stderr, "[MEASURE] %s %s\n", what, measure.picture);
    measure.picture[0] = 0;
}

static void judge(void)
{
    Took *const known = &measure.took[measure.at], took;
    bool good;

    /* One of two names, as the last one may still be read. */
    if (measure.warm && !measure.picture[0] && probe_has_view())
        take_picture("run", ++measure.pictures % 2, SMALL);
    if (measure.warm < WARM) {
        if (!probe_has_view() || (measure.picture[0] && gpu_screenshot_waits()))
            return;
        measure.warm++;
        hand_over("picture");
        if (measure.warm < WARM)
            probe_run();
        else
            next_step();
        return;
    }
    if (!step_took(&took))
        return;
    if (measure.again && took.mean > known->mean)
        took = *known;
    *known = took;
    good = fast_enough(took, 60);
    hand_over("picture");
    if (!good && !measure.again && took.mean <= hopeless * share * 1000 / 60) {
        try_step(measure.at, true);
        return;
    }
    measure.tried++;
    fprintf(stderr, "[MEASURE] step %d %d %d %d %.2f %d, the slowest tenth %.2f\n", measure.tried, SDL_max(measure.trials, measure.tried),
            step_of(measure.at).scale, step_of(measure.at).samples, (double)took.mean, good, (double)took.slowest);
    learn_from_trial(good);
}

/* ---- the comparison ---- */

/* Everything stands still, so that the two pictures differ in nothing but the look. The one that is worn anyway comes first. */
static void draw_view(MeasuredLook look)
{
    measure.views++;
    measure.view = look;
    profile_wear(look);
    draw_as(step_of(measure.found[look].step), LARGE);
    wait_for(LOOK);
}

static void write_down(void)
{
    setting_override(SETTING_STYLE, measure.style);
    /* Somebody may have changed something in the launcher meanwhile. */
    settings_load(measure.folder);
    for (int i = 0; i < LOOK_LITTLE; i++)
        profile_measured((MeasuredLook)i, step_of(measure.found[i].step), rate_for(measure.found[i].took));
    fprintf(stderr, "[MEASURE] done after %.1f s\n", (double)(SDL_GetTicks() - measure.began) / 1000);
}

/* ---- all of it ---- */

static bool is_over(Uint64 spent)
{
    const MeasuredLook look = measure.views ? measure.view : measure.looks[measure.look];
    uint32_t all;

    switch (measure.wait) {
    case LEVEL:
        return probe_is_there();
    case LOOK:
        return spent >= SETTLE && (look == LOOK_PLAIN || sun_is_ready()) && !gpu_shaders_left(&all);
    case DRAWING:
        return gpu_draws_as(setting(SETTING_RENDER_SCALE), setting(SETTING_ANTI_ALIASING)) && !gpu_shaders_left(&all)
               && gpu_frames() - measure.frames >= SETTLE_FRAMES;
    case POSE:
        return probe_poses();
    case PICTURE:
        return !gpu_screenshot_waits();
    case RUN:
        break;
    }
    return true;
}

/* One of the two pictures is there. True once it was the second. */
static bool go_on(void)
{
    char what[16];

    SDL_snprintf(what, sizeof what, "view %d", measure.view);
    hand_over(what);
    if (measure.views == 1) {
        draw_view(measure.view == LOOK_PLAIN ? LOOK_AWAKENED : LOOK_PLAIN);
        return false;
    }
    write_down();
    return true;
}

bool measure_step(void)
{
    const Uint64 spent = SDL_GetTicks() - measure.since;

    if (!is_over(spent) && spent < (measure.wait == LEVEL ? GIVE_UP : PATIENCE))
        return false;
    switch (measure.wait) {
    case LEVEL:
        if (!probe_is_there()) {
            fprintf(stderr, "[MEASURE] the level did not come\n");
            return true;
        }
        begin_look(0);
        break;
    case LOOK:
        if (measure.views)
            wait_for(DRAWING);
        else if (measure.warm == WARM)
            next_step();
        else
            try_step(0, false);
        break;
    case DRAWING:
        if (measure.views) {
            take_picture("view", measure.view, LARGE);
            wait_for(PICTURE);
        } else {
            probe_run();
            wait_for(RUN);
        }
        break;
    case RUN:
        judge();
        break;
    case POSE:
        draw_view(measure.looks[measure.look]);
        break;
    case PICTURE:
        return go_on();
    }
    return false;
}

/* ---- while somebody plays ---- */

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
                LATE, setting(SETTING_RENDER_SCALE), setting(SETTING_ANTI_ALIASING), setting(SETTING_FRAME_RATE));
}
