#include "boxes.h"

#include <math.h>

#include "../gamepads.h"
#include "../menu_texts.h"
#include "texts.h"

enum { TABS_X = 84, TABS_W = 420, RIGHT_X = 536, RIGHT_W = 1300, TOP = 176, HIGH = 736, TAB_H = 74 };

static const SDL_FColor plain = { 1, 1, 1, 1 }, dim = { 0.55f, 0.50f, 0.62f, 0.75f };
static float popped = 1;
static struct { bool open, over; int focus; float t; } alone;
static const char *about;
/* What the hints below the boxes say. */
static bool changes, removes, waits;
static bool waits_for_button, tab_chosen;
static struct {
    float at, goal;             /* how far it is moved, and how far it is going to be */
    float below;
    int count, line, wanted, followed;
    bool open, pushed;
} list;

void box_list_top(void)
{
    SDL_zero(list);
    list.followed = -1;
}

void boxes_pop(void)
{
    popped = 0;
    box_list_top();
}

bool boxes_tab_chosen(void)
{
    return tab_chosen;
}

/* From 0 to 1, a little beyond on the way. */
static float bounce(float t)
{
    const float u = t - 1;

    return 1 + 2.2f * u * u * u + 1.2f * u * u;
}

static float grow(float *value, float delay)
{
    *value = ui_step() > 0 ? SDL_min(1 + delay, *value + ui_step() / 0.34f) : 1 + delay;
    return SDL_clamp(*value - delay, 0.0f, 1.0f);
}

/* What follows pops up around the middle of this box. */
static void pop_from(float x, float y, float w, float h, float t)
{
    const float size = t < 1 ? 0.86f + 0.14f * bounce(t) : 1, cx = x + w / 2, cy = y + h / 2;

    ui_push(cx * (1 - size), cy * (1 - size), size, 0, SDL_min(1.0f, t * 1.8f));
}

void box_gem(float x, float y, float scale)
{
    const int frame = (int)(ui_now() * 14) % 12;

    ui_part((KitPart)(KIT_GEM_0 + frame), x, y + 2.5f * sinf(ui_now() * 3.2f), scale);
}

int boxes_open(KitPart icon, const char *title, const BoxTab *tabs, int count, int open, const char *heading)
{
    const float t = grow(&popped, 0.18f);
    const int before = open;
    /* More than eight stand closer together. */
    const float tab_h = SDL_min((float)TAB_H, (HIGH - 130.0f) / (float)count);

    about = NULL;
    changes = removes = waits = waits_for_button = tab_chosen = false;
    pop_from(TABS_X, TOP, TABS_W, HIGH, SDL_min(1.0f, popped));
    ui_box(TABS_X, TOP, TABS_W, HIGH, EDGE_WHITE, 11 + icon);
    ui_wide_part(KIT_PLATE, TABS_X + TABS_W / 2, TOP + 6, TABS_W - 10, 1.06f, plain);
    ui_part(icon, TABS_X + 58, TOP - 4, 1.12f);
    ui_text_in(FONT_TITLE, TABS_X + 118, TOP + 6, TABS_W - 160, ALIGN_LEFT, INK_WHITE, title);
    for (int i = 0; i < count; i++) {
        const float y = TOP + 112 + (float)i * tab_h;
        const UiTouch touch = tabs[i].off ? (UiTouch){ 0 } : ui_touch(TABS_X + 18, y - tab_h / 2, TABS_W - 36, tab_h, tabs[i].text, false);
        float size;

        if (touch.chosen || touch.keyed)
            open = i;
        tab_chosen |= touch.chosen;
        if (touch.hot)
            ui_glow(TABS_X + TABS_W / 2, y, TABS_W - 30, 54, 1);
        else if (open == i)
            ui_glow(TABS_X + TABS_W / 2, y, TABS_W - 90, 40, 0.45f);
        /* Stones and eggs are larger than icons, gems smaller. */
        size = (open == i ? 0.72f : 0.62f) * (tabs[i].shine ? 0.62f : tabs[i].icon >= KIT_ICON_PLAY ? 1 : tabs[i].icon >= KIT_GEM_0 ? 1.35f : 0.82f);
        ui_part_as(tabs[i].icon, TABS_X + 66, y, size, 0, tabs[i].off ? dim : plain);
        if (tabs[i].shine)
            ui_part_as(KIT_SMALL_STONE_LIGHT, TABS_X + 66, y, size, 0, *tabs[i].shine);
        ui_text_in(FONT_ROW, TABS_X + 112, y, TABS_W - 140, ALIGN_LEFT, tabs[i].off ? INK_FADED : open == i ? INK_GOLD : INK_WHITE, tabs[i].text);
    }
    if (open != before || tab_chosen)
        box_list_top();
    ui_pop();
    pop_from(RIGHT_X, TOP, RIGHT_W, HIGH, t);
    ui_box(RIGHT_X, TOP, RIGHT_W, HIGH, EDGE_VIOLET, 23 + icon);
    if (heading) {
        ui_text(FONT_TITLE, LINES_X, TOP + 58, ALIGN_LEFT, INK_GOLD, heading);
        ui_line(LINES_X - 10, TOP + 92, LINES_X + LINES_W + 10, TOP + 92, 2, INK_FADED);
    }
    return open;
}

void box_removes(void)
{
    removes = true;
}

void box_waits(bool for_button)
{
    waits = true;
    waits_for_button = for_button;
}

void boxes_close(void)
{
    BoxHint hints[4];
    int count = 0;

    if (about) {
        ui_line(LINES_X - 10, LINES_END + 2, LINES_X + LINES_W + 10, LINES_END + 2, 2, INK_FADED);
        ui_paragraph(FONT_SMALL, LINES_X, LINES_END + 6, LINES_W, INK_VIOLET, about);
    }
    ui_pop();
    if (!waits)
        hints[count++] = (BoxHint){ DOES_SELECT, tr(L_SELECT) };
    if (changes && !waits)
        hints[count++] = (BoxHint){ DOES_CHANGE, tr(L_CHANGE) };
    if (removes && !waits)
        hints[count++] = (BoxHint){ DOES_REMOVE, tr(L_REMOVE) };
    hints[count++] = (BoxHint){ DOES_BACK, tr(waits ? L_CANCEL : L_BACK) };
    box_hints(STAGE_W - 84, 976, ALIGN_RIGHT, hints, count);
}

enum { LIST_TOP = LINES_Y + 36, LIST_LAST = LINES_END - 44 };

/* How far the list can be moved. */
static float most_of(void)
{
    return SDL_max(0.0f, (list.count - 1) * LINE_H - (LIST_LAST - LIST_TOP - list.below));
}

void box_list_open(int count, float below)
{
    float most;

    list.count = count;
    list.below = below;
    most = most_of();
    list.open = true;
    list.wanted = -1;
    list.goal = SDL_clamp(list.goal - ui_wheel() * LINE_H * 1.5f, 0.0f, most);
    list.at = ui_towards(list.at, list.goal, 14);
    ui_band(LINES_Y + below, LINES_END - 6, fabsf(list.at - list.goal) > 0.5f);
}

float box_list_line(int number)
{
    const float y = LIST_TOP + list.below + number * LINE_H - list.at;

    if (list.pushed)
        ui_pop();
    /* They fade away at both ends. */
    ui_push(0, 0, 1, 0, SDL_clamp((y - LINES_Y - list.below) / 34, 0.0f, 1.0f) * SDL_clamp((LINES_END - 8 - y) / 34, 0.0f, 1.0f));
    list.pushed = true;
    list.line = number;
    return y;
}

void box_list_close(void)
{
    enum { BAR_X = LINES_X + LINES_W + 36, BAR_END = LINES_END - 30 };
    const float most = most_of(), bar_top = LINES_Y + list.below + 24;

    if (list.pushed)
        ui_pop();
    list.open = list.pushed = false;
    ui_band(0, 0, false);
    /* Only when something else is chosen, or the wheel would be stopped by it. */
    if (list.wanted >= 0 && list.wanted != list.followed) {
        const float there = list.wanted * LINE_H;

        list.goal = SDL_clamp(list.goal, SDL_max(0.0f, there - (LIST_LAST - LIST_TOP - list.below)), SDL_min(there, most));
    }
    list.followed = list.wanted;
    if (most <= 0)
        return;
    ui_line(BAR_X, bar_top, BAR_X, BAR_END, 4, INK_FADED);
    ui_part(KIT_DOT_ON, BAR_X, bar_top + (BAR_END - bar_top) * list.at / most, 1.15f);
}

void box_follow(const UiTouch *touch)
{
    if (list.open && touch->hot && touch->keyed)
        list.wanted = list.line;
}

void box_alone_open(float w, float h, UiEdge edge, KitPart icon, const char *title)
{
    const float x = (STAGE_W - w) / 2, y = (STAGE_H - h) / 2 + BOX_LOWER;

    if (!alone.open) {
        alone.open = true;
        alone.t = 0;
        alone.focus = ui_new_page(0);
    }
    ui_shadow(0, 0, STAGE_W, STAGE_H, 0.45f * SDL_min(1.0f, alone.t * 2), 0);
    pop_from(x, y, w, h, grow(&alone.t, 0));
    ui_box(x, y, w, h, edge, 31 + (int)edge);
    ui_wide_part(KIT_PLATE, STAGE_W / 2.0f, y + 4, SDL_max(420.0f, ui_text_width(FONT_TITLE, title) + 210), 1.06f, plain);
    ui_part(icon, STAGE_W / 2.0f - ui_text_width(FONT_TITLE, title) / 2 - 34, y - 4, 1.1f);
    ui_text(FONT_TITLE, STAGE_W / 2.0f + 30, y + 4, ALIGN_MIDDLE, INK_WHITE, title);
    ui_push(x, y, 1, 0, 1);
}

void box_alone_close(void)
{
    ui_pop();
    ui_pop();
}

float box_next_line(float *y, UiFont font, bool heading)
{
    const float high = ui_font_size(font) * (heading ? 1.0f : 1.5f);

    *y += high;
    return *y - high / 2;
}

float box_gap(void)
{
    return ui_font_size(FONT_TEXT);
}

enum { MESSAGE_W = 980, MESSAGE_X = 65, MESSAGE_INSIDE = MESSAGE_W - 2 * MESSAGE_X, MESSAGE_TOP = 88, MESSAGE_BUTTON = 400 };

/* Returns where it ends. Without `seen` it is only looked how high it is. */
static float say(const BoxMessage *message, bool seen)
{
    float y = MESSAGE_TOP, middle;

    if (message->heading) {
        middle = box_next_line(&y, FONT_ROW, true);
        if (seen)
            ui_text_in(FONT_ROW, MESSAGE_X, middle, MESSAGE_INSIDE, ALIGN_LEFT, INK_GOLD, message->heading);
    }
    if (message->line) {
        middle = box_next_line(&y, FONT_TEXT, false);
        if (seen)
            ui_text_in(FONT_TEXT, MESSAGE_X, middle, MESSAGE_INSIDE, ALIGN_LEFT, INK_WHITE, message->line);
    }
    if (message->bar) {
        y += box_gap() + BAR_H;
        if (seen)
            ui_bar(MESSAGE_W / 2, y - BAR_H / 2, MESSAGE_INSIDE, *message->bar);
        y += box_gap() / 2;
    }
    if (message->below_bar) {
        middle = box_next_line(&y, FONT_TEXT, false);
        if (seen)
            ui_text_in(FONT_TEXT, MESSAGE_X, middle, MESSAGE_INSIDE, ALIGN_LEFT, INK_WHITE, message->below_bar);
    }
    if (message->text)
        y += ui_paragraph(FONT_TEXT, MESSAGE_X, y, MESSAGE_INSIDE, seen ? INK_WHITE : INK_COUNT, message->text);
    if (message->detail)
        y += ui_paragraph(FONT_SMALL, MESSAGE_X, y, MESSAGE_INSIDE, seen ? INK_FADED : INK_COUNT, message->detail);
    return y;
}

float box_message_open(UiEdge edge, KitPart icon, const char *title, const BoxMessage *message)
{
    const float buttons = say(message, false) + box_gap() + BUTTON_H / 2;

    box_alone_open(MESSAGE_W, buttons + BUTTON_H, edge, icon, title);
    say(message, true);
    return buttons;
}

static float place_of(int place)
{
    return MESSAGE_X + MESSAGE_BUTTON / 2 + place * (MESSAGE_INSIDE - MESSAGE_BUTTON);
}

bool box_message_button(float y, int place, const char *text)
{
    return box_alone_button(place_of(place), y, MESSAGE_BUTTON, text);
}

bool box_message_back(float y, int place, const char *text)
{
    return box_alone_back(place_of(place), y, MESSAGE_BUTTON, text);
}

void box_alone_over(void)
{
    alone.over = true;
}

void boxes_begin(void)
{
    if (alone.over && alone.open)
        ui_new_page(alone.focus);
    if (alone.over)
        alone.open = alone.over = false;
}

void box_caption(float y, const char *caption, bool hot, bool off)
{
    if (hot) {
        ui_glow(LINES_X + LINES_W / 2, y, LINES_W + 60, 50, 1);
        box_gem(LINES_X - 28, y, 0.72f);
    }
    ui_text_in(FONT_ROW, LINES_X + 14, y, LINES_W * 0.52f, ALIGN_LEFT, off ? INK_FADED : INK_WHITE, caption);
}

void box_heading(float y, const char *text)
{
    const float w = ui_text(FONT_TEXT, LINES_X, y + 8, ALIGN_LEFT, INK_GOLD, text);

    ui_line(LINES_X + w + 22, y + 9, LINES_X + LINES_W, y + 9, 2, INK_FADED);
}

/* One that takes left and right. */
static UiTouch line(float y, const char *caption, bool off)
{
    const UiTouch touch = off ? (UiTouch){ 0 } : ui_touch(LINES_X - 24, y - LINE_H / 2.0f, LINES_W + 48, LINE_H, caption, true);

    changes |= touch.hot;
    box_follow(&touch);
    box_caption(y, caption, touch.hot, off);
    return touch;
}

/* Where the value of a line is written. */
enum { VALUE_X = LINES_X + LINES_W - 250, VALUE_W = 360 };

static int side_of(const UiTouch *touch)
{
    if (touch->step)
        return touch->step;
    if (!touch->chosen)
        return 0;
    return touch->x >= 0 && touch->x < VALUE_X - LINES_X + 24 && touch->x > VALUE_X - LINES_X + 24 - VALUE_W / 2.0f - 40 ? -1 : 1;
}

BoxChange box_value(float y, const char *caption, const char *value, int at, int count, bool off)
{
    const UiTouch touch = line(y, caption, off);
    const bool dots = count > 1 && count <= 12;
    const float middle = dots ? y - 7 : y, nudge = touch.hot ? 3 * sinf(ui_now() * 6) : 0;

    ui_text_in(FONT_ROW, VALUE_X, middle, VALUE_W - 10, ALIGN_MIDDLE, off ? INK_FADED : INK_GOLD, value);
    if (count > 1) {
        ui_part_as(KIT_ARROW, VALUE_X - VALUE_W / 2.0f - 22 - nudge, middle, touch.hot ? -0.92f : -0.74f, 0, off ? dim : plain);
        ui_part_as(KIT_ARROW, VALUE_X + VALUE_W / 2.0f + 22 + nudge, middle, touch.hot ? 0.92f : 0.74f, 0, off ? dim : plain);
    }
    for (int i = 0; dots && i < count; i++)
        ui_part_as(i == at ? KIT_DOT_ON : KIT_DOT_OFF, VALUE_X + (i - (count - 1) / 2.0f) * 22, y + 23, i == at ? 0.66f : 0.52f, 0, off ? dim : plain);
    return (BoxChange){ touch.hot, side_of(&touch) };
}

BoxChange box_switch(float y, const char *caption, const char *value, bool on, bool off)
{
    const UiTouch touch = line(y, caption, off);

    ui_part_as(on ? KIT_TOGGLE_ON : KIT_TOGGLE_OFF, VALUE_X - 60, y, touch.hot ? 0.98f : 0.90f, 0, off ? dim : plain);
    ui_text(FONT_ROW, VALUE_X + 18, y, ALIGN_LEFT, off ? INK_FADED : on ? INK_GREEN : INK_WHITE, value);
    /* A switch has two sides: left is off, right is on. */
    if (touch.chosen || (touch.step && (touch.step > 0) != on))
        ui_says(on ? SOUND_SWITCH_OFF : SOUND_SWITCH_ON);
    if (touch.step)
        return (BoxChange){ touch.hot, (touch.step > 0) != on ? touch.step : 0 };
    return (BoxChange){ touch.hot, !touch.chosen ? 0 : on ? -1 : 1 };
}

UiTouch box_line(float y, KitPart icon, const char *caption, const char *value, UiInk ink, bool off)
{
    const bool dot = icon == KIT_DOT_ON || icon == KIT_DOT_OFF, with_icon = dot || icon >= KIT_ICON_PLAY;
    UiTouch touch;

    ui_push(with_icon ? 66 : 0, 0, 1, 0, 1);
    touch = off ? (UiTouch){ 0 } : ui_touch(LINES_X - 24 - (with_icon ? 66 : 0), y - LINE_H / 2.0f, LINES_W + 48, LINE_H, caption, false);
    box_follow(&touch);
    if (touch.hot) {
        ui_glow(LINES_X + LINES_W / 2 - (with_icon ? 66 : 0), y, LINES_W + 60, 52, 1);
        box_gem(LINES_X - 28 - (with_icon ? 66 : 0), y, 0.72f);
    }
    if (dot)
        ui_part_as(KIT_DOT_ON, LINES_X - 24, y, 1.15f, 0, icon == KIT_DOT_ON ? plain : (SDL_FColor){ 0.24f, 0.20f, 0.34f, 0.95f });
    else if ((int)icon == BOX_DISCORD)
        ui_discord(LINES_X - 24, y, touch.hot ? 60 : 56);
    else if (with_icon)
        ui_part_as(icon, LINES_X - 24, y, touch.hot ? 0.66f : 0.60f, 0, off ? dim : plain);
    ui_text_in(FONT_ROW, LINES_X + 14, y, LINES_W * (value ? 0.56f : 0.90f), ALIGN_LEFT, off ? INK_FADED : INK_WHITE, caption);
    ui_pop();
    if (value)
        ui_text_in(FONT_ROW, LINES_X + LINES_W - 14, y, LINES_W * 0.40f, ALIGN_RIGHT, off ? INK_FADED : ink, value);
    return touch;
}

UiTouch box_door(float y, const char *caption, const char *value)
{
    const UiTouch touch = ui_touch(LINES_X - 24, y - LINE_H / 2.0f, LINES_W + 48, LINE_H, caption, false);
    const float nudge = touch.hot ? 3 * sinf(ui_now() * 6) : 0;

    box_follow(&touch);
    box_caption(y, caption, touch.hot, false);
    if (value)
        ui_text_in(FONT_ROW, VALUE_X, y, VALUE_W - 10, ALIGN_MIDDLE, INK_GOLD, value);
    ui_part_as(KIT_ARROW, VALUE_X + VALUE_W / 2.0f + 22 + nudge, y, touch.hot ? 0.92f : 0.74f, 0, plain);
    return touch;
}

void box_about(const char *text)
{
    about = text;
}

/* The shapes on the buttons of a PlayStation: cross, circle, square, triangle. */
static void draw_shape(float x, float y, int which)
{
    static const float lines[4][4][4] = {
        { { -9, -9, 9, 9 }, { -9, 9, 9, -9 } }, { { 0 } },
        { { -10, -10, 10, -10 }, { 10, -10, 10, 10 }, { 10, 10, -10, 10 }, { -10, 10, -10, -10 } },
        { { 0, -12, 12, 8 }, { 12, 8, -12, 8 }, { -12, 8, 0, -12 } }
    };

    for (int i = 0; which != 1 && i < 4; i++)
        if (lines[which][i][0] != lines[which][i][2] || lines[which][i][1] != lines[which][i][3])
            ui_line(x + lines[which][i][0], y + lines[which][i][1], x + lines[which][i][2], y + lines[which][i][3], 5, INK_BURNT);
    for (int i = 0; which == 1 && i < 16; i++) {
        const float a = i * 2 * SDL_PI_F / 16, b = (i + 1) * 2 * SDL_PI_F / 16;

        ui_line(x + 11 * cosf(a), y + 11 * sinf(a), x + 11 * cosf(b), y + 11 * sinf(b), 4, INK_BURNT);
    }
}

static float draw_wide_key(float x, float y, const char *name)
{
    const float w = ui_text_width(FONT_SMALL, name) + 44;

    ui_wide_part(KIT_WIDE_KEY, x, y, w, 0.72f, plain);
    ui_text(FONT_SMALL, x, y - 3, ALIGN_MIDDLE, INK_BURNT, name);
    return w;
}

float box_pad_button(float x, float y, int code, SDL_GamepadType type)
{
    static const SDL_FColor xbox[4] = { { 0.55f, 0.95f, 0.35f, 1 }, { 1, 0.42f, 0.38f, 1 }, { 0.45f, 0.68f, 1, 1 }, { 1, 0.86f, 0.32f, 1 } };
    static const SDL_FColor playstation[4] = { { 0.60f, 0.80f, 1, 1 }, { 1, 0.62f, 0.62f, 1 }, { 1, 0.72f, 0.92f, 1 }, { 0.52f, 0.95f, 0.78f, 1 } };
    /* Up, down, left, right. */
    static const float turns[4] = { -90, 90, 180, 0 };
    const ButtonKind kind = gamepads_kind(type);
    const bool shapes = kind == BUTTONS_PLAYSTATION || kind == BUTTONS_PLAYSTATION_4 || kind == BUTTONS_PLAYSTATION_5;
    const int button = code - 1;
    char name[48];

    menu_pad_text(code, kind, setting_language(), name, sizeof name);
    if (button >= SDL_GAMEPAD_BUTTON_SOUTH && button <= SDL_GAMEPAD_BUTTON_NORTH) {
        ui_part_as(KIT_ROUND, x, y, 0.86f, 0, shapes ? playstation[button] : kind == BUTTONS_SWITCH ? plain : xbox[button]);
        if (shapes)
            draw_shape(x, y - 1, button);
        else
            ui_text(FONT_TEXT, x, y - 1, ALIGN_MIDDLE, INK_BURNT, name);
        return 56;
    }
    if (button >= SDL_GAMEPAD_BUTTON_DPAD_UP && button <= SDL_GAMEPAD_BUTTON_DPAD_RIGHT) {
        ui_part(KIT_ROUND, x, y, 0.86f);
        ui_part_as(KIT_ARROW, x, y - 1, 0.50f, turns[button - SDL_GAMEPAD_BUTTON_DPAD_UP], plain);
        return 56;
    }
    if (code >= PAD_LEFT_TRIGGER || button == SDL_GAMEPAD_BUTTON_LEFT_SHOULDER || button == SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER) {
        ui_part(code >= PAD_LEFT_TRIGGER ? KIT_TRIGGER : KIT_BUMPER, x, y, 0.78f);
        ui_text_in(FONT_SMALL, x, y + (code >= PAD_LEFT_TRIGGER ? 4 : -1), 46, ALIGN_MIDDLE, INK_BURNT, name);
        return code >= PAD_LEFT_TRIGGER ? 56 : 78;
    }
    return draw_wide_key(x, y, name);
}

/* A key or a button from x on. Returns how wide it is. */
static float draw_key(float x, float y, BoxKey key)
{
    static const SDL_GamepadButton buttons[] = {
        [DOES_SELECT] = SDL_GAMEPAD_BUTTON_SOUTH, [DOES_BACK] = SDL_GAMEPAD_BUTTON_EAST, [DOES_REMOVE] = SDL_GAMEPAD_BUTTON_WEST
    };
    const char *name = key == DOES_SELECT ? "Enter" : key == DOES_REMOVE ? tr(L_DELETE_KEY) : "Esc";
    float w;

    if (key != DOES_CHANGE && ui_with_pad() && !waits_for_button)
        return box_pad_button(x + 26, y, buttons[key] + 1, ui_pad_type());
    if (key != DOES_CHANGE) {
        w = ui_text_width(FONT_SMALL, name) + 44;
        draw_wide_key(x + w / 2, y, name);
        return w;
    }
    if (ui_with_pad()) {
        ui_part_as(KIT_ARROW, x + 16, y, -0.62f, 0, plain);
        ui_part_as(KIT_ARROW, x + 46, y, 0.62f, 0, plain);
        return 64;
    }
    ui_part(KIT_KEY, x + 24, y, 0.70f);
    ui_part(KIT_KEY, x + 76, y, 0.70f);
    ui_part_as(KIT_ARROW, x + 23, y - 3, -0.44f, 0, plain);
    ui_part_as(KIT_ARROW, x + 77, y - 3, 0.44f, 0, plain);
    return 102;
}

/* With `keys` it shows the button of a controller beside its text, which is as large with it as without. */
static bool draw_button(float x, float y, float w, const char *text, bool keys, BoxKey key)
{
    enum { KEY_W = 52, KEY_ROOM = KEY_W + 12 };
    const UiTouch touch = ui_touch(x - w / 2, y - BUTTON_H / 2, w, BUTTON_H, text, false);
    const bool shown = keys && (touch.hot || key == DOES_BACK);
    const float room = keys ? w - 56 - KEY_ROOM : w - 84, wide = SDL_min(room, ui_text_width(FONT_ROW, text));

    if (touch.hot)
        ui_glow(x, y, w * 1.12f, 96, 1);
    ui_push(x, y, touch.hot ? 1.04f : 1, 0, 1);
    ui_wide_part(KIT_BUTTON, 0, 0, w, 0.95f, plain);
    if (shown)
        draw_key(-(KEY_ROOM + wide) / 2, 0, key);
    ui_text_in(FONT_ROW, shown ? KEY_ROOM / 2 : 0, 0, room, ALIGN_MIDDLE, INK_WHITE, text);
    ui_pop();
    return touch.chosen;
}

bool box_button(float x, float y, float w, const char *text)
{
    return draw_button(x, y, w, text, false, DOES_SELECT);
}

bool box_alone_button(float x, float y, float w, const char *text)
{
    return draw_button(x, y, w, text, ui_with_pad(), DOES_SELECT);
}

bool box_alone_back(float x, float y, float w, const char *text)
{
    return draw_button(x, y, w, text, ui_with_pad(), DOES_BACK) || ui_take_back();
}

enum { HINT_GAP = 12, BACK_SIDES = 34, BACK_HIGH = 68 };

static float draw_hint(float x, float y, UiInk ink, const BoxHint *hint)
{
    const float w = draw_key(x, y, hint->key) + HINT_GAP;

    return w + ui_text(FONT_TEXT, x + w, y, ALIGN_LEFT, ink, hint->text);
}

/* The way back is a wooden button. Whoever has the mouse in hand does not reach for Escape. */
static void draw_back(float x, float y, float w, const BoxHint *hint)
{
    const float whole = w + 2 * BACK_SIDES;
    bool down;
    const bool hot = ui_back_area(x, y - BACK_HIGH / 2.0f, whole, BACK_HIGH, &down);

    if (hot)
        ui_glow(x + whole / 2, y, whole * 1.35f, BACK_HIGH + 44, 1);
    ui_push(x + whole / 2, y + (down ? 3 : 0), down ? 0.97f : hot ? 1.04f : 1, 0, 1);
    ui_wide_part(KIT_BUTTON, 0, 0, whole, 0.80f, plain);
    draw_hint(-w / 2, -1, hot ? INK_GOLD : INK_WHITE, hint);
    ui_pop();
}

void box_hints(float x, float y, UiAlign align, const BoxHint *hints, int count)
{
    enum { BETWEEN = 36 };
    float wide[8];

    float whole = -BETWEEN;

    count = SDL_min(count, (int)SDL_arraysize(wide));
    /* Measured where nobody sees it. */
    ui_push(0, 0, 1, 0, 0);
    for (int i = 0; i < count; i++) {
        wide[i] = draw_hint(0, 0, INK_WHITE, &hints[i]);
        whole += wide[i] + (hints[i].key == DOES_BACK ? 2 * BACK_SIDES : 0) + BETWEEN;
    }
    ui_pop();
    x -= align == ALIGN_LEFT ? 0 : align == ALIGN_RIGHT ? whole : whole / 2;
    for (int i = 0; i < count; i++) {
        if (hints[i].key == DOES_BACK) {
            draw_back(x, y, wide[i], &hints[i]);
            x += 2 * BACK_SIDES;
        } else {
            draw_hint(x, y, INK_WHITE, &hints[i]);
        }
        x += wide[i] + BETWEEN;
    }
}
