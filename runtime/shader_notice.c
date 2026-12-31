#include "shader_notice.h"

#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>

#include "console.h"
#include "gpu/gpu.h"
#include "menu_texts.h"
#include "recomp_types.h"
#include "screen_text.h"

void shader_notice_paint(const SkipAddresses *game, uint32_t painter)
{
    /* What takes a moment only would flash. Once it is there it stays long enough to be read. */
    enum { AFTER = 400, SHOWN = 1500, FADE = 400, TOP = 10 };
    static Uint64 busy_since, shown_until;
    const Uint64 now = SDL_GetTicks();
    uint32_t all;
    const uint32_t left = gpu_shaders_left(&all);
    char text[64];

    if (!left)
        busy_since = 0;
    else if (!busy_since)
        busy_since = now;
    else if (now - busy_since >= AFTER)
        shown_until = SDL_max(shown_until > now ? shown_until : now + SHOWN, now + FADE);
    if (shown_until <= now)
        return;
    SDL_snprintf(text, sizeof text, "%s  %u%%", menu_text(T_COMPILING, console_language_of(MEM8(game->language))),
                 all > left ? 100 * (all - left) / all : left ? 0 : 100);
    /* Small letters cannot be read where a texel is a pixel. */
    screen_text_middle(game, painter, text, TOP, gpu_picture_scale() > 1 ? 0.8f : 1.0f, (int)(0x80 * SDL_min(shown_until - now, (Uint64)FADE) / FADE));
}
