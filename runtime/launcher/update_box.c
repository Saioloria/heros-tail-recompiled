#include "screens.h"

#include "update.h"
#include "work.h"

/* A newer version: what it is, how far it is, and what went wrong. */

static bool is_open;
static float filled;

bool update_box_offers(void)
{
    /* What works now would be cut off. */
    return !is_open && update_state() == UPDATE_OFFERED && !work_is_preparing() && !work_is_playing() && !work_is_measuring()
           && textures_progress() < 0;
}

void update_box_open(void)
{
    is_open = true;
    filled = 0;
}

bool update_box_is_open(void)
{
    return is_open;
}

static void close_box(void)
{
    is_open = false;
    box_alone_over();
}

void draw_update_box(void)
{
    enum { W = 1040, H = 520, LEFT = 90, MIDDLE = W / 2, BUTTONS = H - 84, APART = 225 };
    const UpdateState state = update_state();
    char text[96];
    int done, all;

    box_alone_open(W, H, state == UPDATE_FAILED ? EDGE_RED : EDGE_GREEN, state == UPDATE_FAILED ? KIT_ICON_CROSS : KIT_ICON_STAR, tr(L_UPDATE));
    ui_text_in(FONT_ROW, MIDDLE, 118, W - 2 * LEFT, ALIGN_MIDDLE, INK_GOLD, update_version());
    if (state == UPDATE_LOADING || state == UPDATE_INSTALLING || state == UPDATE_RESTART) {
        filled = ui_towards(filled, state == UPDATE_LOADING ? update_progress(&done, &all) : 1, 6);
        ui_bar(MIDDLE, 200, W - 2 * LEFT, filled);
        if (state == UPDATE_LOADING)
            SDL_snprintf(text, sizeof text, tr(L_MEGABYTES), done, all);
        ui_text_in(FONT_TEXT, MIDDLE, 262, W - 2 * LEFT, ALIGN_MIDDLE, INK_WHITE, state == UPDATE_LOADING ? text : tr(L_INSTALLING));
        if (state == UPDATE_LOADING && (box_button(MIDDLE, BUTTONS, 400, tr(L_CANCEL)) || ui_take_back()))
            update_cancel();
    } else if (state == UPDATE_FAILED) {
        const float used = ui_paragraph(FONT_TEXT, LEFT, 190, W - 2 * LEFT, INK_WHITE, tr(L_NOT_UPDATED));

        ui_paragraph(FONT_SMALL, LEFT, 204 + used, W - 2 * LEFT, INK_FADED, update_error());
        if (box_button(MIDDLE, BUTTONS, 400, tr(L_CLOSE)) || ui_take_back())
            close_box();
    } else if (state == UPDATE_OFFERED) {
        ui_paragraph(FONT_TEXT, LEFT, 190, W - 2 * LEFT, INK_WHITE, tr(update_possible() ? L_ABOUT_UPDATE : L_UPDATE_BY_HAND));
        if (box_button(MIDDLE - APART, BUTTONS, 400, tr(update_possible() ? L_INSTALL : L_OPEN_PAGE))) {
            update_start(work_home_folder(), work_user_folder());
            /* The page of the release is in the browser now. */
            if (update_state() == UPDATE_OFFERED)
                close_box();
        }
        if (box_button(MIDDLE + APART, BUTTONS, 400, tr(L_LATER)) || ui_take_back())
            close_box();
    } else {
        close_box();
        /* Cancelled: it is still there to be had. */
        update_look(work_user_folder());
    }
    box_alone_close();
}
