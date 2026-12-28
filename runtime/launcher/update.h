#ifndef HEROS_TAIL_LAUNCHER_UPDATE_H
#define HEROS_TAIL_LAUNCHER_UPDATE_H

#include <stdbool.h>

/* Newer versions of the program, from the releases on GitHub. */

/* The values of SETTING_UPDATES. Without a choice the channel is the one the package
 * came from. */
typedef enum { UPDATES_AS_PACKAGE, UPDATES_OFF, UPDATES_STABLE, UPDATES_NIGHTLY } UpdateChannel;

typedef enum {
    UPDATE_NONE, UPDATE_LOOKING, UPDATE_OFFERED, UPDATE_LOADING, UPDATE_INSTALLING,
    UPDATE_RESTART,             /* the new version starts: end now */
    UPDATE_FAILED, UPDATE_CANCELLED
} UpdateState;

/* A package of the CI that looks for new versions itself. A program built from the source never does, nor one that
 * RecompLauncher started. */
bool update_packaged(void);
UpdateChannel update_channel(void);
/* Whether it can put a new version in its own place: not out of a zip on Windows, or where nothing can be written. */
bool update_possible(void);

/* Removes what an update left behind. */
void update_tidy(const char *user_dir);
/* Asks GitHub in the background, unless updates are off. */
void update_look(const char *user_dir);
/* Once a frame: takes the result of the background's work. */
UpdateState update_state(void);

const char *update_version(void);
/* What went wrong. */
const char *update_error(void);
/* From 0 to 1, and the megabytes of the download. */
float update_progress(int *done, int *all);

/* The new version gets the folders of this one. A package that cannot be replaced opens the
 * release's page instead. */
void update_start(const char *home_dir, const char *user_dir);
void update_cancel(void);
/* Before the program ends: stops what runs and tidies up. */
void update_close(void);

#endif
