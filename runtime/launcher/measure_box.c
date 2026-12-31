#include "screens.h"

#include <math.h>
#include <string.h>

#include "../gpu/gpu.h"
#include "../menu_texts.h"
#include "../option_pages.h"
#include "../profiles.h"
#include "../settings.h"
#include "../style.h"
#include "work.h"

/* Shows the run on which this computer is measured, then asks for the style with the same moment in both beside each other. The pictures come from
 * the player's disc, so there are none to be shown before. */

static bool is_open, shows_result;
/* The game follows by itself, and nobody has pressed anything since the question was asked. */
static bool goes_on, alone;
static Uint64 asked_at;
static float line;
static SDL_Texture *views[2];
/* The film of the run (gpu_film()), which one it is and what is seen of it. */
enum { FILM_SIZE = 3 * GPU_FILM_W * GPU_FILM_H };
static struct { SDL_IOStream *file; SDL_Texture *picture; void *pixels; int number, frames, at; bool shown; Uint64 began; } film;

static void end_film(void)
{
    SDL_CloseIO(film.file);
    SDL_DestroyTexture(film.picture);
    SDL_free(film.pixels);
    SDL_zero(film);
}

bool measure_box_open(bool automatic)
{
    const SDL_DisplayMode *mode = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(ui_window()));

    if (!mode)
        return false;
    if (automatic && setting(SETTING_PROFILE) != PROFILE_AUTOMATIC)
        setting_change(SETTING_PROFILE, PROFILE_AUTOMATIC);
    work_measure_tidy();
    is_open = work_measure((int)lroundf((float)mode->w * mode->pixel_density), (int)lroundf((float)mode->h * mode->pixel_density),
                           ui_screen_rate());
    shows_result = false;
    return is_open;
}

bool measure_box_is_open(void)
{
    return is_open;
}

static void let_go(SDL_Texture **picture)
{
    SDL_DestroyTexture(*picture);
    *picture = NULL;
}

static SDL_Texture *read_picture(const char *path)
{
    SDL_Surface *picture = path[0] ? SDL_LoadBMP(path) : NULL;

    return picture ? ui_picture(picture) : NULL;
}

/* The one of ours that is worth showing: with little of everything where all of it was too much. */
static MeasuredLook ours(void)
{
    return work_measured()->found[LOOK_LITTLE].known ? LOOK_LITTLE : LOOK_AWAKENED;
}

void measure_box_goes_on(void)
{
    goes_on = true;
}

void measure_box_touched(void)
{
    alone = false;
}

static void close_box(void)
{
    work_measure_stop();
    end_film();
    work_measure_tidy();
    let_go(&views[0]);
    let_go(&views[1]);
    is_open = false;
    box_alone_over();
}

void measure_box_ended(void)
{
    const WorkMeasure *now = work_measured();

    if (!is_open)
        return;
    if (goes_on && !now->done) {
        setting_change(SETTING_STYLE_ASKED, 1);
        close_box();
        return;
    }
    shows_result = true;
    alone = goes_on;
    asked_at = SDL_GetTicks();
    line = 1;
    end_film();
    views[0] = read_picture(now->views[LOOK_PLAIN]);
    views[1] = read_picture(now->views[ours()]);
    work_measure_tidy();
    ui_new_page(0);
}

static const char *word(int number)
{
    return options_text(number, setting_language());
}

static const char *look_name(MeasuredLook look)
{
    return word(look == LOOK_PLAIN ? T_ORIGINAL : T_AWAKENED);
}

/* How far the white frame goes out around a picture. What stands below begins and ends with it. */
enum { FRAME = 14 };

/* While it runs */

/* A step in the words of the menus. The text of options_text() may be gone with the next one. */
static void name_step(int scale, int samples, char *text, size_t room)
{
    SDL_strlcpy(text, word(T_SIZE_1 + scale - 1), room);
    if (samples > 1) {
        SDL_strlcat(text, " + ", room);
        SDL_strlcat(text, word(samples == 8 ? T_TIMES_8 : samples == 4 ? T_TIMES_4 : T_TIMES_2), room);
    }
}

/* How many pictures it was says little, as there has to be room: it is said for how many it is fast enough. */
static void draw_trial(float x, float y, float w, const WorkTrial *trial, bool runs)
{
    char text[80];

    ui_part(trial->rate || runs ? KIT_DOT_ON : KIT_DOT_OFF, x + 14, y, 1.1f);
    name_step(trial->scale, trial->samples, text, sizeof text);
    ui_text_in(FONT_TEXT, x + 44, y, w * 0.55f, ALIGN_LEFT, runs ? INK_GOLD : trial->rate ? INK_WHITE : INK_FADED, text);
    SDL_snprintf(text, sizeof text, "%d %s", trial->rate, word(T_FPS));
    ui_text_in(FONT_TEXT, x + w, y, w * 0.32f, ALIGN_RIGHT, runs ? INK_GOLD : trial->rate ? INK_GREEN : INK_FADED,
               runs ? "..." : trial->rate ? text : tr(L_TOO_CLOSE));
}

static void draw_trials(float x, float y, float w)
{
    const WorkMeasure *now = work_measured();
    bool known = false;
    const float heading = box_next_line(&y, FONT_ROW, true);

    ui_part(now->look == LOOK_PLAIN ? KIT_EGG_WHOLE : KIT_EGG_OPEN, x + 34, heading - 6, 0.72f);
    ui_text(FONT_ROW, x + 84, heading, ALIGN_LEFT, INK_GOLD, look_name(now->look));
    y += box_gap() / 2;
    ui_line(x, y, x + w, y, 2, INK_FADED);
    y += box_gap() / 2;
    ui_text_in(FONT_SMALL, x + 44, box_next_line(&y, FONT_SMALL, false), w - 44, ALIGN_LEFT, INK_WHITE, word(T_RESOLUTION));
    for (int i = 0; i < now->count; i++) {
        const WorkTrial *trial = &now->trials[i];
        const bool runs = trial->scale == now->tries.scale && trial->samples == now->tries.samples;

        known |= runs;
        draw_trial(x, box_next_line(&y, FONT_TEXT, false), w, trial, runs);
    }
    if (now->tries.scale && !known)
        draw_trial(x, box_next_line(&y, FONT_TEXT, false), w, &now->tries, true);
}

/* The one before it is of no use any more, and they are large. */
static void open_film(void)
{
    static char path[1200];
    const WorkMeasure *now = work_measured();
    const int number = now->films;

    end_film();
    if (number > 1)
        SDL_RemovePath(path);
    SDL_strlcpy(path, now->film, sizeof path);
    film.number = number;
    film.frames = now->frames;
    film.file = now->frames > 0 ? SDL_IOFromFile(path, "rb") : NULL;
    film.pixels = film.file ? SDL_malloc(FILM_SIZE) : NULL;
    film.picture = film.pixels ? ui_film(GPU_FILM_W, GPU_FILM_H) : NULL;
    film.began = SDL_GetTicks();
}

/* Thirty a second, over and over, dark for a moment where it begins anew. Returns how light it is. */
static float next_frame(void)
{
    enum { DARK = 8 };
    const int at = (int)((SDL_GetTicks() - film.began) * 30 / 1000 % (Uint64)film.frames);

    if (at != film.at || !film.shown) {
        film.at = at;
        film.shown = SDL_SeekIO(film.file, (Sint64)at * FILM_SIZE, SDL_IO_SEEK_SET) >= 0 && SDL_ReadIO(film.file, film.pixels, FILM_SIZE) == FILM_SIZE;
        if (film.shown)
            ui_film_frame(film.picture, film.pixels, GPU_FILM_W);
    }
    return SDL_min(1.0f, (float)SDL_min(at + 1, film.frames - at) / DARK);
}

enum { RUN_W = 1560, RUN_H = 840, RUN_X = 60, RUN_Y = 96, RUN_PICTURE_W = 900, RUN_PICTURE_H = 506 };

int measure_box_film(void)
{
    const int before = film.at;
    float light;

    if (!is_open || shows_result || !film.picture)
        return -1;
    light = next_frame();
    if (film.at != before && !ui_again(film.picture, (STAGE_W - RUN_W) / 2 + RUN_X, (STAGE_H - RUN_H) / 2 + BOX_LOWER + RUN_Y, RUN_PICTURE_W,
                                       RUN_PICTURE_H, light))
        return -1;
    return 1 + (int)((1000 - (SDL_GetTicks() - film.began) * 30 % 1000) / 30);
}

static void draw_run(void)
{
    enum { W = RUN_W, H = RUN_H, X = RUN_X, Y = RUN_Y, PICTURE_W = RUN_PICTURE_W, PICTURE_H = RUN_PICTURE_H };
    enum { LEFT = X - FRAME, SIDE = X + PICTURE_W + FRAME + 46, BUTTON = 400 };
    const WorkMeasure *now = work_measured();
    const int looks = now->found[LOOK_LITTLE].known || now->look == LOOK_LITTLE ? 3 : 2;
    const float part = now->steps ? now->count / (float)SDL_max(now->steps, now->count + 1) : 0;
    float y = Y + PICTURE_H + FRAME;
    const float done = !now->films ? 0.06f : 0.10f + 0.84f * SDL_min((now->looks_done + part) / looks, 1.0f);

    if (now->films != film.number)
        open_film();
    box_alone_open(W, H, EDGE_GREEN, KIT_ICON_GRAPHICS, tr(L_MEASURING));
    ui_box(LEFT, Y - FRAME, PICTURE_W + 2 * FRAME, PICTURE_H + 2 * FRAME, EDGE_WHITE, 71);
    if (film.picture) {
        next_frame();
        ui_picture_draw(film.picture, X, Y, PICTURE_W, PICTURE_H, 0, 1);
        ui_keep();
    } else {
        ui_part(KIT_EGG_CRACKED, X + PICTURE_W / 2, Y + PICTURE_H / 2 - 40, 1.7f);
        ui_text(FONT_ROW, X + PICTURE_W / 2, Y + PICTURE_H / 2 + 80, ALIGN_MIDDLE, INK_WHITE, tr(L_LEVEL_COMES));
    }
    if (now->films)
        draw_trials(SIDE, Y - FRAME, W - SIDE - LEFT);
    y += box_gap();
    ui_text_in(FONT_TEXT, LEFT, box_next_line(&y, FONT_TEXT, false), W - 2 * LEFT, ALIGN_LEFT, INK_WHITE, tr(L_RUNS));
    y += box_gap() + BUTTON_H / 2;
    ui_bar(X + PICTURE_W / 2, y, PICTURE_W + 2 * FRAME, done);
    if (box_alone_back(W - LEFT - BUTTON / 2, y, BUTTON, tr(L_CANCEL))) {
        /* A new player's computer has to be measured at some time, the others were asked now. */
        if (goes_on || profile_now() != PROFILE_AUTOMATIC || profile_is_measured())
            setting_change(SETTING_STYLE_ASKED, 1);
        close_box();
    }
    box_alone_close();
}

/* What came of it */

/* The style, its light when all of it is too much, and what was measured for that. */
static void take(bool awakened)
{
    const WorkFound *found = &work_measured()->found[ours()];
    const int style = setting(SETTING_STYLE);
    const bool automatic = setting(SETTING_PROFILE) == PROFILE_AUTOMATIC;

    setting_change(SETTING_STYLE_ASKED, 1);
    if (!awakened) {
        setting_change(SETTING_STYLE, STYLE_ORIGINAL);
    } else if (ours() == LOOK_LITTLE) {
        for (int id = 0; id < SETTINGS; id++)
            if (style_is_part(id) && setting((SettingId)id) != PART_OFF)
                setting_change((SettingId)id, PART_LOW);
        setting_change(SETTING_STYLE, STYLE_CUSTOM);
        profile_measured(LOOK_AWAKENED, (Step){ found->scale, found->samples }, found->rate);
    } else {
        setting_change(SETTING_STYLE, style == STYLE_CUSTOM ? STYLE_CUSTOM : STYLE_AWAKENED);
    }
    if (automatic)
        profile_choose(PROFILE_AUTOMATIC);
    close_box();
}

static bool is_smooth(const WorkFound *found)
{
    return found->good && found->scale > 1;
}

static void draw_comparison(float x, float y, float w, float h)
{
    const UiTouch touch = ui_touch(x, y, w, h, look_name(LOOK_PLAIN), true);
    static float goal = 0.5f;
    float at;
    const bool pulled = ui_pulled(x, y, w, h, &at);
    const float nudge = ui_nudged(&touch);

    if (pulled || nudge != 0)
        goal = SDL_clamp(pulled ? at : line + nudge, 0.02f, 0.98f);
    /* It only glides as the box opens. In a hand it is where the hand is. */
    line = pulled ? at : nudge != 0 ? goal : ui_towards(line, goal, 3.4f);
    ui_box(x - FRAME, y - FRAME, w + 2 * FRAME, h + 2 * FRAME, touch.hot && touch.keyed ? EDGE_GREEN : EDGE_WHITE, 72);
    ui_picture_draw(views[0], x, y, w, h, 0, line);
    ui_picture_draw(views[1], x, y, w, h, line, 1);
    ui_shadow(x + w * line - 5, y, 10, h, 0.5f, 14);
    ui_line(x + w * line, y, x + w * line, y + h, 5, INK_GOLD);
    ui_part(KIT_ROUND, x + w * line, y + h / 2, 0.92f);
    ui_part_as(KIT_ARROW, x + w * line - 13, y + h / 2 - 1, -0.40f, 0, (SDL_FColor){ 1, 1, 1, 1 });
    ui_part_as(KIT_ARROW, x + w * line + 13, y + h / 2 - 1, 0.40f, 0, (SDL_FColor){ 1, 1, 1, 1 });
}

/* Below a side of the comparison: the style and what this computer manages with it. Returns where it ends. */
static float draw_side(float x, float y, float w, UiAlign align, MeasuredLook look, bool best)
{
    const WorkFound *found = &work_measured()->found[look];
    char text[120], step[60];

    name_step(found->scale, found->samples, step, sizeof step);
    if (found->good)
        SDL_snprintf(text, sizeof text, "%s, %d %s", step, found->rate, word(T_FPS));
    else
        SDL_snprintf(text, sizeof text, "%s, %s", step, tr(L_TOO_CLOSE));
    ui_text_in(FONT_TITLE, x, box_next_line(&y, FONT_TITLE, true), w, align, best ? INK_GOLD : INK_WHITE, look_name(look));
    ui_text_in(FONT_TEXT, x, box_next_line(&y, FONT_TEXT, false), w, align, found->good ? INK_WHITE : INK_RED, text);
    return y;
}

/* The original is the chosen one, unless Awakened is in use already and goes well. */
static void draw_question(void)
{
    enum { WAITS = 30 /* s */ };
    enum { W = 1500, H = 964, PICTURE_W = 960, PICTURE_H = 540, X = (W - PICTURE_W) / 2, Y = 84, LEFT = X - FRAME, RIGHT = W - LEFT, BUTTON = 470 };
    const bool fits = is_smooth(&work_measured()->found[ours()]), best = fits && setting(SETTING_STYLE) != STYLE_ORIGINAL;
    const float below = Y + PICTURE_H + FRAME + box_gap();
    const int left = alone ? SDL_max(WAITS - (int)((SDL_GetTicks() - asked_at) / 1000), 0) : WAITS;
    bool plain_chosen = false, ours_chosen = false;
    char text[2][100];
    float y;

    for (int i = 0; i < 2; i++) {
        SDL_strlcpy(text[i], tr(!i ? L_TAKE_PLAIN : fits ? L_TAKE_OURS : L_TAKE_ANYWAY), sizeof text[i]);
        if (alone && i == best)
            SDL_snprintf(text[i] + strlen(text[i]), sizeof text[i] - strlen(text[i]), "  %d", left);
    }

    box_alone_open(W, H, EDGE_GREEN, KIT_EGG_CRACKED, tr(L_STYLE_TITLE));
    draw_side(RIGHT, below, 480, ALIGN_RIGHT, ours(), best);
    /* Or the numbers below would be taken for those of the monitor. */
    y = below;
    ui_text_in(FONT_SMALL, W / 2, box_next_line(&y, FONT_TITLE, true) + 6, 380, ALIGN_MIDDLE, INK_WHITE, word(T_RESOLUTION));
    y = draw_side(LEFT, below, 480, ALIGN_LEFT, LOOK_PLAIN, !best);
    ui_text_in(FONT_TEXT, LEFT, box_next_line(&y, FONT_TEXT, false), RIGHT - LEFT, ALIGN_LEFT, fits ? INK_GREEN : INK_WHITE,
               tr(!fits ? L_FITS_NOT : ours() == LOOK_LITTLE ? L_FITS_LITTLE : L_FITS_BOTH));
    y += box_gap() + BUTTON_H / 2;
    /* The first one that is drawn is the chosen one. */
    for (int i = 0; i < 2; i++) {
        if ((i == 0) == best)
            ours_chosen = box_alone_button(RIGHT - BUTTON / 2, y, BUTTON, text[1]);
        else
            plain_chosen = box_alone_button(LEFT + BUTTON / 2, y, BUTTON, text[0]);
    }
    draw_comparison(X, Y, PICTURE_W, PICTURE_H);
    box_alone_close();
    if (ours_chosen || plain_chosen || ui_take_back() || !left)
        take(ours_chosen || (!plain_chosen && best));
}

static void draw_failure(void)
{
    const float buttons = box_message_open(EDGE_RED, KIT_ICON_CROSS, tr(L_MEASURING), &(BoxMessage){ .text = tr(L_NOT_MEASURED) });

    if (box_message_back(buttons, 0, tr(L_CLOSE)))
        close_box();
    box_alone_close();
}

void draw_measure_box(void)
{
    if (!shows_result)
        draw_run();
    else if (work_measured()->done)
        draw_question();
    else
        draw_failure();
}
