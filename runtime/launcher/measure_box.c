#include "screens.h"

#include <math.h>

#include "../menu_texts.h"
#include "../more_options.h"
#include "../profiles.h"
#include "../settings.h"
#include "work.h"

/* Shows what this computer manages while it is tried out, and for a while what came of it. */

enum { STAYS = 12000 };

static bool is_open;
static Uint64 ended;            /* when, 0 while it runs */
static float filled;

bool measure_box_open(void)
{
    const SDL_DisplayMode *mode = SDL_GetDesktopDisplayMode(SDL_GetDisplayForWindow(ui_window()));

    if (!mode)
        return false;
    /* What it finds out is for this profile. */
    if (setting(SETTING_PROFILE) != PROFILE_AUTOMATIC)
        setting_change(SETTING_PROFILE, PROFILE_AUTOMATIC);
    is_open = work_measure((int)lroundf((float)mode->w * mode->pixel_density), (int)lroundf((float)mode->h * mode->pixel_density),
                           (int)lroundf(mode->refresh_rate));
    ended = 0;
    filled = 0;
    return is_open;
}

bool measure_box_is_open(void)
{
    return is_open;
}

void measure_box_ended(void)
{
    ended = SDL_GetTicks();
}

static const char *word(int number)
{
    return options_text(number, setting_language());
}

/* A step in the words of the menus. The text of options_text() may be gone with the next one. */
static void name_step(int scale, int samples, char *size, char *edges, size_t room)
{
    SDL_strlcpy(size, word(T_SIZE_1 + scale - 1), room);
    SDL_snprintf(edges, room, "%s: ", word(T_SMOOTH_EDGES));
    SDL_strlcat(edges, word(samples == 8 ? T_TIMES_8 : samples == 4 ? T_TIMES_4 : samples == 2 ? T_TIMES_2 : T_OFF), room);
}

void draw_measure_box(void)
{
    enum { W = 1120, H = 640, LEFT = 90, ROWS_Y = 168, ROW = 48 };
    const WorkMeasure *now = work_measured();
    char size[80], edges[80], text[200];

    box_alone_open(W, H, EDGE_GREEN, KIT_ICON_GRAPHICS, tr(L_MEASURING));
    filled = ui_towards(filled, ended ? 1.0f : (now->count + 0.8f) / (float)(now->steps ? SDL_max(now->steps, now->count + 1) : 5), ended ? 6.0f : 1.2f);
    ui_bar(W / 2, 108, W - 2 * LEFT, filled);
    if (!now->count && !ended)
        ui_paragraph(FONT_TEXT, LEFT, ROWS_Y, W - 2 * LEFT, INK_WHITE, tr(L_ABOUT_MEASURE));
    for (int i = 0; i < now->count; i++) {
        const WorkTrial *trial = &now->trials[i];
        const bool taken = now->rate && trial->scale == now->scale && trial->samples == now->samples;
        const UiInk ink = taken ? INK_GOLD : trial->good ? INK_WHITE : INK_FADED;
        const float y = ROWS_Y + i * ROW;

        name_step(trial->scale, trial->samples, size, edges, sizeof size);
        SDL_snprintf(text, sizeof text, tr(L_PICTURES), trial->fps);
        if (taken)
            ui_glow(W / 2, y, W - 120, 46, 1);
        ui_text(FONT_TEXT, LEFT, y, ALIGN_LEFT, ink, size);
        ui_text_in(FONT_TEXT, LEFT + 260, y, 330, ALIGN_LEFT, ink, edges);
        ui_text_in(FONT_TEXT, W - LEFT, y, 330, ALIGN_RIGHT, ink, text);
    }
    if (ended && now->rate) {
        SDL_snprintf(text, sizeof text, "%s: ", word(T_PROFILE));
        SDL_strlcat(text, word(T_AUTOMATIC), sizeof text);
        ui_text_in(FONT_ROW, W / 2, H - 158, W - 2 * LEFT, ALIGN_MIDDLE, INK_GREEN, text);
    } else if (ended) {
        ui_paragraph(FONT_TEXT, LEFT, H - 196, W - 2 * LEFT, INK_WHITE, tr(L_NOT_MEASURED));
    }
    if (box_button(W / 2, H - 84, 400, tr(ended ? L_CLOSE : L_CANCEL)) || ui_take_back()
        || (ended && now->rate && SDL_GetTicks() - ended > STAYS)) {
        work_measure_stop();
        is_open = false;
        box_alone_over();
    }
    box_alone_close();
}
