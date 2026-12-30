#ifndef HEROS_TAIL_LAUNCHER_MOVE_H
#define HEROS_TAIL_LAUNCHER_MOVE_H

#include <stdbool.h>

/* A folder with everything in it goes to another place, also on another drive. Until all of it is there the old one stays as it is. */
typedef enum {
    MOVE_IDLE, MOVE_RUNS, MOVE_DONE, MOVE_CANCELLED, MOVE_FAILED,
    MOVE_NO_ROOM                /* move_progress() says how much is needed */
} MoveState;

/* Whether something could be written at that place, and whether nothing is there yet but an empty folder. */
bool move_can_write(const char *to);
bool move_is_free(const char *to);

void move_start(const char *from, const char *to);
MoveState move_state(void);
void move_cancel(void);
/* 0 to 1, and in megabytes. */
float move_progress(int *done, int *all);
const char *move_error(void);
/* Before the program ends. */
void move_close(void);

#endif
