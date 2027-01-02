#ifndef HEROS_TAIL_GAMEPADS_H
#define HEROS_TAIL_GAMEPADS_H

#include <stdbool.h>

#include <SDL3/SDL_events.h>

#include "pads.h"

/* The first three are on the disc. What the others have beyond that is drawn. */
typedef enum {
    BUTTONS_XBOX, BUTTONS_PLAYSTATION, BUTTONS_GAMECUBE, BUTTONS_KEYS, BUTTONS_XBOX_TODAY, BUTTONS_XBOX_360, BUTTONS_SWITCH,
    BUTTONS_PLAYSTATION_4, BUTTONS_PLAYSTATION_5, BUTTON_KINDS
} ButtonKind;

/* Whether the shoulder buttons are the game's L and R, with black and white on the triggers. */
bool gamepads_shoulders(ButtonKind kind);
/* How the buttons of the controller on port 1 look. On any thread. */
ButtonKind gamepads_buttons(void);
ButtonKind gamepads_kind(SDL_GamepadType type);
/* What a pressed button counts as: one of the directional pad for the left of two touchpads, by where the thumb is. */
int gamepads_meant(SDL_Gamepad *gamepad, int button);
/* How far a thumb went on the right of two touchpads since the last call, in widths of it. Down is towards the player. On any thread. */
void gamepads_swiped(float *right, float *down);
/* As if one had, for tests. */
void gamepads_swipe(float right, float down);
/* Whether Steam made this key or this move of the mouse. While it runs, it makes them of everything that is done with its controller,
 * which would count twice. On the thread that gets the events. */
bool gamepads_made(const SDL_Event *event);

/* The button that does something: the player's choice, or the usual one on such a controller. */
int gamepads_code(PadAct act, ButtonKind kind);
/* Gives an act another button. What had it before gets the one that is free now. */
void gamepads_give(PadAct act, int code, ButtonKind kind);
void gamepads_usual(void);
/* While on, the game sees no button, and gamepads_caught() has the next one that is pressed, 0 until then. */
void gamepads_catch(bool on);
int gamepads_caught(void);

#endif
