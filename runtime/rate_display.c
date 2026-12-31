#include "rate_display.h"

#include <SDL3/SDL.h>
#include <xbox/xboxrecomp.h>

#include "console.h"
#include "engine.h"
#include "gpu/gpu.h"
#include "gpu/timing.h"
#include "menu_texts.h"
#include "recomp_types.h"
#include "settings.h"
#include "widescreen.h"

/* docs/game-notes/menus.md#text-on-the-screen, in the game's 640 by 480 */
enum {
    PAINTER_BOX = 0x3DC, PAINTER_MEASURE = 0x120, FONTS = 0x01000028, FONT = 0x07000001, LEFT = 0, CENTRED = 4,
    EDGE = 8, PAD = 9, GRAPH_HEIGHT = 34, GRAPH_TOP = 36, TEXT_TOP = GRAPH_TOP + GRAPH_HEIGHT + 5, LONGEST = 64
};
enum { LINE_NUMBER, LINE_UNIT, LINE_MEAN, LINE_FRAMES, LINE_WORK, LINE_PICTURE, LINE_CARD, LINES };
static const float big = 1.5f, usual = 1.0f;
/* Small letters cannot be read where a texel is a pixel. */
static const struct Layout { float letters; int step, bar; } sharp = { 0.62f, 13, 3 }, coarse = { 1.0f, 18, 4 };

typedef enum { ON_TIME, LATE, FAR_TOO_LATE } Verdict;
/* Red is in the lowest byte, and 0x80 is full. */
static const uint32_t colors[] = { 0x48803C, 0x206A80, 0x283080 };
enum { WHITE = 0x808080, LILAC = 0x805868, GROUND = 0x76241020, FRAME = 0x80804868, TARGET = 0x6E808080 };

static SDL_AtomicInt wanted_rate;
static uint32_t line, box;          /* in the game's memory */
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

static uint32_t bits(float number)
{
    return (union { float f; uint32_t u; }){ number }.u;
}

static bool can_write(const SkipAddresses *game, uint32_t painter)
{
    /* Others come here in the same frame, among them the one for the hologram above a shop pad. */
    if (!MEM32(game->fonts) || MEM32(painter) != game->painter)
        return false;
    if (!line) {
        line = xbox_HeapAlloc(LONGEST * 2 + 16, 16);
        box = line + LONGEST * 2;
    }
    return line != 0;
}

static void put_line(const char *what)
{
    uint32_t length = 0;

    for (uint32_t character; length < LONGEST - 1 && (character = SDL_StepUTF8(&what, NULL)); length++)
        MEM16(line + 2 * length) = (uint16_t)character;
    MEM16(line + 2 * length) = 0;
}

/* Without the box behind it, it gets a dark edge. */
static void write_as(const SkipAddresses *game, uint32_t painter, const char *what, int x, int y, float size, uint32_t color, bool bare,
                     uint32_t place, uint32_t strength)
{
    /* The last one is the line, the others are its dark edge. */
    static const int edge[][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 }, { 1, 1 }, { 0, 0 } };
    const size_t first = bare ? 0 : SDL_arraysize(edge) - 1;

    put_line(what);
    for (size_t i = first; i < SDL_arraysize(edge); i++) {
        const uint32_t ink = strength << 24 | (i + 1 < SDL_arraysize(edge) ? 0 : color);

        engine_call(game->style, painter, 5, (const uint32_t[5]){ FONTS, FONT, ink, bits(size), place });
        MEM32(painter + PAINTER_BOX) = (uint32_t)(x + edge[i][0]);
        MEM32(painter + PAINTER_BOX + 4) = (uint32_t)(y + edge[i][1]);
        MEM32(painter + PAINTER_BOX + 8) = 640;
        MEM32(painter + PAINTER_BOX + 12) = 40;
        engine_call(game->write, painter, 1, &line);
    }
}

static void write_at(const SkipAddresses *game, uint32_t painter, const char *what, int x, int y, float size, uint32_t color, bool bare)
{
    write_as(game, painter, what, x, y, size, color, bare, LEFT, 0x80);
}

void rate_display_say(const SkipAddresses *game, uint32_t painter, const char *what, int y, float size, int strength)
{
    if (can_write(game, painter))
        write_as(game, painter, what, 0, y, size, WHITE, true, CENTRED, (uint32_t)strength);
}

/* Of the line written last. */
static int width_of(uint32_t painter, float size)
{
    engine_call_own(PAINTER_MEASURE, painter, 3, (const uint32_t[3]){ box, line, bits(size) });
    return (int)MEM32(box);
}

void rate_display_write(const SkipAddresses *game, uint32_t painter, const char *what, int x, int y, float size, uint32_t color)
{
    if (can_write(game, painter))
        write_at(game, painter, what, x, y, size, color, true);
}

static void fill(const SkipAddresses *game, uint32_t painter, int x, int y, int w, int h, uint32_t color)
{
    const int area[4] = { x, y, w, h };

    for (uint32_t i = 0; i < 4; i++)
        MEM32(box + 4 * i) = (uint32_t)area[i];
    engine_call(game->fill, painter, 2, (const uint32_t[2]){ box, color });
}

void rate_display_fill(const SkipAddresses *game, uint32_t painter, int x, int y, int w, int h, uint32_t color)
{
    if (can_write(game, painter))
        fill(game, painter, x, y, w, h, color);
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
            fill(game, painter, left + bar * i, bottom - height, bar - 1, height, 0x80000000u | colors[judge_time(seen.slices[i])]);
    }
    fill(game, painter, left, bottom - GRAPH_HEIGHT / 3, bar * TIMING_SLICES - 1, 1, TARGET);
}

static void paint_box(const SkipAddresses *game, uint32_t painter, int left, int width, int height)
{
    fill(game, painter, left, EDGE, width, height, GROUND);
    fill(game, painter, left, EDGE, width, 1, FRAME);
    fill(game, painter, left, EDGE + height - 1, width, 1, FRAME);
    fill(game, painter, left, EDGE, 1, height, FRAME);
    fill(game, painter, left + width - 1, EDGE, 1, height, FRAME);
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

    if (display == RATE_HIDDEN || !can_write(game, painter))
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
    write_at(game, painter, text[LINE_NUMBER], inside, EDGE + (details ? 4 : 0), big, colors[judge(seen.rate)], !details);
    x = inside + width_of(painter, big) + 5;
    write_at(game, painter, text[LINE_UNIT], x, EDGE + (details ? 12 : 8), usual, WHITE, !details);
    if (!details)
        return;
    write_at(game, painter, text[LINE_MEAN], left + width - PAD - 74, EDGE + 12, usual, LILAC, false);
    paint_graph(game, painter, inside, layout->bar);
    for (int i = LINE_FRAMES; i < LINES; i++)
        write_at(game, painter, text[i], inside, EDGE + TEXT_TOP + (i - LINE_FRAMES) * layout->step, layout->letters,
                 i == LINE_FRAMES ? WHITE : LILAC, false);
}
