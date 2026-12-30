#include "screens.h"

#include <math.h>

#include "../menu_texts.h"
#include "../more_options.h"
#include "../profiles.h"
#include "../settings.h"
#include "../style.h"
#include "work.h"

/* Shows the run on which this computer is measured while it goes on. Then it asks for the style of the game, with the same moment in both of
 * them, beside each other as the player drags the line between them, and with what this computer manages with each. The pictures come from
 * the player's disc, so there are none to be shown before. */

static bool is_open, shows_result;
static float line;
static SDL_Texture *run, *views[2];
static int run_number;

bool measure_box_open(bool automatic)
{
    const SDL_DisplayMode *mode = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(ui_window()));

    if (!mode)
        return false;
    if (automatic && setting(SETTING_PROFILE) != PROFILE_AUTOMATIC)
        setting_change(SETTING_PROFILE, PROFILE_AUTOMATIC);
    work_measure_tidy();
    is_open = work_measure((int)lroundf((float)mode->w * mode->pixel_density), (int)lroundf((float)mode->h * mode->pixel_density),
                           (int)lroundf(mode->refresh_rate));
    shows_result = false;
    run_number = 0;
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

void measure_box_ended(void)
{
    const WorkMeasure *now = work_measured();

    if (!is_open)
        return;
    shows_result = true;
    line = 1;
    let_go(&run);
    views[0] = read_picture(now->views[LOOK_PLAIN]);
    views[1] = read_picture(now->views[ours()]);
    work_measure_tidy();
    ui_new_page(0);
}

static void close_box(void)
{
    work_measure_stop();
    work_measure_tidy();
    let_go(&run);
    let_go(&views[0]);
    let_go(&views[1]);
    is_open = false;
    box_alone_over();
}

static const char *word(int number)
{
    return options_text(number, setting_language());
}

static const char *look_name(MeasuredLook look)
{
    return word(look == LOOK_PLAIN ? T_ORIGINAL : T_AWAKENED);
}

/* ---- lines below each other ---- */

/* How far the white frame goes out around a picture. What stands below begins and ends with it. */
enum { FRAME = 14, BUTTON_HIGH = 84 };

/* A text to read takes one and a half times its size, a heading only its own. Returns the middle of the line that begins at `y`, and goes on
 * to the end of it. */
static float next_line(float *y, UiFont font, bool heading)
{
    const float high = ui_font_size(font) * (heading ? 1.0f : 1.5f);

    *y += high;
    return *y - high / 2;
}

/* The room before a heading, and between a text and what is no text. */
static float gap(void)
{
    return ui_font_size(FONT_TEXT);
}

/* ---- while it runs ---- */

/* A step in the words of the menus. The text of options_text() may be gone with the next one. */
static void name_step(int scale, int samples, char *text, size_t room)
{
    SDL_strlcpy(text, word(T_SIZE_1 + scale - 1), room);
    if (samples > 1) {
        SDL_strlcat(text, " + ", room);
        SDL_strlcat(text, word(samples == 8 ? T_TIMES_8 : samples == 4 ? T_TIMES_4 : T_TIMES_2), room);
    }
}

static void draw_trials(float x, float y, float w)
{
    const WorkMeasure *now = work_measured();
    const float heading = next_line(&y, FONT_ROW, true);

    ui_part(now->look == LOOK_PLAIN ? KIT_EGG_WHOLE : KIT_EGG_OPEN, x + 34, heading - 6, 0.72f);
    ui_text(FONT_ROW, x + 84, heading, ALIGN_LEFT, INK_GOLD, look_name(now->look));
    y += gap() / 2;
    ui_line(x, y, x + w, y, 2, INK_FADED);
    y += gap() / 2;
    for (int i = 0; i < now->count; i++) {
        const WorkTrial *trial = &now->trials[i];
        const float row = next_line(&y, FONT_TEXT, false);
        const UiInk ink = trial->good ? INK_WHITE : INK_FADED;
        char text[80];

        ui_part(trial->good ? KIT_DOT_ON : KIT_DOT_OFF, x + 14, row, 1.1f);
        name_step(trial->scale, trial->samples, text, sizeof text);
        ui_text_in(FONT_TEXT, x + 44, row, w * 0.55f, ALIGN_LEFT, ink, text);
        /* How many pictures it was says little: twice as many as are shown are still too few to be safe. */
        ui_text_in(FONT_TEXT, x + w, row, w * 0.32f, ALIGN_RIGHT, trial->good ? INK_GREEN : INK_FADED, tr(trial->good ? L_SMOOTH : L_TOO_CLOSE));
    }
}

static void draw_run(void)
{
    enum { W = 1560, H = 840, X = 60, Y = 96, PICTURE_W = 900, PICTURE_H = 506, LEFT = X - FRAME, SIDE = X + PICTURE_W + FRAME + 46, BUTTON = 400 };
    const WorkMeasure *now = work_measured();
    const int looks = now->found[LOOK_LITTLE].known || now->look == LOOK_LITTLE ? 3 : 2;
    const float part = now->steps ? now->count / (float)SDL_max(now->steps, now->count + 1) : 0;
    float y = Y + PICTURE_H + FRAME;
    const float done = !now->pictures ? 0.06f : 0.10f + 0.84f * SDL_min((now->looks_done + part) / looks, 1.0f);

    if (now->pictures != run_number) {
        SDL_Texture *next = read_picture(now->picture);

        run_number = now->pictures;
        if (next) {
            let_go(&run);
            run = next;
        }
    }
    box_alone_open(W, H, EDGE_GREEN, KIT_ICON_GRAPHICS, tr(L_MEASURING));
    ui_box(LEFT, Y - FRAME, PICTURE_W + 2 * FRAME, PICTURE_H + 2 * FRAME, EDGE_WHITE, 71);
    if (run) {
        ui_picture_draw(run, X, Y, PICTURE_W, PICTURE_H, 0, 1);
    } else {
        ui_part(KIT_EGG_CRACKED, X + PICTURE_W / 2, Y + PICTURE_H / 2 - 40, 1.7f);
        ui_text(FONT_ROW, X + PICTURE_W / 2, Y + PICTURE_H / 2 + 80, ALIGN_MIDDLE, INK_WHITE, tr(L_LEVEL_COMES));
    }
    if (now->pictures)
        draw_trials(SIDE, Y - FRAME, W - SIDE - LEFT);
    y += gap();
    ui_text_in(FONT_TEXT, LEFT, next_line(&y, FONT_TEXT, false), W - 2 * LEFT, ALIGN_LEFT, INK_WHITE, tr(L_RUNS));
    y += gap() + BUTTON_HIGH / 2;
    ui_bar(X + PICTURE_W / 2, y, PICTURE_W + 2 * FRAME, done);
    if (box_button(W - LEFT - BUTTON / 2, y, BUTTON, tr(L_CANCEL)) || ui_take_back()) {
        /* A new player's computer has to be measured at some time, the others were asked now. */
        if (profile_now() != PROFILE_AUTOMATIC || profile_is_measured())
            setting_change(SETTING_STYLE_ASKED, 1);
        close_box();
    }
    box_alone_close();
}

/* ---- what came of it ---- */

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
    static bool pulling;
    const UiTouch touch = ui_touch(x, y, w, h, look_name(LOOK_PLAIN), true);
    static float goal = 0.5f;
    float at;
    const bool pulled = ui_pulled(x, y, w, h, &at);

    if (pulled)
        goal = at;
    goal = SDL_clamp(goal + 0.1f * touch.step, 0.02f, 0.98f);
    line = pulled ? at : ui_towards(line, goal, pulling ? 30 : 3.4f);
    line = SDL_clamp(line, 0.0f, 1.0f);
    pulling = pulled;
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
    ui_text_in(FONT_TITLE, x, next_line(&y, FONT_TITLE, true), w, align, best ? INK_GOLD : INK_WHITE, look_name(look));
    ui_text_in(FONT_TEXT, x, next_line(&y, FONT_TEXT, false), w, align, found->good ? INK_WHITE : INK_RED, text);
    return y;
}

/* The original is the chosen one, unless Awakened is in use already and goes well. */
static void draw_question(void)
{
    enum { W = 1500, H = 964, PICTURE_W = 960, PICTURE_H = 540, X = (W - PICTURE_W) / 2, Y = 84, LEFT = X - FRAME, RIGHT = W - LEFT, BUTTON = 470 };
    const bool fits = is_smooth(&work_measured()->found[ours()]), best = fits && setting(SETTING_STYLE) != STYLE_ORIGINAL;
    const float below = Y + PICTURE_H + FRAME + gap();
    bool plain_chosen = false, ours_chosen = false;
    float y;

    box_alone_open(W, H, EDGE_GREEN, KIT_EGG_CRACKED, tr(L_STYLE_TITLE));
    draw_side(RIGHT, below, 480, ALIGN_RIGHT, ours(), best);
    y = draw_side(LEFT, below, 480, ALIGN_LEFT, LOOK_PLAIN, !best);
    ui_text_in(FONT_TEXT, LEFT, next_line(&y, FONT_TEXT, false), RIGHT - LEFT, ALIGN_LEFT, fits ? INK_GREEN : INK_WHITE,
               tr(!fits ? L_FITS_NOT : ours() == LOOK_LITTLE ? L_FITS_LITTLE : L_FITS_BOTH));
    y += gap() + BUTTON_HIGH / 2;
    /* The first one that is drawn is the chosen one. */
    for (int i = 0; i < 2; i++) {
        if ((i == 0) == best)
            ours_chosen = box_button(RIGHT - BUTTON / 2, y, BUTTON, tr(fits ? L_TAKE_OURS : L_TAKE_ANYWAY));
        else
            plain_chosen = box_button(LEFT + BUTTON / 2, y, BUTTON, tr(L_TAKE_PLAIN));
    }
    draw_comparison(X, Y, PICTURE_W, PICTURE_H);
    box_alone_close();
    if (ours_chosen || plain_chosen || ui_take_back())
        take(ours_chosen || (!plain_chosen && best));
}

static void draw_failure(void)
{
    enum { W = 980, H = 400 };

    box_alone_open(W, H, EDGE_RED, KIT_ICON_CROSS, tr(L_MEASURING));
    ui_paragraph(FONT_ROW, 70, 110, W - 140, INK_WHITE, tr(L_NOT_MEASURED));
    if (box_button(W / 2, H - 84, 400, tr(L_CLOSE)) || ui_take_back())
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
