#ifndef HEROS_TAIL_DIALOG_H
#define HEROS_TAIL_DIALOG_H

/* The box with what somebody says (docs/game-notes/menus.md#what-somebody-says). In a scene the game does not let one do
 * anything there: here one press shows as much of the line as goes into the box, another one the rest of a longer line,
 * and the next one goes on to the line after it. */

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t state;             /* where the box has its state; all else we need lies behind that */
    uint32_t draw;
    uint32_t painter, letters;  /* in the box: who writes the letters, and the room for them. 0 where that is not known */
} DialogAddresses;

/* On entry of the function that begins a line. */
void dialog_begins(void);
/* In place of the function that draws the letters. */
void dialog_draw(const DialogAddresses *game);
/* On entry of the frame of a line. */
void dialog_frame(const DialogAddresses *game);

/* Whether a line of a scene is there now. */
bool dialog_open(const DialogAddresses *game);
/* Once a frame: whether the box waits for an answer now, and whether a line that waits for A was there in the last frame. */
void dialog_look(const DialogAddresses *game);
bool dialog_answers(void);
bool dialog_waits(void);
/* Shows more of it at once. False when all of it was there already. */
bool dialog_complete(const DialogAddresses *game);

#endif
