#include "button_shape.h"

#include <math.h>

#include <SDL3/SDL_stdinc.h>

#include "key_art.h"
#include "keys.h"
#include "menu_texts.h"
#include "prompt_shape.h"

/* The disc's coin has twelve sides and is this large. Its letter is 0.46 high. */
static const float MIDDLE = 0.446f, SIDE = 0.464f, HALF = 0.105f, DEPTH = 0.063f, LETTER = 0.46f;

typedef struct { ShapeColors body; uint32_t ground; } Look;

static const Look
    green = { { 0xFF52C23C, 0, 0xFF1F5E17, 0xFF1A4F13 }, 0xFF2B7D20 }, blue = { { 0xFF3F8EE8, 0, 0xFF143F7A, 0xFF10346A }, 0xFF1C559E },
    grey = { { 0xFFC4C8D2, 0, 0xFF666B78, 0xFF565B68 }, 0xFF7B8190 }, graphite = { { 0xFF565A66, 0xFF454853, 0xFF2A2C34, 0xFF9A9CA6 }, 0xFFF0F0F4 },
    key = { { 0xFFEFE8F0, 0xFFCDBFD6, 0xFF8D7B9E, 0xFF3E2620 }, 0xFF5E3A2E },
    white = { { 0xFFFFFFFF, 0xFFD6D6DE, 0xFF8A8A96, 0xFF0C0C10 }, PROMPT_DARK },
    cross = { { 0xFF6C9BEA, 0, 0xFF264A8C, 0 }, 0 }, circle = { { 0xFFEB5562, 0, 0xFF7E1C28, 0 }, 0 }, square = { { 0xFFE78BC9, 0, 0xFF84396C, 0 }, 0 };

/* What is meant on a mouse. */
static const uint32_t GOLD = 0xFFE4A700;

static void begin(Shape *shape, const Look *look)
{
    outline_begin(&shape->body);
    outline_begin(&shape->carved);
    shape->bevel = 0;
    shape->half = HALF;
    shape->depth = DEPTH;
    shape->colors = look->body;
}

static void coin(Shape *shape, const Look *look, const char *word)
{
    ShapePoint points[12];

    begin(shape, look);
    for (int i = 0; i < 12; i++) {
        const float angle = ((float)i + 0.5f) * SDL_PI_F / 6, far = SIDE / cosf(SDL_PI_F / 12);

        points[i] = (ShapePoint){ far * cosf(angle), MIDDLE + far * sinf(angle) };
    }
    outline_loop(&shape->body, points, 12, 0);
    outline_word(&shape->carved, word, 0, MIDDLE, 0.60f, LETTER, look->ground);
}

/* A plate with round corners, at least w wide and wider for a longer word. */
static void plate(Shape *shape, const Look *look, const char *word, float letters, float w, float h, float round, float bevel)
{
    float needs;

    begin(shape, look);
    shape->bevel = bevel;
    needs = outline_word(&shape->carved, word, 0, MIDDLE, 1.16f, letters, look->ground) + 0.34f;
    outline_round(&shape->body, 0, MIDDLE, SDL_max(w, needs), h, round, 3, 0);
}

/* Lines of a sign on a grid with its middle at 0, 0. */
typedef struct { int code; int count; signed char at[12][2]; float size, w; } Sign;

static const Sign signs[] = {
    { SDL_SCANCODE_SPACE, 8, { { -10, 2 }, { -10, -3 }, { 10, -3 }, { 10, 2 }, { 8, 2 }, { 8, -1 }, { -8, -1 }, { -8, 2 } }, 0.046f, 1.36f },
    { SDL_SCANCODE_LSHIFT, 7, { { 0, 6 }, { -6, 0 }, { -3, 0 }, { -3, -6 }, { 3, -6 }, { 3, 0 }, { 6, 0 } }, 0.043f, 0.93f },
    { SDL_SCANCODE_RSHIFT, 7, { { 0, 6 }, { -6, 0 }, { -3, 0 }, { -3, -6 }, { 3, -6 }, { 3, 0 }, { 6, 0 } }, 0.043f, 0.93f },
    { SDL_SCANCODE_RETURN, 9, { { -7, -1 }, { -2, 4 }, { -2, 1 }, { 3, 1 }, { 3, 6 }, { 6, 6 }, { 6, -3 }, { -2, -3 }, { -2, -6 } }, 0.045f, 0.93f },
    { SDL_SCANCODE_KP_ENTER, 9, { { -7, -1 }, { -2, 4 }, { -2, 1 }, { 3, 1 }, { 3, 6 }, { 6, 6 }, { 6, -3 }, { -2, -3 }, { -2, -6 } }, 0.045f, 0.93f },
    { SDL_SCANCODE_BACKSPACE, 7, { { -7, 0 }, { -1, 6 }, { -1, 2 }, { 7, 2 }, { 7, -2 }, { -1, -2 }, { -1, -6 } }, 0.042f, 0.93f },
    { SDL_SCANCODE_LEFT, 7, { { -7, 0 }, { -1, 6 }, { -1, 2 }, { 7, 2 }, { 7, -2 }, { -1, -2 }, { -1, -6 } }, 0.042f, 0.93f },
    { SDL_SCANCODE_RIGHT, 7, { { 7, 0 }, { 1, -6 }, { 1, -2 }, { -7, -2 }, { -7, 2 }, { 1, 2 }, { 1, 6 } }, 0.042f, 0.93f },
    { SDL_SCANCODE_UP, 7, { { 0, 7 }, { -6, 1 }, { -2, 1 }, { -2, -7 }, { 2, -7 }, { 2, 1 }, { 6, 1 } }, 0.042f, 0.93f },
    { SDL_SCANCODE_DOWN, 7, { { 0, -7 }, { 6, -1 }, { 2, -1 }, { 2, 7 }, { -2, 7 }, { -2, -1 }, { -6, -1 } }, 0.042f, 0.93f },
};

static bool carve_sign(Outline *carved, int code, float x, float y, float scale, uint32_t color, float *w)
{
    for (size_t i = 0; i < SDL_arraysize(signs); i++) {
        ShapePoint points[12];

        if (signs[i].code != code)
            continue;
        for (int k = 0; k < signs[i].count; k++)
            points[k] = (ShapePoint){ x + (float)signs[i].at[k][0] * signs[i].size * scale, y + (float)signs[i].at[k][1] * signs[i].size * scale };
        outline_loop(carved, points, signs[i].count, color);
        *w = signs[i].w;
        return true;
    }
    return false;
}

static void key_cap(Shape *shape, const ButtonWanted *wanted, const Look *look)
{
    static const float CORNER = 0.13f, BEVEL = 0.055f;
    char word[32];
    float w;

    begin(shape, look);
    if (carve_sign(&shape->carved, wanted->code, 0, MIDDLE, 1, look->ground, &w)) {
        shape->bevel = BEVEL;
        outline_round(&shape->body, 0, MIDDLE, w, 2 * SIDE, CORNER, 3, 0);
        return;
    }
    key_art_word(wanted->code, wanted->german, wanted->key_name, word, sizeof word);
    plate(shape, look, word, SDL_utf8strlen(word) > 1 ? 0.38f : LETTER, 2 * SIDE, 2 * SIDE, CORNER, BEVEL);
}

/* The button that is meant is lit, the other one dark. */
static void mouse(Shape *shape, int code, const Look *look, uint32_t lit)
{
    static const float W = 0.70f, H = 1.0f, ROUND = 0.33f, RIM = 0.075f, SPLIT = 0.10f, BUTTONS = 0.50f;
    const float high = MIDDLE + H / 2;
    const bool wheel = code == MOUSE_WHEEL_UP || code == MOUSE_WHEEL_DOWN;
    float unused;

    begin(shape, look);
    shape->bevel = 0.05f;
    outline_round(&shape->body, 0, MIDDLE, W, H, ROUND, 5, 0);
    for (int right = 0; right < 2; right++) {
        static Outline inner;
        ShapePoint points[64];
        int count;

        outline_begin(&inner);
        outline_round(&inner, 0, MIDDLE, W - 2 * RIM, H - 2 * RIM, ROUND - RIM, 5, 0);
        count = inner.start[1];
        SDL_memcpy(points, inner.at, sizeof *points * (size_t)count);
        count = shape_cut(points, count, 0, high - BUTTONS + 0.03f, 0, 1);
        count = shape_cut(points, count, right ? SPLIT : -SPLIT, 0, right ? 1.0f : -1.0f, 0);
        outline_loop(&shape->carved, points, count, code == (right ? MOUSE_RIGHT : MOUSE_LEFT) ? lit : look->ground);
    }
    outline_round(&shape->carved, 0, high - 0.27f, 0.11f, 0.26f, 0.055f, 3, code == MOUSE_MIDDLE || wheel ? lit : look->ground);
    if (wheel)
        carve_sign(&shape->carved, code == MOUSE_WHEEL_UP ? SDL_SCANCODE_UP : SDL_SCANCODE_DOWN, 0, MIDDLE - 0.20f, 0.55f, lit, &unused);
    else if (code == MOUSE_BACK || code == MOUSE_FORWARD)
        outline_word(&shape->carved, code == MOUSE_BACK ? "4" : "5", 0, MIDDLE - 0.20f, 0.4f, 0.28f, lit);
}

/* As thick as the disc's triangle, with nothing on it. */
static void playstation_shape(Shape *shape, int button)
{
    if (button == SDL_GAMEPAD_BUTTON_SOUTH) {
        static const float LONG = 0.46f, THICK = 0.105f;
        ShapePoint points[12];

        begin(shape, &cross);
        for (int i = 0; i < 4; i++) {
            /* Along one arm: its end and the corner to the next one. */
            const float angle = SDL_PI_F / 4 + (float)i * SDL_PI_F / 2, c = cosf(angle), s = sinf(angle);
            const float at[3][2] = { { LONG, -THICK }, { LONG, THICK }, { THICK, THICK } };

            for (int k = 0; k < 3; k++)
                points[3 * i + k] = (ShapePoint){ 1.18f * (at[k][0] * c - at[k][1] * s), MIDDLE + 1.18f * (at[k][0] * s + at[k][1] * c) };
        }
        outline_loop(&shape->body, points, 12, 0);
    } else if (button == SDL_GAMEPAD_BUTTON_EAST) {
        begin(shape, &circle);
        outline_round(&shape->body, 0, MIDDLE, 0.96f, 0.96f, 0.48f, 6, 0);
        outline_round(&shape->body, 0, MIDDLE, 0.60f, 0.60f, 0.30f, 6, 0);
    } else {
        begin(shape, &square);
        outline_round(&shape->body, 0, MIDDLE, 0.88f, 0.88f, 0, 0, 0);
        outline_round(&shape->body, 0, MIDDLE, 0.54f, 0.54f, 0, 0, 0);
    }
}

static uint32_t darker(uint32_t color, float part)
{
    uint32_t out = 0xFF000000;

    for (int shift = 0; shift < 24; shift += 8)
        out |= (uint32_t)((float)(color >> shift & 0xFF) * part) << shift;
    return out;
}

/* One of Kenney's in one piece, with what is on it carved in. Several pieces would float beside each other, and Enter has a
 * corner less, where its arrow would be on the back. */
static bool prompt_button(const ButtonWanted *wanted, Shape *shape)
{
    static const float SIZE = 2 * SIDE / PROMPT_KEY;
    static PromptShape prompt;
    const bool enter = wanted->kind == BUTTONS_KEYS && (wanted->code == SDL_SCANCODE_RETURN || wanted->code == SDL_SCANCODE_KP_ENTER);
    float x, y;

    if (enter || !prompt_shape(wanted, &prompt) || prompt.bodies > 1)
        return false;
    begin(shape, &white);
    if (prompt.color != 0xFFFFFFFF)
        shape->colors = (ShapeColors){ prompt.color, darker(prompt.color, 0.8f), darker(prompt.color, 0.45f), white.body.wall };
    shape->bevel = 0.045f;
    x = -(prompt.low[0] + prompt.high[0]) / 2 * SIZE;
    y = MIDDLE - (prompt.low[1] + prompt.high[1]) / 2 * SIZE;
    for (int i = 0; i < prompt.loops; i++) {
        const int from = prompt.start[i];

        outline_curve(prompt.part[i] == PROMPT_INK ? &shape->carved : &shape->body, &prompt.lines[from], prompt.start[i + 1] - from, SIZE, x, y, PROMPT_DARK);
    }
    outline_simplify(&shape->body, 0, 0.003f);
    outline_simplify(&shape->carved, 0, 0.003f);
    return true;
}

DiscButton button_shape(const ButtonWanted *wanted, Shape *shape)
{
    const ButtonKind kind = wanted->kind;
    const bool shapes = kind == BUTTONS_PLAYSTATION || kind == BUTTONS_PLAYSTATION_4 || kind == BUTTONS_PLAYSTATION_5;
    const int button = wanted->code - 1;
    char word[32];

    if (!wanted->classic && prompt_button(wanted, shape))
        return DISC_NOTHING;
    if (kind == BUTTONS_KEYS) {
        const Look *look = wanted->classic ? &key : &white;

        if (wanted->code >= MOUSE_LEFT)
            mouse(shape, wanted->code, look, wanted->classic ? GOLD : PROMPT_RED);
        else
            key_cap(shape, wanted, look);
        return DISC_NOTHING;
    }
    menu_pad_text(wanted->code, kind, LANGUAGE_ENGLISH, word, sizeof word);
    if (button >= SDL_GAMEPAD_BUTTON_SOUTH && button <= SDL_GAMEPAD_BUTTON_NORTH) {
        if (shapes && button == SDL_GAMEPAD_BUTTON_NORTH)
            return DISC_TRIANGLE;
        if (shapes) {
            playstation_shape(shape, button);
            return DISC_NOTHING;
        }
        if (word[0] == 'B' && kind != BUTTONS_SWITCH)
            return DISC_B;
        if (word[0] == 'Y' && kind != BUTTONS_SWITCH && kind != BUTTONS_GAMECUBE)
            return DISC_Y;
        coin(shape, kind == BUTTONS_SWITCH ? &graphite : word[0] == 'A' ? &green : kind == BUTTONS_GAMECUBE ? &grey : &blue, word);
        return DISC_NOTHING;
    }
    if (button >= SDL_GAMEPAD_BUTTON_DPAD_UP && button <= SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
        static const int arrows[4] = { SDL_SCANCODE_UP, SDL_SCANCODE_DOWN, SDL_SCANCODE_LEFT, SDL_SCANCODE_RIGHT };
        float unused;

        coin(shape, &graphite, "");
        carve_sign(&shape->carved, arrows[button - SDL_GAMEPAD_BUTTON_DPAD_UP], 0, MIDDLE, 0.9f, graphite.ground, &unused);
        return DISC_NOTHING;
    }
    if (button == SDL_GAMEPAD_BUTTON_LEFT_STICK || button == SDL_GAMEPAD_BUTTON_RIGHT_STICK) {
        const bool left = button == SDL_GAMEPAD_BUTTON_LEFT_STICK;

        coin(shape, &graphite, shapes ? left ? "L3" : "R3" : left ? "LS" : "RS");
        return DISC_NOTHING;
    }
    if (kind == BUTTONS_SWITCH && (button == SDL_GAMEPAD_BUTTON_BACK || button == SDL_GAMEPAD_BUTTON_START))
        coin(shape, &graphite, button == SDL_GAMEPAD_BUTTON_BACK ? "-" : "+");
    else
        plate(shape, &graphite, word, 0.32f, 1.0f, 0.62f, 0.16f, 0.045f);
    return DISC_NOTHING;
}
