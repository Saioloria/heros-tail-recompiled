#include "folders.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL_filesystem.h>

/* No apostrophe: it breaks quoting in every shell. Linux writes folder names small and without spaces. */
void usual_folder(char *folder, size_t room)
{
#ifdef _WIN32
    const char *base = getenv("LOCALAPPDATA");
    snprintf(folder, room, "%s\\Heros Tail Recompiled", base ? base : ".");
#elif defined(__APPLE__)
    const char *base = getenv("HOME");
    snprintf(folder, room, "%s/Library/Application Support/Heros Tail Recompiled", base ? base : ".");
#else
    const char *data = getenv("XDG_DATA_HOME");
    const char *home = getenv("HOME");
    if (data && *data)
        snprintf(folder, room, "%s/heros-tail-recompiled", data);
    else
        snprintf(folder, room, "%s/.local/share/heros-tail-recompiled", home ? home : ".");
#endif
}

#ifdef __APPLE__
bool program_app(char *path, size_t room)
{
    const char *base = SDL_GetBasePath(), *end = base ? strstr(base, ".app/Contents/") : NULL;

    if (end)
        snprintf(path, room, "%.*s.app", (int)(end - base), base);
    return end != NULL;
}
#elif !defined(_WIN32)
/* A program that another AppImage starts, such as a file manager, has the variables of that one. */
static bool is_inside(const char *folder)
{
    char *real = realpath(folder, NULL);
    const char *base = SDL_GetBasePath();
    const size_t length = real ? strlen(real) : 0;
    const bool inside = real && base && !strncmp(base, real, length) && base[length] == '/';

    free(real);
    return inside;
}

const char *program_appimage(void)
{
    const char *path = getenv("APPIMAGE"), *mounted = getenv("APPDIR");

    return path && *path && (!mounted || is_inside(mounted)) ? path : NULL;
}
#endif

void portable_folder(char *folder, size_t room)
{
    const char *base = SDL_GetBasePath(), *beside = NULL;
#ifdef __APPLE__
    char app[1024];

    beside = program_app(app, sizeof app) ? app : NULL;
#elif !defined(_WIN32)
    beside = program_appimage();
#endif
    if (beside)
        snprintf(folder, room, "%.*s" PORTABLE, (int)(strrchr(beside, '/') ? strrchr(beside, '/') + 1 - beside : 0), beside);
    else
        snprintf(folder, room, "%s" PORTABLE, base ? base : "");
}

void player_folder(char *folder, size_t room)
{
    SDL_PathInfo info;

    portable_folder(folder, room);
    if (!SDL_GetPathInfo(folder, &info) || info.type != SDL_PATHTYPE_DIRECTORY)
        usual_folder(folder, room);
}
