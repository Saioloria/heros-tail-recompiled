#include "links.h"

#include <stdio.h>

#include <SDL3/SDL_error.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_misc.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>

#include "button_pictures.h"
#include "gpu/gpu.h"
#include "rate_display.h"
#include "widescreen.h"

enum { HEIGHT = 40, FREE = 14, EDGE = 2, LOGO = 32, LOGO_FREE = (HEIGHT - LOGO) / 2, TEXT_LEFT = LOGO_FREE + LOGO + 6 };
static const struct { const char *logo, *name, *address; int width; } links[LINKS] = {
    [LINK_GITHUB] = { BUTTON_PICTURES_GITHUB, "Source Code", LINK_GITHUB_ADDRESS, 148 },
    [LINK_DISCORD] = { BUTTON_PICTURES_DISCORD, "Project Discord", LINK_DISCORD_ADDRESS, 168 }
};

static Uint64 seen;
static Link chosen = LINKS;

LinkPlace link_place(Link link)
{
    const int beside = widescreen_beside(), w = links[link].width;

    return (LinkPlace){ link == LINK_GITHUB ? FREE - beside : 640 + beside - FREE - w, 480 - FREE - HEIGHT, w, HEIGHT };
}

void links_shown(Link now)
{
    seen = SDL_GetTicks();
    chosen = now;
}

static void SDLCALL open_page(void *address)
{
    fprintf(stderr, "[MENU] opens %s\n", (const char *)address);
    /* A test has no window and opens none. */
    if (!SDL_getenv("RECOMP_HEADLESS") && !SDL_OpenURL(address))
        fprintf(stderr, "[MENU] cannot open it: %s\n", SDL_GetError());
}

void link_open(Link link)
{
    SDL_RunOnMainThread(open_page, (void *)links[link].address, false);
}

static void paint(const SkipAddresses *game, uint32_t painter, Link link)
{
    /* Red is in the lowest byte, and 0x80 is full. */
    enum { WHITE = 0x808080, GOLD = 0x2A6C80, PLATE = 0x5C140A10, PLATE_CHOSEN = 0x70381430 };
    const uint32_t frame = 0x80000000u | WHITE;
    const LinkPlace at = link_place(link);

    rate_display_fill(game, painter, at.x, at.y, at.w, at.h, link == chosen ? PLATE_CHOSEN : PLATE);
    rate_display_fill(game, painter, at.x, at.y, at.w, EDGE, frame);
    rate_display_fill(game, painter, at.x, at.y + at.h - EDGE, at.w, EDGE, frame);
    rate_display_fill(game, painter, at.x, at.y, EDGE, at.h, frame);
    rate_display_fill(game, painter, at.x + at.w - EDGE, at.y, EDGE, at.h, frame);
    rate_display_write(game, painter, links[link].logo, at.x + LOGO_FREE + 1, at.y + LOGO_FREE, 1, WHITE);
    rate_display_write(game, painter, links[link].name, at.x + TEXT_LEFT, at.y + 10, gpu_picture_scale() > 1 ? 0.95f : 1.0f, link == chosen ? GOLD : WHITE);
}

void links_paint(const SkipAddresses *game, uint32_t painter)
{
    enum { GONE = 100 };

    for (int link = 0; seen && SDL_GetTicks() - seen <= GONE && link < LINKS; link++)
        paint(game, painter, (Link)link);
}
