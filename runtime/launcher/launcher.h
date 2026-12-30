#ifndef HEROS_TAIL_LAUNCHER_H
#define HEROS_TAIL_LAUNCHER_H

#include <stdbool.h>

/* Takes a disc, has it translated and starts the game. `home` holds the discs, `user` the settings, saved games and
 * the log. Returns the exit code of the program. */
int launcher_run(const char *home, const char *user);
/* For launcher_play(), which has opened the folders: measures the computer and asks for the style in our window, then plays, and ends with the game.
 * Nobody has to press anything. `code` is the game's exit code. False when there can be no window: then nothing was played. */
bool launcher_measure_and_play(const char *const *more, int count, int *code);

/* The same two steps without a window, for scripts and other programs that start games. Only RecompLauncher's players see one once.
 *
 * `image` is a disc image or an unpacked disc, or empty for the disc that is there. Prints
 * "progress 0.412 Translating the game" lines, and the reason last when it fails. */
int launcher_prepare(const char *home, const char *user, const char *image);

/* `more` goes to the game as it is. Returns the game's exit code, or EXIT_NO_DISC. */
#define EXIT_NO_DISC 4
int launcher_play(const char *home, const char *user, const char *const *more, int count);

#endif
