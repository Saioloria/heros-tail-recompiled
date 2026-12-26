#include "pointer.h"

#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "launcher/art.h"
#include "launcher/pointer_places.h"
#include "settings.h"

enum { SPARKLE_TIME = 75 };
static const int sizes[] = POINTER_SIZES;
static SDL_Cursor *own[POINTER_LOOKS], *systems[POINTER_LOOKS];
static bool opened;

/* One picture in every size: SDL takes the one that suits the screen. */
static SDL_Surface *picture(SDL_Surface *sheet, int number)
{
    SDL_Surface *first = NULL;
    int top = 0;

    for (size_t i = 0; i < SDL_arraysize(sizes); i++) {
        const SDL_Rect from = { number * sizes[i], top, sizes[i], sizes[i] };
        SDL_Surface *one = SDL_CreateSurface(sizes[i], sizes[i], sheet->format);

        top += sizes[i];
        if (!one)
            break;
        SDL_BlitSurface(sheet, &from, one, NULL);
        if (first) {
            SDL_AddSurfaceAlternateImage(first, one);
            SDL_DestroySurface(one);
        } else {
            first = one;
        }
    }
    return first;
}

static void open_own(void)
{
    SDL_CursorFrameInfo sparkles[POINTER_SPARKLES] = { { 0 } };
    int w = 0, h = 0;
    unsigned char *pixels = art_read(ART_POINTER_PNG, 4, &w, &h);
    SDL_Surface *sheet = pixels ? SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_RGBA32, pixels, 4 * w) : NULL;
    SDL_Surface *plain, *down;
    bool whole = sheet != NULL;

    if (sheet) {
        SDL_SetHint(SDL_HINT_MOUSE_DPI_SCALE_CURSORS, "1");
        SDL_SetSurfaceBlendMode(sheet, SDL_BLENDMODE_NONE);
        plain = picture(sheet, 0);
        down = picture(sheet, 1 + POINTER_SPARKLES);
        for (int i = 0; i < POINTER_SPARKLES; i++) {
            sparkles[i] = (SDL_CursorFrameInfo){ picture(sheet, 1 + i), SPARKLE_TIME };
            whole &= sparkles[i].surface != NULL;
        }
        if (whole && plain && down) {
            own[POINTER_PLAIN] = SDL_CreateColorCursor(plain, POINTER_TIP_X, POINTER_TIP_Y);
            own[POINTER_OVER] = SDL_CreateAnimatedCursor(sparkles, POINTER_SPARKLES, POINTER_TIP_X, POINTER_TIP_Y);
            own[POINTER_DOWN] = SDL_CreateColorCursor(down, POINTER_TIP_X, POINTER_TIP_Y);
        }
        SDL_DestroySurface(plain);
        SDL_DestroySurface(down);
        for (int i = 0; i < POINTER_SPARKLES; i++)
            SDL_DestroySurface(sparkles[i].surface);
    }
    for (int i = 0; i < POINTER_LOOKS; i++)
        if (!own[i])
            fprintf(stderr, "[POINTER] the system's is used: %s\n", SDL_GetError());
    SDL_DestroySurface(sheet);
    art_free(pixels);
}

void pointer_show(PointerLook look)
{
    SDL_Cursor *wanted;

    if (!opened) {
        opened = true;
        open_own();
        systems[POINTER_PLAIN] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_DEFAULT);
        systems[POINTER_OVER] = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_POINTER);
    }
    wanted = setting(SETTING_OWN_POINTER) ? own[look] : NULL;
    if (!wanted)
        wanted = systems[look] ? systems[look] : systems[POINTER_OVER];
    if (wanted && wanted != SDL_GetCursor())
        SDL_SetCursor(wanted);
}

void pointer_close(void)
{
    for (int i = 0; i < POINTER_LOOKS; i++) {
        SDL_DestroyCursor(own[i]);
        SDL_DestroyCursor(systems[i]);
    }
    memset(own, 0, sizeof own);
    memset(systems, 0, sizeof systems);
    opened = false;
}
