#ifndef HEROS_TAIL_LAUNCHER_BOXES_H
#define HEROS_TAIL_LAUNCHER_BOXES_H

#include <stdbool.h>

#include "ui.h"

/* What the launcher's pages are made of: two crooked boxes, tabs in the left one and lines in the right one, and
 * the hints below them. */

/* Where lines can be written in the right box. */
enum { LINES_X = 600, LINES_W = 1170, LINES_Y = 292, LINE_H = 62, LINES_END = 806 };

/* A page comes: the boxes pop up again. */
void boxes_pop(void);

typedef struct {
    KitPart icon;
    const char *text;
    bool off;
    const SDL_FColor *shine;    /* of a stone, NULL for an icon */
} BoxTab;
/* Both boxes with the page's name and its tabs. Returns the tab that is open now. The tabs are the first entries of the
 * page. */
int boxes_open(KitPart icon, const char *title, const BoxTab *tabs, int count, int open, const char *heading);
/* Whether somebody chose a tab in this frame, also the one that is open already. */
bool boxes_tab_chosen(void);
void boxes_close(void);
/* A box in the middle, in front of everything. Positions in it are from its top left. Whoever draws it says when it is
 * over, and then the page has the choice back that it had before. */
enum { BOX_LOWER = 20 /* than the middle, for the plate on it */ };
void box_alone_open(float w, float h, UiEdge edge, KitPart icon, const char *title);
void box_alone_close(void);
void box_alone_over(void);
/* Before anything else in a frame. */
void boxes_begin(void);

/* Lines of which there may be more than fit: the wheel moves them, and so does what is chosen with keys. They begin
 * `below` pixels under the usual place. */
void box_list_open(int count, float below);
/* What follows is the line with this number. Returns the height it stands at. */
float box_list_line(int number);
void box_list_close(void);
/* Another list follows, which begins at its first line. */
void box_list_top(void);

typedef struct {
    bool hot;
    int step;                   /* -1 or 1 for the value before and the next one */
} BoxChange;
/* A line that something can be chosen for. `at` of `count` is shown as gems below it, unless there are too many. */
BoxChange box_value(float y, const char *caption, const char *value, int at, int count, bool off);
/* The same for on and off. */
BoxChange box_switch(float y, const char *caption, const char *value, bool on, bool off);
/* A line that can be chosen, with something at its end. KIT_DOT_ON and KIT_DOT_OFF as an icon show which one of several is
 * the chosen one. */
UiTouch box_line(float y, KitPart icon, const char *caption, const char *value, UiInk ink, bool off);
/* A line that leads to another page, NULL for no value. */
UiTouch box_door(float y, const char *caption, const char *value);
/* Discord's logo as the icon of a line. */
enum { BOX_DISCORD = KIT_PARTS };
/* A name over the lines that belong together. */
void box_heading(float y, const char *text);
/* The two halves of a line that a page draws the end of by itself: its name and the light behind it. */
void box_caption(float y, const char *caption, bool hot, bool off);
/* An entry of a page that is no line keeps the list where it can be seen. */
void box_follow(const UiTouch *touch);
/* A wooden button around x, y. */
bool box_button(float x, float y, float w, const char *text);
/* The same in a box in front of the page, where no hints are. With a controller in hand the chosen one shows the button that takes it. */
bool box_alone_button(float x, float y, float w, const char *text);
/* The one that goes back, as Escape does. It always shows the button for that. */
bool box_alone_back(float x, float y, float w, const char *text);
/* What a line is about, at the lower edge of the right box. */
void box_about(const char *text);

/* Lines below each other. A text to read takes one and a half times its size, as ui_paragraph() does, and a heading only its own. Returns the
 * middle of the line that begins at `y`, and goes on to the end of it. */
float box_next_line(float *y, UiFont font, bool heading);
/* The room between a text and what is no text. */
float box_gap(void);
/* How high a button is, how far below another one it stands, and how high a bar is. */
enum { BUTTON_H = 84, BUTTON_NEXT = 100, BAR_H = 40 };

/* A box in front of everything that is as high as what is said in it: each from the same edge on, NULL for what there is not. The page then
 * draws its buttons, at the height that comes back, and closes it with box_alone_close(). */
typedef struct {
    const char *heading, *line;
    const float *bar;           /* 0 to 1 */
    const char *below_bar;
    const char *text, *detail;  /* more than a line, the detail in small letters */
} BoxMessage;
float box_message_open(UiEdge edge, KitPart icon, const char *title, const BoxMessage *message);
/* Its buttons, 0 from the left. */
bool box_message_button(float y, int place, const char *text);
bool box_message_back(float y, int place, const char *text);

/* The gem that points at what is chosen. */
void box_gem(float x, float y, float scale);

/* The button of a controller of this kind, by its number in pads.h, around x, y. Returns how wide it is. */
float box_pad_button(float x, float y, int code, SDL_GamepadType type);

/* The keys or buttons that do something here, from x on to the left or the right. */
typedef enum { DOES_SELECT, DOES_BACK, DOES_CHANGE, DOES_REMOVE } BoxKey;
typedef struct { BoxKey key; const char *text; } BoxHint;
void box_hints(float x, float y, UiAlign align, const BoxHint *hints, int count);
/* Delete does something in this frame too, or nothing works but Escape. boxes_close() says so below the boxes. */
void box_removes(void);
/* With `for_button` those of a controller do not go back. */
void box_waits(bool for_button);

#endif
