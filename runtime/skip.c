#include "skip.h"

#include <stdio.h>
#include <stdlib.h>

#include <SDL3/SDL.h>
#include <xbox/xboxrecomp.h>

#include "console.h"
#include "controls.h"
#include "disc.h"
#include "engine.h"
#include "frame_rate.h"
#include "library_host.h"
#include "measure.h"
#include "menu_texts.h"
#include "recomp_types.h"
#include "settings.h"
#include "widescreen.h"

/* docs/game-notes/program.md#films, docs/game-notes/levels.md#scenes, docs/game-notes/menus.md#text-on-the-screen */
enum {
    FILM_ENGINE = 0x78, FILM_STATE = 0x8C, FILM_ENDS_BY_ITSELF = 0x90, ENGINE_STOP = 0xBC,
    PLAYS = 2, ENDS = 3,
    VIEW_FADE = 0x270, PAINTER_BOX = 0x3DC, PAINTER_MEASURE = 0x120,
    FONTS = 0x01000028, FONT = 0x07000001,
    SCREEN = 640, SCREEN_HEIGHT = 480, EDGE = 16, LINE_Y = 426, LINE_HEIGHT = 40, BAR_Y = 463, BAR_HEIGHT = 3, LETTERS = 64, LEFT = 0,
    /* What a line that waits for A says itself, and where: right, at the end of the box. */
    PRESS_A = 0x28000166, PRESS_RIGHT = 540, PRESS_BOTTOM = 411,
    /* In a level the scroll that offers help can lie there, unless the picture is wide enough. */
    PRESS_BESIDE_SCROLL = 494, SCROLL_GOES = 60
};

/* Milliseconds. What also goes on to the next line has to be held for longer. A scene that has not ended by GIVE_UP waits for
 * something that time alone does not bring. */
enum { HOLD = 700, HOLD_LINE = 1000, TAP = 200, BACK = 250, LATER = 700, SHOWN = 3000, FADE = 250, DARKENS = 150, LOADS = 5000, GIVE_UP = 30000 };

/* Frames a second while a scene runs unseen, the fewest the engine was made for. */
enum { UNSEEN_RATE = 15 };

static const SkipAddresses *known;
static SDL_AtomicInt offered, running, filming;
static SDL_AtomicU32 ran_until;
static uint32_t frame, film, film_frame;
static bool chosen, talks, only_line, unseen, loads;
static Uint64 since, shown_from, shown_until, runs_since;
/* When the picture began to go dark before a scene is skipped, and to come back after it. 0 for neither. */
static Uint64 dark_from, light_from;
static bool is_dark;
/* How much of the time to hold is over, 0 to 1. */
static float held;

bool skip_offered(void)
{
    return SDL_GetAtomicInt(&offered);
}

bool skip_film_runs(void)
{
    return SDL_GetAtomicInt(&filming);
}

bool skip_running(void)
{
    return SDL_GetAtomicInt(&running);
}

float skip_step(void)
{
    return loads ? 1.0f / FRAME_RATE_UNLIMITED : 1.0f / UNSEEN_RATE;
}

bool skip_ran(void)
{
    enum { MOMENT = 1000 };

    return skip_running() || (SDL_GetAtomicU32(&ran_until) && (Uint32)SDL_GetTicks() - SDL_GetAtomicU32(&ran_until) < MOMENT);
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

/* The picture that is in the window stays there meanwhile. */
static void run(bool to_next_line)
{
    hush();
    unseen = true;
    runs_since = SDL_GetTicks();
    only_line = to_next_line;
    SDL_SetAtomicInt(&running, true);
}

static void stop(void)
{
    hush();
    SDL_SetAtomicU32(&ran_until, (Uint32)SDL_GetTicks());
    SDL_SetAtomicInt(&running, false);
    unseen = false;
}

void skip_line_begins(void)
{
    if (skip_running() && only_line)
        stop();
}

/* The game's own fades take a step with each frame that is drawn, and it waits for their end. */
static void fades_go_on(void)
{
    enum { MOST = 240 };
    const int rate = setting(SETTING_FRAME_RATE) ? setting(SETTING_FRAME_RATE) : disc->refresh;

    for (size_t i = 0; i < SDL_arraysize(known->views); i++)
        for (int step = 0; MEM32(known->views[i]) && step < SDL_min(rate, MOST); step += UNSEEN_RATE)
            engine_call(known->fades, MEM32(known->views[i]) + VIEW_FADE, 0, NULL);
}

void skip_draw(uint32_t original)
{
    if (!unseen) {
        library_original(original);
        return;
    }
    if (!loads)
        fades_go_on();
    g_esp += 4;
}

void skip_hand_over(uint32_t original)
{
    if (unseen)
        g_esp += 4;
    else
        library_original(original);
}

/* docs/game-notes/program.md#orders-to-the-engine: orders that find no room are lost, and the game would wait for good for what
 * they should have loaded. So they are taken in each frame, and the scene nearly stands still until all is loaded. */
static void keep_loading(Uint64 now)
{
    enum { TAKEN_AT = 0x758 };

    MEM32(MEM32(known->sound) + TAKEN_AT) = 0;
    loads = now - runs_since < LOADS && engine_call(known->loading, known->archives, 0, NULL);
}

/* Some talks in a level are no scene for the game: the world goes on, but nobody can be moved until the last line is over. */
static bool in_talk(Uint64 now)
{
    enum { BETWEEN_LINES = 3000 };
    static Uint64 said;

    if (controls_playing() || dialog_answers() || MEM32(known->scenes))
        said = 0;
    else if (dialog_open(&known->dialog))
        said = now;
    return said && now - said < BETWEEN_LINES;
}

/* True as long as nothing else is to be done, while the picture goes dark. */
static bool leaves(Uint64 now, bool in_scene)
{
    if (!dark_from)
        return false;
    if (in_scene && !is_dark && now - dark_from < 4 * DARKENS)
        return true;
    dark_from = 0;
    if (in_scene)
        run(false);
    else
        light_from = now;
    return in_scene;
}

void skip_frame(const SkipAddresses *game)
{
    static uint32_t what;
    static bool let_go, a_let_go, key_let_go, given_up;
    static Uint64 before, down_since, held_since;
    const Uint64 now = SDL_GetTicks();
    const bool in_film = film && frame - film_frame < 2;
    const float step = (float)(now - before);
    bool in_scene;
    uint32_t found;
    bool presses, skips, a, key, tapped;

    known = game;
    before = now;
    SDL_SetAtomicInt(&filming, in_film);
    dialog_look(&game->dialog);
    in_scene = MEM32(game->scenes) || in_talk(now);
    found = in_film ? film : in_scene;
    talks = in_scene && dialog_open(&game->dialog);
    frame++;
    if (skip_running()) {
        /* What happens between two lines is not skipped with the first one. */
        const bool line_over = only_line && !talks, asks = dialog_answers();

        unseen = in_scene && !line_over && !asks && now - runs_since < GIVE_UP;
        if (unseen) {
            keep_loading(now);
            return;
        }
        given_up = in_scene && !line_over && !asks;
        if (!only_line) {
            fprintf(stderr, "[SKIP] the scene %s after %u ms\n", !in_scene ? "is over" : asks ? "asks something" : "goes on",
                    (unsigned)(now - runs_since));
            light_from = is_dark ? now : 0;
        }
        stop();
    }
    if (leaves(now, in_scene))
        return;
    if (!found)
        given_up = false;
    if (!found || given_up || controls_in_menu() || dialog_answers() || !setting(SETTING_SKIP_SCENES)) {
        SDL_SetAtomicInt(&offered, false);
        what = 0;
        held = 0;
        return;
    }
    if (what != found) {
        what = found;
        /* A scene can begin while the picture of loading still goes away. */
        since = shown_from = now + LATER;
        shown_until = shown_from + SHOWN;
        held = 0;
        down_since = 0;
        let_go = a_let_go = key_let_go = chosen = false;
    }
    SDL_SetAtomicInt(&offered, true);
    /* Whoever glides into a scene with a button held does not want to skip it. While somebody talks A only goes on, as there is B
     * beside it. The keys do both. */
    skips = controls_skip_held();
    a = controls_a_held();
    key = controls_line_key_held();
    let_go |= !skips;
    a_let_go = !talks && (a_let_go || !a);
    key_let_go |= !key;
    presses = now >= since && ((skips && let_go) || (a && a_let_go) || (key && key_let_go));
    held_since = !presses ? 0 : held_since ? held_since : now;
    tapped = !skips && down_since && now - down_since < TAP;
    down_since = !skips || !let_go ? 0 : down_since ? down_since : now;
    /* One press of A shows the whole line, the next one goes on. */
    if (talks && !by_itself() && (tapped || (controls_line_next() && !dialog_complete(&game->dialog)))) {
        held = 0;
        run(true);
        return;
    }
    /* A short press does not make the line flash up. */
    if (!presses || now - held_since >= TAP)
        held = SDL_clamp(held + (presses ? step / (float)((skips ? HOLD : HOLD_LINE) - TAP) : -step / BACK), 0.0f, 1.0f);
    if (held > 0 || (controls_touched() && !talks)) {
        const Uint64 at_once = SDL_max(now, since);

        shown_from = SDL_min(shown_from, at_once);
        shown_until = at_once + (held > 0 ? (Uint64)FADE : (Uint64)SHOWN);
    }
    if (held < 1 && !(by_itself() && now >= since))
        return;
    held = 0;
    controls_mute();
    if (in_film) {
        chosen = true;
    } else if (by_itself()) {
        run(false);
    } else {
        SDL_SetAtomicInt(&offered, false);
        dark_from = now;
        is_dark = false;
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
    MEM32(painter + PAINTER_BOX) = (MEM32(game->scenes) || widescreen_beside() > SCROLL_GOES ? PRESS_RIGHT : PRESS_BESIDE_SCROLL)
                                   - MEM32(texts.size);
    MEM32(painter + PAINTER_BOX + 4) = PRESS_BOTTOM - MEM32(texts.size + 4);
    engine_call(game->write, painter, 1, &line);
}

static void paint_dark(const SkipAddresses *game, uint32_t painter, Uint64 now)
{
    float dark = dark_from ? (float)(now - dark_from) / DARKENS : 1 - (float)(now - light_from) / FADE;

    if ((!dark_from && !light_from) || MEM32(painter) != game->painter || !prepare())
        return;
    dark = SDL_clamp(dark, 0.0f, 1.0f);
    is_dark = dark >= 1;
    if (dark > 0)
        fill(game, painter, 0, 0, SCREEN, SCREEN_HEIGHT, (uint32_t)(0x80 * dark) << 24);
    else
        light_from = 0;
}

void skip_paint(const SkipAddresses *game)
{
    /* The last one is the line, the others are its dark edge: a film can be white. */
    static const int edge[][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 }, { 1, 1 }, { 0, 0 } };
    const uint32_t one = (union { float f; uint32_t u; }){ 1 }.u, painter = g_ecx;
    const Uint64 now = SDL_GetTicks();
    uint32_t strength;
    int whole, x;

    library_original(game->paint);
    if (talks && skip_offered() && dialog_open(&game->dialog) && MEM32(game->fonts))
        paint_press(game, painter, one);
    paint_dark(game, painter, now);
    if (!skip_offered() || skip_running() || now < shown_from || now >= shown_until || !MEM32(game->fonts)
        || !prepare_line(console_language_of(MEM8(game->language))))
        return;
    engine_call(game->style, painter, 5, (const uint32_t[5]){ FONTS, FONT, 0x80808080, one, LEFT });
    engine_call_own(PAINTER_MEASURE, painter, 3, (const uint32_t[3]){ texts.size, texts.line, one });
    whole = (int)MEM32(texts.size);
    /* A film is 4:3 in every window. */
    x = SCREEN + (skip_film_runs() ? 0 : widescreen_beside()) - EDGE - whole;
    strength = held > 0 ? 0x80 : (uint32_t)(0x80 * SDL_min(SDL_min(now - shown_from, shown_until - now), FADE) / FADE);
    for (size_t i = 0; i < SDL_arraysize(edge); i++) {
        const uint32_t color = strength << 24 | (i + 1 < SDL_arraysize(edge) ? 0 : 0x808080);

        engine_call(game->style, painter, 5, (const uint32_t[5]){ FONTS, FONT, color, one, LEFT });
        MEM32(painter + PAINTER_BOX) = (uint32_t)(x + edge[i][0]);
        MEM32(painter + PAINTER_BOX + 4) = (uint32_t)(LINE_Y + edge[i][1]);
        MEM32(painter + PAINTER_BOX + 8) = SCREEN;
        MEM32(painter + PAINTER_BOX + 12) = LINE_HEIGHT;
        engine_call(game->write, painter, 1, &texts.line);
    }
    /* While it is held, a bar grows below it from the first letter to the last, and shrinks when it is let go. */
    if (held > 0) {
        fill(game, painter, x - 1, BAR_Y - 1, whole + 2, BAR_HEIGHT + 2, 0x70000000);
        fill(game, painter, x, BAR_Y, whole, BAR_HEIGHT, 0x60303030);
        fill(game, painter, x, BAR_Y, (int)((float)whole * held + 0.5f), BAR_HEIGHT, 0x801E6680);
    }
}
