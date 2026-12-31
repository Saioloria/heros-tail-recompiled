#include "launcher.h"

#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#ifdef _WIN32
#include <windows.h>
#endif

#include "../disc.h"
#include "../log.h"
#include "../profiles.h"
#include "../settings.h"
#include "../version.h"
#include "texts.h"
#include "work.h"

/* There only while a disc is ready: the build of ours that prepared it, and which disc. */
static const char *ready_file(void)
{
    static char path[1100];

    SDL_snprintf(path, sizeof path, "%s/prepared.txt", work_user_folder());
    return path;
}

static void ready_text(char *text, size_t room, int disc_number)
{
    SDL_snprintf(text, room, "%s %s\n", version_revision(), discs[disc_number]->name);
}

static bool is_ready(int disc_number)
{
    char wanted[160], *text = SDL_LoadFile(ready_file(), NULL);
    bool same;

    ready_text(wanted, sizeof wanted, disc_number);
    same = work_ready(disc_number) && text && !strcmp(text, wanted);
    SDL_free(text);
    return same;
}

static void say(const char *format, const char *a, const char *b)
{
    printf(format, a, b);
    fflush(stdout);
}

/* The last line a player reads. A fault of the chosen file asks for another one. */
static int refuse(const char *why, bool wrong_file, const char *detail)
{
    log_line(LOG_ERROR, "launcher", "%s %s", why, detail);
    say("%s%s\n", wrong_file ? "wrong-input game " : "", why);
    return 1;
}

static int refuse_fault(const WorkProgress *now)
{
    char text[200];

    SDL_snprintf(text, sizeof text, tr_english(work_fault_text(now->fault)), now->code);
    return refuse(text, now->fault == FAULT_NO_FILE || now->fault == FAULT_NOT_A_DISC || now->fault == FAULT_OTHER_GAME
                        || now->fault == FAULT_NEW_VERSION, now->detail);
}

int launcher_prepare(const char *home, const char *user, const char *image)
{
    const WorkProgress *now = work_progress();
    WorkStep step = WORK_STEPS;
    WorkEvent event;
    float done = -1;
    char text[160];

    work_open(home, user);
    if (!image[0]) {
        const int there = work_unpacked();

        if (there < 0)
            return refuse(tr_english(L_NO_FILE), true, "no disc is set up yet");
        if (is_ready(there)) {
            say("progress 1.000 %s%s\n", "Already prepared", "");
            return 0;
        }
        SDL_RemovePath(ready_file());
        if (!work_prepare(NULL, there))
            return refuse_fault(now);
    } else {
        SDL_RemovePath(ready_file());
        if (!work_prepare(image, -1))
            return refuse_fault(now);
    }
    while ((event = work_follow()) == WORK_NOTHING) {
        if (now->step != step || now->done >= done + 0.005f) {
            step = now->step;
            done = now->done;
            SDL_snprintf(text, sizeof text, "%.3f", done);
            say("progress %s %s\n", text, tr_english(work_step_text(step)));
        }
        SDL_Delay(50);
    }
    if (event != WORK_PREPARED)
        return refuse_fault(now);
    ready_text(text, sizeof text, now->disc);
    if (!SDL_SaveFile(ready_file(), text, strlen(text)))
        return refuse(tr_english(L_PREPARE_FAILED), false, SDL_GetError());
    say("progress 1.000 %s%s\n", "Ready to play", "");
    return 0;
}

/* Up to v0.1.4 nobody was measured there, and everybody got the Xbox's picture without choosing it. Whoever still has it counts as new. */
static void leave_old_picture(void)
{
    if (!setting(SETTING_STYLE_ASKED) && profile_now() == PROFILE_ORIGINAL && !setting(SETTING_AUTO_SCALE) && !setting(SETTING_AWAKENED_SCALE))
        setting_change(SETTING_PROFILE, PROFILE_AUTOMATIC);
}

/* Who plays from RecompLauncher never sees our launcher, where a new player's computer is measured. */
static bool measures_first(const char *const *more, int count)
{
    const char *managed = SDL_getenv("RECOMPLAUNCHER");

    for (int i = 0; i < count; i++)
        if (!strcmp(more[i], "--headless"))
            return false;
    if (!managed || strcmp(managed, "1"))
        return false;
    leave_old_picture();
    return setting(SETTING_MEASURE_NEXT) || (!setting(SETTING_STYLE_ASKED) && profile_now() == PROFILE_AUTOMATIC && !profile_is_measured());
}

int launcher_play(const char *home, const char *user, const char *const *more, int count)
{
    WorkEvent event;
    int renewed, code;

    work_open(home, user);
    renewed = work_to_renew();
    if (work_chosen() < 0 && (renewed < 0 || !work_too_old(renewed))) {
        log_line(LOG_ERROR, "launcher", "no disc is prepared in %s", home);
        return EXIT_NO_DISC;
    }
    if (measures_first(more, count) && launcher_measure_and_play(more, count, &code))
        return code;
#ifdef _WIN32
    /* Only a program somebody just started may come to the front, and that is this one. */
    AllowSetForegroundWindow(ASFW_ANY);
#endif
    if (!work_play(more, count))
        return 1;
    while ((event = work_follow()) == WORK_NOTHING || event == WORK_MAKES_AGAIN || (event == WORK_MADE_AGAIN && work_play_on()))
        SDL_Delay(20);
    return event == WORK_GAME_ENDED ? 0 : work_progress()->fault == FAULT_GAME ? work_progress()->code : 1;
}
