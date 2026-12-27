#ifndef HEROS_TAIL_DIALOG_H
#define HEROS_TAIL_DIALOG_H

/* The box with what somebody says (docs/game-notes/menus.md#what-somebody-says). In a scene the game does not let one do
 * anything there: here one press shows the whole line at once, and the next one goes on to the line after it. */

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint32_t state;             /* where the box has its state; all else we need lies behind that */
    uint32_t draw;
} DialogAddresses;

/* On entry of the function that begins a line. */
void dialog_begins(void);
/* In place of the function that draws the letters. */
void dialog_draw(const DialogAddresses *game);
/* On entry of the frame of a line. */
void dialog_frame(const DialogAddresses *game);

/* How many lines were begun, and whether one of a scene is there now. */
uint32_t dialog_lines(void);
bool dialog_open(const DialogAddresses *game);
/* Shows all of it. False when that was so already. */
bool dialog_complete(const DialogAddresses *game);

#endif
