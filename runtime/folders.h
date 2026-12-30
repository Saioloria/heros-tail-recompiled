#ifndef HEROS_TAIL_FOLDERS_H
#define HEROS_TAIL_FOLDERS_H

#include <stdbool.h>
#include <stddef.h>

/* Where a player's files are: in the folder the system has for that, or in `portable` beside the program once there is one. */
#define PORTABLE "portable"

void usual_folder(char *folder, size_t room);
/* Beside what a player sees of the program: the app of a Mac, the AppImage, or else its files. */
void portable_folder(char *folder, size_t room);
/* The one of both that is in use. */
void player_folder(char *folder, size_t room);

#ifdef __APPLE__
/* The app this program runs in. */
bool program_app(char *path, size_t room);
#elif !defined(_WIN32)
/* The AppImage this program runs in, NULL without one. */
const char *program_appimage(void);
#endif

#endif
