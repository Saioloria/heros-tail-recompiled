#include "rate_display.h"

#include <SDL3/SDL.h>

#include "console.h"
#include "gpu/gpu.h"
#include "gpu/timing.h"
#include "menu_texts.h"
#include "recomp_types.h"
#include "screen_text.h"
#include "settings.h"
#include "widescreen.h"

/* In the game's 640 by 480 */
enum { EDGE = 8, PAD = 9, GRAPH_HEIGHT = 34, GRAPH_TOP = 36, TEXT_TOP = GRAPH_TOP + GRAPH_HEIGHT + 5, LONGEST = SCREEN_TEXT_MOST };
enum { LINE_NUMBER, LINE_UNIT, LINE_MEAN, LINE_FRAMES, LINE_WORK, LINE_PICTURE, LINE_CARD, LINES };
static const float big = 1.5f, usual = 1.0f;
/* Small letters cannot be read where a texel is a pixel. */
static const struct Layout { float letters; int step, bar; } sharp = { 0.62f, 13, 3 }, coarse = { 1.0f, 18, 4 };

typedef enum { ON_TIME, LATE, FAR_TOO_LATE } Verdict;
static const uint32_t colors[] = { 0x48803C, 0x206A80, 0x283080 };
enum { LILAC = 0x805868, GROUND = 0x76241020, FRAME = 0x80804868, TARGET = 0x6E808080 };

static SDL_AtomicInt wanted_rate;
static char text[LINES][LONGEST];
static TimingSeen seen;

void rate_display_wants(int rate)
{
    SDL_SetAtomicInt(&wanted_rate, rate);
}

static float wanted(void)
{
    return (float)SDL_max(SDL_GetAtomicInt(&wanted_rate), 1);
}

static Verdict judge(float rate)
{
    return rate >= 0.97f * wanted() ? ON_TIME : rate >= 0.75f * wanted() ? LATE : FAR_TOO_LATE;
}

/* A frame that comes a little late is made up for by the next one. */
static Verdict judge_time(float took)
{
    return took < 1.3f * 1000 / wanted() ? ON_TIME : took < 2.2f * 1000 / wanted() ? LATE : FAR_TOO_LATE;
}

static const char *times(int value, const char *off)
{
    static char name[2][8];
    static int next;

    next = !next;
    SDL_snprintf(name[next], sizeof name[next], "%dx", value);
    return value > 1 ? name[next] : off;
}

static const char *card_name(void)
{
    static char name[LONGEST];
    SDL_GPUDevice *device = gpu_device();

    if (!name[0] && device)
        SDL_strlcpy(name, SDL_GetStringProperty(SDL_GetGPUDeviceProperties(device), SDL_PROP_GPU_DEVICE_NAME_STRING, SDL_GetGPUDeviceDriver(device)),
                    sizeof name);
    return name;
}

static void write_numbers(Language language)
{
    const char *const off = menu_text(T_OFF, language);
    const int scale = gpu_picture_scale();

    SDL_snprintf(text[LINE_NUMBER], LONGEST, "%.0f", (double)seen.rate);
    SDL_strlcpy(text[LINE_UNIT], "FPS", LONGEST);
    SDL_snprintf(text[LINE_MEAN], LONGEST, "%.1f ms", (double)seen.mean);
    if (seen.low > 0)
        SDL_snprintf(text[LINE_FRAMES], LONGEST, "1%% low %.0f   max %.1f ms", (double)seen.low, (double)seen.longest);
    else
        SDL_snprintf(text[LINE_FRAMES], LONGEST, "max %.1f ms", (double)seen.longest);
    SDL_snprintf(text[LINE_WORK], LONGEST, "CPU %.1f ms   GPU wait %.1f ms", (double)(seen.drawing - seen.waiting), (double)seen.waiting);
    SDL_snprintf(text[LINE_PICTURE], LONGEST, "%d x %d   AA %s   AF %s", 640 * scale, 480 * scale, times(setting(SETTING_ANTI_ALIASING), off),
                 times(setting(SETTING_ANISOTROPY), off));
    SDL_strlcpy(text[LINE_CARD], card_name(), LONGEST);
}

static void paint_graph(const SkipAddresses *game, uint32_t painter, int left, int bar)
{
    /* In time a bar is as high as the line, and three times that fill the graph. */
    const float high = (float)GRAPH_HEIGHT / 3 * wanted() / 1000;
    const int bottom = EDGE + GRAPH_TOP + GRAPH_HEIGHT;

    for (int i = 0; i < TIMING_SLICES; i++) {
        const int height = SDL_clamp((int)(seen.slices[i] * high + 0.5f), 1, GRAPH_HEIGHT);

        if (seen.slices[i] > 0)
            screen_fill(game, painter, left + bar * i, bottom - height, bar - 1, height, 0x80000000u | colors[judge_time(seen.slices[i])]);
    }
    screen_fill(game, painter, left, bottom - GRAPH_HEIGHT / 3, bar * TIMING_SLICES - 1, 1, TARGET);
}

static void paint_box(const SkipAddresses *game, uint32_t painter, int left, int width, int height)
{
    screen_fill(game, painter, left, EDGE, width, height, GROUND);
    screen_fill(game, painter, left, EDGE, width, 1, FRAME);
    screen_fill(game, painter, left, EDGE + height - 1, width, 1, FRAME);
    screen_fill(game, painter, left, EDGE, 1, height, FRAME);
    screen_fill(game, painter, left + width - 1, EDGE, 1, height, FRAME);
}

void rate_display_paint(const SkipAddresses *game, uint32_t painter)
{
    static Uint64 slice, written;
    const RateDisplay display = (RateDisplay)setting(SETTING_RATE_DISPLAY);
    const Uint64 now = SDL_GetTicks();
    const bool details = display == RATE_DETAILS;
    const struct Layout *layout = gpu_picture_scale() > 1 ? &sharp : &coarse;
    const int left = EDGE - widescreen_beside(), inside = details ? left + PAD : left, width = layout->bar * TIMING_SLICES + 2 * PAD;
    int x;

    if (display == RATE_HIDDEN || !screen_text_ready(game, painter))
        return;
    if (now / 62 != slice) {
        slice = now / 62;
        timing_look(&seen);
    }
    /* Numbers that change with every frame cannot be read. */
    if (now - written >= 500) {
        written = now;
        write_numbers(console_language_of(MEM8(game->language)));
    }
    if (seen.rate <= 0)
        return;
    if (details)
        paint_box(game, painter, left, width, TEXT_TOP + (LINES - LINE_FRAMES) * layout->step + 5);
    screen_text(game, painter, text[LINE_NUMBER], inside, EDGE + (details ? 4 : 0), big, colors[judge(seen.rate)], !details);
    x = inside + screen_text_width(painter, big) + 5;
    screen_text(game, painter, text[LINE_UNIT], x, EDGE + (details ? 12 : 8), usual, SCREEN_WHITE, !details);
    if (!details)
        return;
    screen_text(game, painter, text[LINE_MEAN], left + width - PAD - 74, EDGE + 12, usual, LILAC, false);
    paint_graph(game, painter, inside, layout->bar);
    for (int i = LINE_FRAMES; i < LINES; i++)
        screen_text(game, painter, text[i], inside, EDGE + TEXT_TOP + (i - LINE_FRAMES) * layout->step, layout->letters,
                 i == LINE_FRAMES ? SCREEN_WHITE : LILAC, false);
}
