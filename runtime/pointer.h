#ifndef HEROS_TAIL_POINTER_H
#define HEROS_TAIL_POINTER_H

/* The mouse pointer of launcher and game: a dragon's paw of ours, or the system's while `own-pointer` is 0. All of it on
 * the window's thread. */

typedef enum {
    POINTER_PLAIN,
    POINTER_OVER,               /* there is something to click: its gem sparkles */
    POINTER_DOWN,
    POINTER_LOOKS
} PointerLook;

void pointer_show(PointerLook look);
/* Before the window goes. */
void pointer_close(void);

#endif
