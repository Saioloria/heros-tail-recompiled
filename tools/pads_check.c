/* Which button of a controller does what in the game: a controller that only SDL knows is pressed button by button, and
 * what the game would see is compared. Built with everything else, run by ctest and by hand:
 *
 *     build/release/bin/pads-check
 */
#include <stdio.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "gamepads.h"
#include "settings.h"
#include "xinput_xbox.h"

static SDL_Joystick *joystick;
static int faults;

static void need(bool good, const char *what)
{
    if (!good) {
        printf("wrong: %s\n", what);
        faults++;
    }
}

static void press(int code, bool down)
{
    if (code >= PAD_LEFT_TRIGGER)
        SDL_SetJoystickVirtualAxis(joystick, code == PAD_LEFT_TRIGGER ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, down ? 32767 : -32768);
    else
        SDL_SetJoystickVirtualButton(joystick, code - 1, down);
}

/* What the game sees while this button alone is pressed: bits, then the buttons that feel pressure behind them. */
static Uint32 seen(int code)
{
    XBOX_INPUT_STATE state;
    Uint32 found;

    press(code, true);
    xbox_InputGetState(0, &state);
    found = state.Gamepad.wButtons;
    for (int i = 0; i < 8; i++)
        if (state.Gamepad.bAnalogButtons[i] > 100)
            found |= 0x10000u << i;
    press(code, false);
    xbox_InputGetState(0, &state);
    return found;
}

#define ANALOG(button) (0x10000u << (button))

static void check_usual(int shoulders)
{
    const struct { int code; Uint32 is; } buttons[] = {
        { SDL_GAMEPAD_BUTTON_SOUTH + 1, ANALOG(XBOX_BUTTON_A) }, { SDL_GAMEPAD_BUTTON_EAST + 1, ANALOG(XBOX_BUTTON_B) },
        { SDL_GAMEPAD_BUTTON_WEST + 1, ANALOG(XBOX_BUTTON_X) }, { SDL_GAMEPAD_BUTTON_NORTH + 1, ANALOG(XBOX_BUTTON_Y) },
        { SDL_GAMEPAD_BUTTON_BACK + 1, XBOX_GAMEPAD_BACK }, { SDL_GAMEPAD_BUTTON_START + 1, XBOX_GAMEPAD_START },
        { SDL_GAMEPAD_BUTTON_LEFT_STICK + 1, XBOX_GAMEPAD_LEFT_THUMB }, { SDL_GAMEPAD_BUTTON_RIGHT_STICK + 1, XBOX_GAMEPAD_RIGHT_THUMB },
        { SDL_GAMEPAD_BUTTON_DPAD_UP + 1, XBOX_GAMEPAD_DPAD_UP }, { SDL_GAMEPAD_BUTTON_DPAD_DOWN + 1, XBOX_GAMEPAD_DPAD_DOWN },
        { SDL_GAMEPAD_BUTTON_DPAD_LEFT + 1, XBOX_GAMEPAD_DPAD_LEFT }, { SDL_GAMEPAD_BUTTON_DPAD_RIGHT + 1, XBOX_GAMEPAD_DPAD_RIGHT },
        { SDL_GAMEPAD_BUTTON_LEFT_SHOULDER + 1, ANALOG(shoulders ? XBOX_BUTTON_LTRIGGER : XBOX_BUTTON_BLACK) },
        { SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER + 1, ANALOG(shoulders ? XBOX_BUTTON_RTRIGGER : XBOX_BUTTON_WHITE) },
        { PAD_LEFT_TRIGGER, ANALOG(shoulders ? XBOX_BUTTON_BLACK : XBOX_BUTTON_LTRIGGER) },
        { PAD_RIGHT_TRIGGER, ANALOG(shoulders ? XBOX_BUTTON_WHITE : XBOX_BUTTON_RTRIGGER) }
    };
    char what[80];

    setting_override(SETTING_SHOULDER_BUTTONS, shoulders);
    for (size_t i = 0; i < SDL_arraysize(buttons); i++) {
        const Uint32 found = seen(buttons[i].code);

        SDL_snprintf(what, sizeof what, "button %d is %08X, not %08X, with shoulder-buttons %d", buttons[i].code, found, buttons[i].is, shoulders);
        need(found == buttons[i].is, what);
    }
    setting_override(SETTING_SHOULDER_BUTTONS, 1);
}

static void check_given(void)
{
    XBOX_INPUT_STATE state;

    gamepads_give(PAD_JUMP, SDL_GAMEPAD_BUTTON_WEST + 1, BUTTONS_XBOX_360);
    need(seen(SDL_GAMEPAD_BUTTON_WEST + 1) == ANALOG(XBOX_BUTTON_A), "X does not jump after it was given that");
    need(seen(SDL_GAMEPAD_BUTTON_SOUTH + 1) == ANALOG(XBOX_BUTTON_X), "A did not get what X had");
    gamepads_give(PAD_JUMP, PAD_RIGHT_TRIGGER, BUTTONS_XBOX_360);
    need(seen(PAD_RIGHT_TRIGGER) == ANALOG(XBOX_BUTTON_A), "the right trigger does not jump");
    need(seen(SDL_GAMEPAD_BUTTON_WEST + 1) == 0, "X still does something");
    gamepads_give(PAD_BREATH, SDL_GAMEPAD_BUTTON_WEST + 1, BUTTONS_XBOX_360);
    need(setting((SettingId)(SETTING_PADS + PAD_BREATH)) == PAD_USUAL, "the usual button is not kept as such");
    gamepads_give(PAD_ATLAS, SDL_GAMEPAD_BUTTON_DPAD_UP + 1, BUTTONS_XBOX_360);
    need(seen(SDL_GAMEPAD_BUTTON_DPAD_UP + 1) == XBOX_GAMEPAD_BACK && seen(SDL_GAMEPAD_BUTTON_BACK + 1) == XBOX_GAMEPAD_DPAD_UP, "atlas and breath did not change places");
    gamepads_usual();
    need(seen(SDL_GAMEPAD_BUTTON_SOUTH + 1) == ANALOG(XBOX_BUTTON_A), "A does not jump after going back to the usual buttons");

    /* The press that asks is no answer, the next one is, and the game sees neither. */
    press(SDL_GAMEPAD_BUTTON_SOUTH + 1, true);
    gamepads_catch(true);
    xbox_InputGetState(0, &state);
    need(!gamepads_caught(), "the press that asked was taken as the answer");
    press(SDL_GAMEPAD_BUTTON_SOUTH + 1, false);
    xbox_InputGetState(0, &state);
    need(seen(SDL_GAMEPAD_BUTTON_NORTH + 1) == 0, "the game saw the answer");
    need(gamepads_caught() == SDL_GAMEPAD_BUTTON_NORTH + 1, "the answer was not caught");
    gamepads_catch(false);
    xbox_InputGetState(0, &state);
    need(seen(SDL_GAMEPAD_BUTTON_NORTH + 1) == ANALOG(XBOX_BUTTON_Y), "the game sees nothing after the answer");
}

/* Only the camera's left and right change places, and the stick's far end stays a far end. */
static void check_reversed(void)
{
    const struct { Sint16 pushed, normal, reversed; } ways[] = { { 32767, 32767, -32767 }, { -32768, -32768, 32767 }, { 12000, 12000, -12000 }, { 0, 0, 0 } };
    XBOX_INPUT_STATE state;

    for (int reversed = 0; reversed < 2; reversed++) {
        setting_override(SETTING_STICK_INVERT, reversed);
        for (size_t i = 0; i < SDL_arraysize(ways); i++) {
            for (int axis = SDL_GAMEPAD_AXIS_LEFTX; axis <= SDL_GAMEPAD_AXIS_RIGHTY; axis++)
                SDL_SetJoystickVirtualAxis(joystick, axis, ways[i].pushed);
            xbox_InputGetState(0, &state);
            need(state.Gamepad.sThumbRX == (reversed ? ways[i].reversed : ways[i].normal), "the camera's stick turns the wrong way");
            need(state.Gamepad.sThumbLX == ways[i].normal, "the stick that moves was reversed too");
            need((state.Gamepad.sThumbRY > 0) == (ways[i].pushed < 0) && (state.Gamepad.sThumbLY > 0) == (ways[i].pushed < 0), "up and down were reversed too");
        }
    }
    setting_override(SETTING_STICK_INVERT, 0);
}

/* What the game sees while the left touchpad is touched there, and pressed or not. */
static Uint32 seen_on_touchpad(float x, float y, bool pressed)
{
    Uint32 found;

    SDL_SetJoystickVirtualTouchpad(joystick, 0, 0, true, x, y, 1);
    found = pressed ? seen(SDL_GAMEPAD_BUTTON_TOUCHPAD + 1) : seen(SDL_GAMEPAD_BUTTON_MISC1 + 1);
    SDL_SetJoystickVirtualTouchpad(joystick, 0, 0, false, x, y, 0);
    return found;
}

static void check_left_touchpad(void)
{
    const struct { float x, y; Uint32 is; int code; } places[] = {
        { 0.5f, 0.1f, XBOX_GAMEPAD_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_UP + 1 }, { 0.4f, 0.9f, XBOX_GAMEPAD_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_DOWN + 1 },
        { 0.1f, 0.6f, XBOX_GAMEPAD_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_LEFT + 1 }, { 0.8f, 0.5f, XBOX_GAMEPAD_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT + 1 },
        { 0.52f, 0.47f, 0, 0 }
    };
    XBOX_INPUT_STATE state;
    char what[80];

    for (size_t i = 0; i < SDL_arraysize(places); i++) {
        const Uint32 found = seen_on_touchpad(places[i].x, places[i].y, true);

        SDL_snprintf(what, sizeof what, "the left touchpad pressed at %.2f %.2f is %08X, not %08X", places[i].x, places[i].y, found, places[i].is);
        need(found == places[i].is, what);
        need(!seen_on_touchpad(places[i].x, places[i].y, false), "a finger that does not press the left touchpad does something");
    }
    /* It is a second directional pad, also for who gave that one something else to do. */
    gamepads_give(PAD_ATLAS, SDL_GAMEPAD_BUTTON_DPAD_UP + 1, BUTTONS_XBOX_360);
    need(seen_on_touchpad(0.5f, 0.1f, true) == XBOX_GAMEPAD_BACK, "the left touchpad does not do what the directional pad was given");
    gamepads_usual();
    gamepads_catch(true);
    xbox_InputGetState(0, &state);
    seen_on_touchpad(0.5f, 0.1f, true);
    need(gamepads_caught() == SDL_GAMEPAD_BUTTON_DPAD_UP + 1, "the left touchpad was not caught as the directional pad");
    gamepads_catch(false);
    xbox_InputGetState(0, &state);

    setting_override(SETTING_TOUCHPADS, 0);
    need(!seen_on_touchpad(0.5f, 0.1f, true), "the left touchpad does something although it is off");
    gamepads_give(PAD_JUMP, SDL_GAMEPAD_BUTTON_TOUCHPAD + 1, BUTTONS_XBOX_360);
    need(seen_on_touchpad(0.5f, 0.1f, true) == ANALOG(XBOX_BUTTON_A), "the touchpad cannot be given to an act while it is off");
    gamepads_usual();
    setting_override(SETTING_TOUCHPADS, 1);
}

static void touch_right(bool down, float x, float y)
{
    XBOX_INPUT_STATE state;

    SDL_SetJoystickVirtualTouchpad(joystick, 1, 0, down, x, y, down ? 1.0f : 0.0f);
    xbox_InputGetState(0, &state);
}

static void need_swipe(float right, float down, const char *what)
{
    float x, y;

    gamepads_swiped(&x, &y);
    if (SDL_fabsf(x - right) > 0.001f || SDL_fabsf(y - down) > 0.001f)
        printf("%.3f %.3f and not %.3f %.3f\n", x, y, right, down);
    need(SDL_fabsf(x - right) <= 0.001f && SDL_fabsf(y - down) <= 0.001f, what);
}

/* Whether such an event is taken for Steam's now. */
static bool is_steams(SDL_EventType type)
{
    const SDL_Event event = { .type = type };

    SDL_UpdateGamepads();
    return gamepads_made(&event);
}

/* Steam makes keys and a mouse of everything its controller does. */
static void check_steam(void)
{
    enum { AFTER_KEYS = 400, AFTER_MOUSE = 1100 };

    need(!is_steams(SDL_EVENT_KEY_DOWN) && !is_steams(SDL_EVENT_MOUSE_MOTION), "keys and mouse do nothing before anybody uses the controller");
    press(SDL_GAMEPAD_BUTTON_SOUTH + 1, true);
    need(is_steams(SDL_EVENT_KEY_DOWN), "A is Enter as well");
    need(is_steams(SDL_EVENT_MOUSE_BUTTON_DOWN), "a button is a click as well");
    need(!is_steams(SDL_EVENT_MOUSE_MOTION), "the mouse cannot be moved while a button is down");
    need(!is_steams(SDL_EVENT_KEY_UP) && !is_steams(SDL_EVENT_MOUSE_BUTTON_UP), "a key or a button of the mouse stays down");
    press(SDL_GAMEPAD_BUTTON_SOUTH + 1, false);
    need(is_steams(SDL_EVENT_KEY_DOWN), "a key that comes a little after the button counts");
    SDL_Delay(AFTER_KEYS);
    need(!is_steams(SDL_EVENT_KEY_DOWN), "the keyboard stays dead after a button");
    press(PAD_RIGHT_TRIGGER, true);
    need(is_steams(SDL_EVENT_MOUSE_BUTTON_DOWN), "the right trigger is a click as well");
    press(PAD_RIGHT_TRIGGER, false);
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTY, -30000);
    need(is_steams(SDL_EVENT_KEY_DOWN), "the left stick is a key as well");
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTY, 4000);
    SDL_Delay(AFTER_KEYS);
    need(!is_steams(SDL_EVENT_KEY_DOWN), "a stick that does not rest in the middle keeps the keyboard dead");
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_LEFTY, 0);
    /* Whoever only holds the controller may use the keyboard. */
    press(SDL_GAMEPAD_BUTTON_MISC5 + 1, true);
    need(!is_steams(SDL_EVENT_KEY_DOWN), "a hand on the grip keeps the keyboard dead");
    press(SDL_GAMEPAD_BUTTON_MISC5 + 1, false);

    /* Its own sensor tells a thumb on the right stick from one that does not rest in the middle. */
    setting_override(SETTING_TOUCHPADS, 0);
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHTX, 4000);
    need(!is_steams(SDL_EVENT_MOUSE_MOTION), "a stick nobody touches keeps the mouse away");
    SDL_SetJoystickVirtualAxis(joystick, SDL_GAMEPAD_AXIS_RIGHTX, 0);
    press(SDL_GAMEPAD_BUTTON_MISC4 + 1, true);
    need(is_steams(SDL_EVENT_MOUSE_MOTION) && is_steams(SDL_EVENT_MOUSE_WHEEL), "nobody noticed the thumb on the right stick");
    press(SDL_GAMEPAD_BUTTON_MISC4 + 1, false);
    SDL_SetJoystickVirtualTouchpad(joystick, 1, 0, true, 0.5f, 0.5f, 1);
    SDL_Delay(AFTER_MOUSE);
    need(!is_steams(SDL_EVENT_MOUSE_MOTION), "Steam's mouse is away although the touchpads are off");
    setting_override(SETTING_TOUCHPADS, 1);
    need(is_steams(SDL_EVENT_MOUSE_MOTION), "nobody noticed the thumb on the right touchpad");
    SDL_SetJoystickVirtualTouchpad(joystick, 1, 0, false, 0.5f, 0.5f, 0);
    need(is_steams(SDL_EVENT_MOUSE_MOTION), "the mouse that rolls on counts");
    SDL_Delay(AFTER_MOUSE);
    need(!is_steams(SDL_EVENT_MOUSE_MOTION), "the mouse stays away after the thumb has left the touchpad");
}

static void check_no_steam(void)
{
    press(SDL_GAMEPAD_BUTTON_SOUTH + 1, true);
    need(!is_steams(SDL_EVENT_KEY_DOWN), "a button of another controller keeps the keyboard dead");
    press(SDL_GAMEPAD_BUTTON_SOUTH + 1, false);
}

/* Only the way of a finger counts, and never the one through the air. */
static void check_right_touchpad(void)
{
    touch_right(true, 0.2f, 0.8f);
    need_swipe(0, 0, "the camera jumps to where the finger is put");
    touch_right(true, 0.3f, 0.7f);
    touch_right(true, 0.5f, 0.75f);
    need_swipe(0.3f, -0.05f, "the finger's way is wrong");
    need_swipe(0, 0, "the same way counts twice");
    touch_right(false, 0.5f, 0.75f);
    touch_right(true, 0.1f, 0.1f);
    need_swipe(0, 0, "the camera jumps when the finger is put elsewhere");
    touch_right(true, 0.1f, 0.2f);
    need_swipe(0, 0.1f, "the second swipe is lost");
    setting_override(SETTING_TOUCHPADS, 0);
    touch_right(true, 0.9f, 0.9f);
    need_swipe(0, 0, "the right touchpad turns although it is off");
    setting_override(SETTING_TOUCHPADS, 1);
    touch_right(true, 0.5f, 0.5f);
    need_swipe(0, 0, "the camera jumps when the touchpads are switched on");
    touch_right(false, 0.5f, 0.5f);
}

/* One touchpad in the middle, as on a PlayStation's, is a button like any other. */
static void check_one_touchpad(void)
{
    gamepads_give(PAD_JUMP, SDL_GAMEPAD_BUTTON_TOUCHPAD + 1, BUTTONS_XBOX_360);
    need(seen_on_touchpad(0.5f, 0.1f, true) == ANALOG(XBOX_BUTTON_A), "the only touchpad of a controller is no button any more");
    gamepads_usual();
}

static bool plug_in(int touchpads)
{
    static const SDL_VirtualJoystickTouchpadDesc fingers[2] = { { .nfingers = 1 }, { .nfingers = 1 } };
    SDL_VirtualJoystickDesc about;
    SDL_JoystickID id;
    XBOX_INPUT_STATE state;

    SDL_INIT_INTERFACE(&about);
    about.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    about.naxes = SDL_GAMEPAD_AXIS_COUNT;
    about.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    about.ntouchpads = (Uint16)touchpads;
    about.touchpads = touchpads ? fingers : NULL;
    about.vendor_id = 0x045E;
    about.product_id = 0x028E;
    about.name = "Controller of pads-check";
    id = SDL_AttachVirtualJoystick(&about);
    joystick = id ? SDL_OpenJoystick(id) : NULL;
    if (!joystick) {
        printf("no controller of our own: %s\n", SDL_GetError());
        return false;
    }
    press(PAD_LEFT_TRIGGER, false);
    press(PAD_RIGHT_TRIGGER, false);
    /* Of several controllers the one that is used goes to port 1. */
    press(SDL_GAMEPAD_BUTTON_SOUTH + 1, true);
    for (int i = 0; i < 40; i++) {
        xbox_InputGetState(0, &state);
        SDL_Delay(20);
    }
    press(SDL_GAMEPAD_BUTTON_SOUTH + 1, false);
    xbox_InputGetState(0, &state);
    return true;
}

static void pull_out(void)
{
    const SDL_JoystickID id = SDL_GetJoystickID(joystick);

    SDL_CloseJoystick(joystick);
    SDL_DetachVirtualJoystick(id);
}

int main(void)
{
    /* A real controller that somebody holds would take port 1. */
    SDL_SetHint(SDL_HINT_GAMECONTROLLER_IGNORE_DEVICES_EXCEPT, "0x045E/0x028E");
    if (!SDL_Init(SDL_INIT_GAMEPAD)) {
        printf("no controllers: %s\n", SDL_GetError());
        return 1;
    }
    if (!plug_in(0))
        return 1;
    check_usual(1);
    check_usual(0);
    check_given();
    check_reversed();
    pull_out();
    if (!plug_in(1))
        return 1;
    check_one_touchpad();
    check_no_steam();
    pull_out();
    if (!plug_in(2))
        return 1;
    check_usual(1);
    check_steam();
    check_right_touchpad();
    check_left_touchpad();
    pull_out();
    printf(faults ? "%d faults\n" : "every button does what it should\n", faults);
    SDL_Quit();
    return faults != 0;
}
