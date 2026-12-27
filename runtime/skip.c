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
#include "menu_texts.h"
#include "recomp_types.h"
#include "settings.h"

/* docs/game-notes/program.md#films, docs/game-notes/levels.md#scenes */
enum {
    FILM_ENGINE = 0x78, FILM_STATE = 0x8C, FILM_ENDS_BY_ITSELF = 0x90, ENGINE_STOP = 0xBC,
    PLAYS = 2, ENDS = 3,
    PAINTER_BOX = 0x3DC, FONTS = 0x01000028, FONT = 0x07000001, CENTRED = 4,
    LINE_X = 0, LINE_Y = 432, LINE_WIDTH = 640, LINE_HEIGHT = 40, LETTERS = 64
};

/* Milliseconds. A scene that has not ended by GIVE_UP waits for something that time alone does not bring. */
enum { HOLD = 1000, LATER = 700, SHOWN = 3000, FADE = 250, GIVE_UP = 30000 };

static SDL_AtomicInt offered, running;
static uint32_t frame, film, film_frame;
static bool chosen;
static Uint64 since, shown_until;

bool skip_offered(void)
{
    return SDL_GetAtomicInt(&offered);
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
        wanted = getenv("HT_SKIP") != NULL;
    return wanted && SDL_GetTicks() > since;
}

static void run(bool on)
{
    SDL_SetAtomicInt(&running, on);
    gpu_set_dark(on);
}

void skip_frame(const SkipAddresses *game)
{
    static uint32_t what;
    static bool let_go, given_up;
    static Uint64 held_since, runs_since;
    const Uint64 now = SDL_GetTicks();
    const bool in_film = film && frame - film_frame < 2, in_scene = MEM32(game->scenes) != 0;
    const uint32_t found = in_film ? film : in_scene;

    frame++;
    if (skip_running()) {
        if (in_scene && now - runs_since < GIVE_UP)
            return;
        given_up = in_scene;
        fprintf(stderr, "[SKIP] the scene %s after %u ms\n", in_scene ? "goes on" : "is over", (unsigned)(now - runs_since));
        run(false);
        /* What was said last would be heard in the game. */
        engine_call(game->hush, MEM32(game->sound), 1, (const uint32_t[1]){ 1 });
    }
    if (!found)
        given_up = false;
    if (!found || given_up || controls_in_menu() || !setting(SETTING_SKIP_SCENES)) {
        SDL_SetAtomicInt(&offered, false);
        what = 0;
        return;
    }
    if (what != found) {
        what = found;
        /* A scene can begin while the picture of loading still goes away. */
        since = now + LATER;
        shown_until = since + SHOWN;
        held_since = 0;
        let_go = chosen = false;
    }
    SDL_SetAtomicInt(&offered, true);
    /* Whoever glides into a scene with A held does not want to skip it. */
    if (!controls_skip_held()) {
        let_go = true;
        held_since = 0;
    } else if (let_go && !held_since) {
        held_since = now;
    }
    if (controls_touched() || held_since)
        shown_until = SDL_max(now, since) + SHOWN;
    if (!by_itself() && (!held_since || now - held_since < HOLD))
        return;
    if (in_film) {
        chosen = true;
    } else {
        runs_since = now;
        run(true);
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

static uint32_t line(Language language)
{
    static uint32_t place;
    static int written = -1;
    const char *text = menu_text(T_HOLD_TO_SKIP, language);
    uint32_t length = 0;

    if (!place && !(place = xbox_HeapAlloc(LETTERS * 2, 16)))
        return 0;
    if (written != (int)language) {
        for (uint32_t character; length < LETTERS - 1 && (character = SDL_StepUTF8(&text, NULL)); length++)
            MEM16(place + 2 * length) = (uint16_t)character;
        MEM16(place + 2 * length) = 0;
        written = (int)language;
    }
    return place;
}

void skip_paint(const SkipAddresses *game)
{
    /* The last one is the line, the others are its dark edge: a film can be white. */
    static const int edge[][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 }, { 1, 1 }, { 0, 0 } };
    const uint32_t painter = g_ecx;
    const Uint64 now = SDL_GetTicks();
    uint32_t text, strength;

    library_original(game->paint);
    if (!skip_offered() || skip_running() || now < since || now >= shown_until || !MEM32(game->fonts))
        return;
    text = line(console_language_of(MEM8(game->language)));
    if (!text)
        return;
    strength = (uint32_t)(0x80 * SDL_min(SDL_min(now - since, shown_until - now), FADE) / FADE);
    for (size_t i = 0; i < SDL_arraysize(edge); i++) {
        const uint32_t color = strength << 24 | (i + 1 < SDL_arraysize(edge) ? 0 : 0x808080);

        engine_call(game->style, painter, 5, (const uint32_t[5]){ FONTS, FONT, color, 0x3F800000, CENTRED });
        MEM32(painter + PAINTER_BOX) = (uint32_t)(LINE_X + edge[i][0]);
        MEM32(painter + PAINTER_BOX + 4) = (uint32_t)(LINE_Y + edge[i][1]);
        MEM32(painter + PAINTER_BOX + 8) = LINE_WIDTH;
        MEM32(painter + PAINTER_BOX + 12) = LINE_HEIGHT;
        engine_call(game->write, painter, 1, &text);
    }
}
