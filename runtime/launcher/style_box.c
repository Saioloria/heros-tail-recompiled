#include "screens.h"

#include <math.h>

#include "../menu_texts.h"
#include "../more_options.h"
#include "../profiles.h"
#include "../settings.h"
#include "../style.h"

/* Asks how the game should look, before the computer is measured for it. The two examples are our own valley: the game's pictures are
 * the player's, and at that time there are none yet. */

enum { W = 1560, H = 832, CARD_W = 690, CARD_H = 584, PICTURE_W = 642, PICTURE_H = 361, EDGE = (CARD_W - PICTURE_W) / 2 };

static bool is_open;
static SDL_Texture *examples[2];

void style_box_open(void)
{
    static const SDL_FRect part = { 0, 0.22f, 0.52f, 0.52f };

    is_open = true;
    for (int i = 0; i < 2; i++) {
        SDL_Surface *example = scene_example(i, &part, 2 * PICTURE_W, 2 * PICTURE_H);

        examples[i] = example ? ui_picture(example) : NULL;
    }
}

bool style_box_is_open(void)
{
    return is_open;
}

/* Motes in the light. */
static void draw_motes(float x, float y, float strength)
{
    enum { MOTES = 14 };

    for (int i = 0; i < MOTES; i++) {
        const float at = ui_now() * (0.05f + 0.011f * (i % 5)) + 0.37f * i, rise = at - floorf(at);
        const float size = 7 + 5 * (i % 3), light = strength * sinf(SDL_PI_F * rise);

        ui_spot(x + PICTURE_W * (0.06f + 0.88f * fmodf(0.618f * i, 1)) + 16 * sinf(at * 9), y + PICTURE_H * (0.94f - 0.8f * rise), size, size,
                (SDL_FColor){ 1, 0.93f, 0.62f, light }, true);
    }
}

static bool draw_card(int number, float x, float y)
{
    static float near[2];
    const char *name = options_text(number ? T_AWAKENED : T_ORIGINAL, setting_language());
    const UiTouch touch = ui_touch(x, y, CARD_W, CARD_H, name, false);

    near[number] = ui_towards(near[number], touch.hot ? 1.0f : 0.0f, 9);
    if (touch.hot)
        ui_glow(x + CARD_W / 2, y + CARD_H / 2, CARD_W * 1.2f, CARD_H * 1.12f, 1);
    ui_push(x + CARD_W / 2, y + CARD_H / 2, 1 + 0.018f * near[number], 0, 1);
    ui_push(-CARD_W / 2, -CARD_H / 2, 1, 0, 1);
    ui_box(0, 0, CARD_W, CARD_H, touch.hot ? EDGE_GREEN : EDGE_WHITE, 61 + number);
    ui_picture_draw(examples[number], EDGE, EDGE, PICTURE_W, PICTURE_H, 0, 1);
    if (number)
        draw_motes(EDGE, EDGE, 0.5f + 0.4f * near[number]);
    ui_part(number ? KIT_EGG_OPEN : KIT_EGG_WHOLE, 92, 462, 1.15f + 0.08f * near[number]);
    ui_text(FONT_TITLE, 168, 426, ALIGN_LEFT, touch.hot ? INK_GOLD : INK_WHITE, name);
    ui_paragraph(FONT_TEXT, 168, 456, CARD_W - 196, INK_WHITE, tr(number ? L_ABOUT_OURS : L_ABOUT_PLAIN));
    ui_pop();
    ui_pop();
    return touch.chosen;
}

void draw_style_box(void)
{
    int chosen = -1;

    box_alone_open(W, H, EDGE_VIOLET, KIT_EGG_CRACKED, tr(L_STYLE_TITLE));
    for (int i = 0; i < 2; i++)
        if (draw_card(i, 60 + i * (CARD_W + 60), 82))
            chosen = i;
    ui_text_in(FONT_TEXT, W / 2, H - 106, W - 160, ALIGN_MIDDLE, INK_WHITE, tr(L_STYLE_LATER));
    box_hints(W / 2, H - 50, ALIGN_MIDDLE, &(BoxHint){ DOES_SELECT, tr(L_SELECT) }, 1);
    box_alone_close();
    /* There is no way around it, but the first one is what everybody knows. */
    if (ui_take_back())
        chosen = STYLE_ORIGINAL;
    if (chosen < 0)
        return;
    setting_change(SETTING_STYLE_ASKED, 1);
    profile_choose_style(chosen ? STYLE_AWAKENED : STYLE_ORIGINAL);
    is_open = false;
    for (int i = 0; i < 2; i++) {
        SDL_DestroyTexture(examples[i]);
        examples[i] = NULL;
    }
    box_alone_over();
}
