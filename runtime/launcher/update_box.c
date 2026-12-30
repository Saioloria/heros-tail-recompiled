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
    const UpdateState state = update_state();
    const bool failure = state == UPDATE_FAILED, possible = update_possible();
    BoxMessage message = { .heading = update_version() };
    char text[96];
    float buttons;
    int done, all;

    if (state == UPDATE_LOADING || state == UPDATE_INSTALLING || state == UPDATE_RESTART) {
        filled = ui_towards(filled, state == UPDATE_LOADING ? update_progress(&done, &all) : 1, 6);
        if (state == UPDATE_LOADING)
            SDL_snprintf(text, sizeof text, tr(L_MEGABYTES), done, all);
        message.bar = &filled;
        message.below_bar = state == UPDATE_LOADING ? text : tr(L_INSTALLING);
    } else {
        message.text = tr(failure ? L_NOT_UPDATED : possible ? L_ABOUT_UPDATE : L_UPDATE_BY_HAND);
        message.detail = failure ? update_error() : NULL;
    }
    buttons = box_message_open(failure ? EDGE_RED : EDGE_GREEN, failure ? KIT_ICON_CROSS : KIT_ICON_STAR, tr(L_UPDATE), &message);
    if (state == UPDATE_LOADING) {
        if (box_message_button(buttons, 0, tr(L_CANCEL)) || ui_take_back())
            update_cancel();
    } else if (failure) {
        if (box_message_button(buttons, 0, tr(L_CLOSE)) || ui_take_back())
            close_box();
    } else if (state == UPDATE_OFFERED) {
        if (box_message_button(buttons, 0, tr(possible ? L_INSTALL : L_OPEN_PAGE))) {
            update_start(work_home_folder(), work_user_folder());
            /* The page of the release is in the browser now. */
            if (update_state() == UPDATE_OFFERED)
                close_box();
        }
        if (box_message_button(buttons, 1, tr(L_LATER)) || ui_take_back())
            close_box();
    } else if (state != UPDATE_INSTALLING && state != UPDATE_RESTART) {
        close_box();
        /* Cancelled: it is still there to be had. */
        update_look(work_user_folder());
    }
    box_alone_close();
}
