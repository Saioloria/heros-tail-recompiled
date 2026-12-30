#ifndef HT_WINDOW_H
#define HT_WINDOW_H

/* Runs `game` on a thread of its own and shows its pictures from this one, which has to be the process's
 * first on macOS. After gpu_start(). `prepare` comes before it on this thread, once the picture is known, and what that has made waits for no
 * game. `user_folder` has the texture packs. Returns what `game` returned; closing
 * the window ends the process. */
int window_run(void (*prepare)(void), int (*game)(void), int visible, const char *user_folder);
/* Ends the process. On any thread. */
void window_close_game(void);

#endif
