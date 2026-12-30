#include "skip.h"

#include <stdio.h>
#include <stdlib.h>

#include <SDL3/SDL.h>
#include <xbox/xboxrecomp.h>

#include "console.h"
#include "controls.h"
#include "engine.h"
#include "gpu/gpu.h"
#include "library_host.h"
#include "measure.h"
#include "menu_texts.h"
#include "recomp_types.h"
#include "settings.h"

/* docs/game-notes/program.md#films, docs/game-notes/levels.md#scenes, docs/game-notes/menus.md#text-on-the-screen */
enum {
    FILM_ENGINE = 0x78, FILM_STATE = 0x8C, FILM_ENDS_BY_ITSELF = 0x90, ENGINE_STOP = 0xBC,
    PLAYS = 2, ENDS = 3,
    PAINTER_BOX = 0x3DC, PAINTER_MEASURE = 0x120,
    FONTS = 0x01000028, FONT = 0x07000001, CENTRED = 4,
    SCREEN = 640, LINE_Y = 426, LINE_HEIGHT = 40, BAR_Y = 463, BAR_HEIGHT = 3, LETTERS = 64,
    /* What a line that waits for A says itself, and where: right, at the end of the box. */
    PRESS_A = 0x28000166, PRESS_RIGHT = 540, PRESS_BOTTOM = 411
};

/* Milliseconds. A scene that has not ended by GIVE_UP waits for something that time alone does not bring. */
enum { HOLD = 1000, BACK = 250, LATER = 700, SILENCE = 3000, SHOWN = 3000, FADE = 250, GIVE_UP = 30000 };

static const SkipAddresses *known;
static SDL_AtomicInt offered, running, talking, filming;
static uint32_t frame, film, film_frame;
static bool chosen, only_line;
static Uint64 since, shown_from, shown_until;
/* How much of the time to hold is over, 0 to 1. */
static float held;

bool skip_offered(void)
{
    return SDL_GetAtomicInt(&offered);
}

bool skip_talks(void)
{
    return SDL_GetAtomicInt(&talking);
}

bool skip_film_runs(void)
{
    return SDL_GetAtomicInt(&filming);
}

bool skip_running(void)
{
    return SDL_GetAtomicInt(&running);
}

/* HT_SKIP=1 skips everything that can be skipped, by itself. */
static bool by_itself(void)
{
    static int wanted = -1;

    if (wanted < 0)
        wanted = getenv("HT_SKIP") != NULL || measure_runs();
    return wanted;
}

/* What was said last would be heard in the game, or together with the next line. */
static void hush(void)
{
    engine_call(known->hush, MEM32(known->sound), 1, (const uint32_t[1]){ 1 });
}

static void run(GpuCurtain curtain)
{
    SDL_SetAtomicInt(&running, curtain != GPU_DRAWS);
    gpu_set_curtain(curtain);
}

void skip_line_begins(void)
{
    if (!skip_running())
        return;
    hush();
    run(GPU_DRAWS);
}

/* One press shows the whole line, the next one goes on. */
static void talk(Uint64 now, Uint64 *runs_since)
{
    if (!by_itself() && !controls_line_skipped() && (!controls_line_next() || dialog_complete(&known->dialog)))
        return;
    hush();
    *runs_since = now;
    only_line = true;
    run(GPU_STANDS);
}

void skip_frame(const SkipAddresses *game)
{
    static uint32_t what, lines;
    static bool let_go, given_up;
    static Uint64 runs_since, before;
    const Uint64 now = SDL_GetTicks();
    const bool in_film = film && frame - film_frame < 2, in_scene = MEM32(game->scenes) != 0;
    const uint32_t found = in_film ? film : in_scene;
    const float step = (float)(now - before);
    bool presses;

    known = game;
    before = now;
    SDL_SetAtomicInt(&filming, in_film);
    frame++;
    if (skip_running()) {
        /* What happens between two lines is not skipped with the first one. */
        const bool line_over = only_line && !dialog_open(&game->dialog);

        if (in_scene && !line_over && now - runs_since < GIVE_UP)
            return;
        given_up = in_scene && !line_over;
        if (!line_over)
            fprintf(stderr, "[SKIP] the scene %s after %u ms\n", in_scene ? "goes on" : "is over", (unsigned)(now - runs_since));
        run(GPU_DRAWS);
        hush();
    }
    if (!found)
        given_up = false;
    if (!found || given_up || controls_in_menu() || !setting(SETTING_SKIP_SCENES)) {
        SDL_SetAtomicInt(&offered, false);
        SDL_SetAtomicInt(&talking, false);
        what = 0;
        held = 0;
        return;
    }
    if (what != found) {
        what = found;
        /* A scene can begin while the picture of loading still goes away. */
        since = now + LATER;
        /* In a talk it would only flash up before the first line. */
        shown_from = in_film ? since : since + SILENCE;
        shown_until = shown_from + SHOWN;
        held = 0;
        let_go = chosen = false;
        lines = dialog_lines();
    }
    if (in_scene && dialog_open(&game->dialog)) {
        SDL_SetAtomicInt(&offered, false);
        SDL_SetAtomicInt(&talking, true);
        /* Nothing is announced any more once somebody talks. */
        lines = dialog_lines() - 1;
        shown_until = 0;
        since = now + LATER;
        held = 0;
        let_go = false;
        talk(now, &runs_since);
        return;
    }
    SDL_SetAtomicInt(&offered, true);
    SDL_SetAtomicInt(&talking, false);
    /* Whoever glides into a scene with A held does not want to skip it. */
    presses = controls_skip_held();
    let_go |= !presses;
    presses = presses && let_go && now >= since;
    held = SDL_clamp(held + (presses ? step / HOLD : -step / BACK), 0.0f, 1.0f);
    if (held > 0 || (controls_touched() && lines == dialog_lines())) {
        const Uint64 at_once = SDL_max(now, since);

        shown_from = SDL_min(shown_from, at_once);
        shown_until = at_once + (held > 0 ? (Uint64)FADE : (Uint64)SHOWN);
    }
    if (held < 1 && !(by_itself() && now >= since))
        return;
    held = 0;
    if (in_film) {
        chosen = true;
    } else {
        runs_since = now;
        only_line = false;
        run(GPU_DARK);
    }
}

void skip_film(void)
{
    if (MEM32(g_ecx + FILM_STATE) != PLAYS || MEM32(g_ecx + FILM_ENDS_BY_ITSELF))
        return;
    film = g_ecx;
    film_frame = frame;
    if (!chosen)
        return;
    chosen = false;
    engine_call_own(ENGINE_STOP, MEM32(film + FILM_ENGINE), 0, NULL);
    MEM32(film + FILM_STATE) = ENDS;
    /* The next one is asked for anew, also when the same object plays it. */
    film = 0;
}

/* The line, two words for its size and four for a rectangle. */
static struct { uint32_t line, size, box; } texts;

static bool prepare(void)
{
    if (!texts.line) {
        texts.line = xbox_HeapAlloc(LETTERS * 2 + 32, 16);
        texts.size = texts.line + LETTERS * 2;
        texts.box = texts.size + 16;
    }
    return texts.line != 0;
}

static bool prepare_line(Language language)
{
    static int written = -1;
    const char *text = menu_text(T_HOLD_TO_SKIP, language);
    uint32_t length = 0;

    if (!prepare())
        return false;
    if (written == (int)language)
        return true;
    for (uint32_t character; length < LETTERS - 1 && (character = SDL_StepUTF8(&text, NULL)); length++)
        MEM16(texts.line + 2 * length) = (uint16_t)character;
    MEM16(texts.line + 2 * length) = 0;
    written = (int)language;
    return true;
}

/* The colours of rectangles have red in the low byte. */
static void fill(const SkipAddresses *game, uint32_t painter, int x, int y, int w, int h, uint32_t color)
{
    const uint32_t box[4] = { (uint32_t)x, (uint32_t)y, (uint32_t)w, (uint32_t)h };

    for (uint32_t i = 0; i < 4; i++)
        MEM32(texts.box + 4 * i) = box[i];
    if (w > 0)
        engine_call(game->fill, painter, 2, (const uint32_t[2]){ texts.box, color });
}

/* Lines of scenes take no button in the original and say nothing about one. */
static void paint_press(const SkipAddresses *game, uint32_t painter, uint32_t one)
{
    const uint32_t line = engine_call(game->text, game->texts, 3, (const uint32_t[3]){ PRESS_A, 0, 0 });

    if (!line || !prepare())
        return;
    engine_call(game->style, painter, 5, (const uint32_t[5]){ FONTS, FONT, 0x80326480, one, 0 });
    engine_call_own(PAINTER_MEASURE, painter, 3, (const uint32_t[3]){ texts.size, line, one });
    MEM32(painter + PAINTER_BOX) = PRESS_RIGHT - MEM32(texts.size);
    MEM32(painter + PAINTER_BOX + 4) = PRESS_BOTTOM - MEM32(texts.size + 4);
    engine_call(game->write, painter, 1, &line);
}

void skip_paint(const SkipAddresses *game)
{
    /* The last one is the line, the others are its dark edge: a film can be white. */
    static const int edge[][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 }, { 1, 1 }, { 0, 0 } };
    const uint32_t one = (union { float f; uint32_t u; }){ 1 }.u, painter = g_ecx;
    const Uint64 now = SDL_GetTicks();
    uint32_t strength;

    library_original(game->paint);
    if (skip_talks() && !skip_running() && dialog_open(&game->dialog) && MEM32(game->fonts))
        paint_press(game, painter, one);
    if (!skip_offered() || skip_running() || now < shown_from || now >= shown_until || !MEM32(game->fonts)
        || !prepare_line(console_language_of(MEM8(game->language))))
        return;
    strength = held > 0 ? 0x80 : (uint32_t)(0x80 * SDL_min(SDL_min(now - shown_from, shown_until - now), FADE) / FADE);
    for (size_t i = 0; i < SDL_arraysize(edge); i++) {
        const uint32_t color = strength << 24 | (i + 1 < SDL_arraysize(edge) ? 0 : 0x808080);

        engine_call(game->style, painter, 5, (const uint32_t[5]){ FONTS, FONT, color, one, CENTRED });
        MEM32(painter + PAINTER_BOX) = (uint32_t)edge[i][0];
        MEM32(painter + PAINTER_BOX + 4) = (uint32_t)(LINE_Y + edge[i][1]);
        MEM32(painter + PAINTER_BOX + 8) = SCREEN;
        MEM32(painter + PAINTER_BOX + 12) = LINE_HEIGHT;
        engine_call(game->write, painter, 1, &texts.line);
    }
    /* While it is held, a bar grows below it from the first letter to the last, and shrinks when it is let go. */
    if (held > 0) {
        int whole, x;

        engine_call_own(PAINTER_MEASURE, painter, 3, (const uint32_t[3]){ texts.size, texts.line, one });
        whole = (int)MEM32(texts.size);
        x = (SCREEN - whole) / 2;
        fill(game, painter, x - 1, BAR_Y - 1, whole + 2, BAR_HEIGHT + 2, 0x70000000);
        fill(game, painter, x, BAR_Y, whole, BAR_HEIGHT, 0x60303030);
        fill(game, painter, x, BAR_Y, (int)((float)whole * held + 0.5f), BAR_HEIGHT, 0x801E6680);
    }
}
