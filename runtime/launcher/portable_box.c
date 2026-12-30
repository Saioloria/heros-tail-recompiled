#include "screens.h"

#include <string.h>

#include "../folders.h"
#include "../log.h"
#include "move.h"
#include "remaster.h"
#include "update.h"
#include "work.h"

/* Everything of the player goes into a folder beside the program, or back. */

typedef enum { ASKS, CANNOT_WRITE, IS_TAKEN, MOVES } BoxStep;
static bool is_open, moved;
static BoxStep step;
static float filled;
static char target[1100];

static bool same(const char *folder)
{
    return !strcmp(work_user_folder(), folder) && !strcmp(work_home_folder(), folder);
}

bool portable_is_on(void)
{
    char folder[1024];

    portable_folder(folder, sizeof folder);
    return same(folder);
}

bool portable_is_possible(void)
{
    char folder[1024];

    usual_folder(folder, sizeof folder);
    return same(folder) || portable_is_on();
}

bool portable_is_busy(void)
{
    const UpdateState update = update_state();

    return work_is_preparing() || work_is_playing() || work_is_measuring() || textures_page_works() || update == UPDATE_LOADING
           || update == UPDATE_INSTALLING;
}

/* The program may lie inside the folder that is to go into the one beside it. */
static bool leads_into_itself(void)
{
    const char *from = work_user_folder();
    const size_t length = strlen(from);

    return !SDL_strncasecmp(target, from, length) && (target[length] == '/' || target[length] == '\\');
}

void portable_box_open(void)
{
    if (portable_is_on())
        usual_folder(target, sizeof target);
    else
        portable_folder(target, sizeof target);
    step = leads_into_itself() || !move_can_write(target) ? CANNOT_WRITE : move_is_free(target) ? ASKS : IS_TAKEN;
    filled = 0;
    is_open = true;
}

bool portable_box_is_open(void)
{
    return is_open;
}

bool portable_box_moved(void)
{
    return moved;
}

static void close_box(void)
{
    is_open = false;
    box_alone_over();
}

static void begin(void)
{
    /* Whatever still has a file open in there */
    work_close();
    update_close();
    textures_page_close();
    log_line(LOG_INFO, "launcher", "everything moves to %s", target);
    log_pause();
    step = MOVES;
    move_start(work_user_folder(), target);
}

static void go_on_here(MoveState state)
{
    log_go_on();
    if (state == MOVE_FAILED)
        log_line(LOG_WARN, "launcher", "nothing was moved: %s", move_error());
    update_look(work_user_folder());
    close_box();
}

static void draw_moving(void)
{
    const MoveState state = move_state();
    int done, all;
    const float progress = move_progress(&done, &all);
    char text[200];
    float buttons;

    if (state == MOVE_RUNS || state == MOVE_DONE) {
        filled = ui_towards(filled, state == MOVE_DONE ? 1 : progress, 6);
        SDL_snprintf(text, sizeof text, tr(L_MEGABYTES), done, all);
        buttons = box_message_open(EDGE_GREEN, KIT_ICON_FOLDER, tr(L_PORTABLE), &(BoxMessage){ .bar = &filled, .below_bar = all ? text : " " });
        if (box_message_back(buttons, 0, tr(L_CANCEL)))
            move_cancel();
        if (state == MOVE_DONE && !moved) {
            moved = true;
            work_start_anew();
        }
    } else if (state == MOVE_CANCELLED) {
        go_on_here(state);
        return;
    } else {
        SDL_snprintf(text, sizeof text, tr(L_NO_ROOM), all);
        buttons = box_message_open(EDGE_RED, KIT_ICON_CROSS, tr(L_PORTABLE), &(BoxMessage){
            .text = state == MOVE_NO_ROOM ? text : tr(L_NOT_MOVED), .detail = state == MOVE_NO_ROOM ? target : move_error() });
        if (box_message_back(buttons, 0, tr(L_CLOSE)))
            go_on_here(state);
    }
    box_alone_close();
}

void draw_portable_box(void)
{
    const bool back = portable_is_on();
    float buttons;

    if (step == MOVES) {
        draw_moving();
        return;
    }
    buttons = box_message_open(step == ASKS ? EDGE_GREEN : EDGE_RED, step == ASKS ? KIT_ICON_FOLDER : KIT_ICON_CROSS, tr(L_PORTABLE), &(BoxMessage){
        .text = tr(step == CANNOT_WRITE ? L_CANNOT_WRITE : step == IS_TAKEN ? L_IS_TAKEN : back ? L_ABOUT_BACK : L_ABOUT_MOVE), .detail = target });
    if (step == ASKS) {
        if (box_message_button(buttons, 0, tr(L_MOVE)))
            begin();
        if (box_message_back(buttons, 1, tr(L_CANCEL)))
            close_box();
    } else {
        if (box_message_back(buttons, 0, tr(L_CLOSE)))
            close_box();
        if (step == IS_TAKEN && box_message_button(buttons, 1, tr(L_OPEN_FOLDER)))
            show_path(target);
    }
    box_alone_close();
}
