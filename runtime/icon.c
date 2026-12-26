#include "icon.h"

#include <stdio.h>

#include "launcher/art.h"

#ifdef _WIN32

/* Windows finds it in the program's file. */
void icon_give(SDL_Window *window)
{
    (void)window;
}

#else

#ifdef __APPLE__
#define PICTURE ART_ICON_MAC_PNG
#else
#define PICTURE ART_ICON_256_PNG
#endif

void icon_give(SDL_Window *window)
{
    size_t size;
    const unsigned char *data;
    SDL_Surface *icon;

#ifdef __APPLE__
    /* The app has it in every size, and this one would take its place in the Dock. */
    const char *base = SDL_GetBasePath();

    if (base && SDL_strstr(base, ".app/Contents/"))
        return;
#endif
    data = art_file(PICTURE, &size);
    icon = SDL_LoadPNG_IO(SDL_IOFromConstMem(data, size), true);
    if (!icon || !SDL_SetWindowIcon(window, icon))
        fprintf(stderr, "[WINDOW] no icon: %s\n", SDL_GetError());
    SDL_DestroySurface(icon);
}

#endif
